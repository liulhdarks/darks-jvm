#include "stdafx.h"
#include "vmmutex.h"
#include "scheduler.h"

#include <atomic>
#include <thread>

namespace {

thread_local int t_vm_lock_depth = 0;
thread_local bool t_collector_thread = false;
// True while this OS thread owns VMMutex().  Coroutines share a thread and can
// interleave VMLock scopes (a class initialiser may run Java code under the
// lock), so the guard that unwinds last is not necessarily the one that locked.
thread_local bool t_mutex_held = false;

// Lock-free sections currently in flight.  A thread that arrives later, or a
// collector that opens a concurrent cycle, waits for this to drain before
// taking the mutex, which closes the window where a new heap user could
// overlap a lock-free section that already passed its check.
std::atomic<int> t_fast_inflight(0);

// Non-collector threads that currently exist and have entered the heap.  The
// fast path is only valid while this stays at 1; a second thread bumps it
// before touching anything.
std::atomic<int> t_heap_threads(0);

// Set while the concurrent collector has its marker/sweeper running.
std::atomic<bool> t_gc_concurrent(false);

// Registration is released when the thread exits, so a transient embedder
// thread does not disable the fast path for the rest of the process.
struct HeapThreadRegistration
{
	bool active;
	HeapThreadRegistration() : active(false) {}
	~HeapThreadRegistration()
	{
		if (active)
		{
			t_heap_threads.fetch_sub(1, std::memory_order_seq_cst);
		}
	}
};

thread_local HeapThreadRegistration t_heap_registration;

} // namespace

bool VMLockHeldByCurrentThread()
{
	return t_vm_lock_depth > 0;
}

void VMLockMarkCollectorThread()
{
	t_collector_thread = true;
}

std::mutex &VMMutex()
{
	// Heap allocated: field access happens during VM start-up and shut-down,
	// including from static destructors.
	static std::mutex *mutex = new std::mutex();
	return *mutex;
}

void VMLockEnterGC()
{
	t_gc_concurrent.store(true, std::memory_order_seq_cst);
	while (t_fast_inflight.load(std::memory_order_seq_cst) != 0)
	{
		std::this_thread::yield();
	}
}

void VMLockLeaveGC()
{
	t_gc_concurrent.store(false, std::memory_order_seq_cst);
}

VMLock::VMLock()
{
	// Recursive acquisition by the owning thread needs no work beyond the
	// depth: the outermost guard already holds either the mutex or the
	// single-mutator fast path.
	if (t_vm_lock_depth > 0)
	{
		t_vm_lock_depth++;
		return;
	}
	if (!t_collector_thread)
	{
		if (!t_heap_registration.active)
		{
			t_heap_registration.active = true;
			t_heap_threads.fetch_add(1, std::memory_order_seq_cst);
			while (t_fast_inflight.load(std::memory_order_seq_cst) != 0)
			{
				std::this_thread::yield();
			}
		}
		if (Scheduler::Instance().Parallelism() <= 1 &&
		    t_heap_threads.load(std::memory_order_seq_cst) == 1 &&
		    !t_gc_concurrent.load(std::memory_order_seq_cst))
		{
			t_fast_inflight.fetch_add(1, std::memory_order_seq_cst);
			if (t_heap_threads.load(std::memory_order_seq_cst) == 1 &&
			    !t_gc_concurrent.load(std::memory_order_seq_cst))
			{
				t_vm_lock_depth = 1;
				return;
			}
			t_fast_inflight.fetch_sub(1, std::memory_order_seq_cst);
		}
	}
	Scheduler::EnterVMLockWait();
	VMMutex().lock();
	t_mutex_held = true;
	t_vm_lock_depth = 1;
	Scheduler::ExitVMLockWait();
}

VMLock::~VMLock()
{
	if (--t_vm_lock_depth > 0)
	{
		return;
	}
	if (t_mutex_held)
	{
		t_mutex_held = false;
		VMMutex().unlock();
	}
	else
	{
		t_fast_inflight.fetch_sub(1, std::memory_order_seq_cst);
	}
}

VMLockSuspension VMLockSuspend()
{
	VMLockSuspension saved;
	saved.depth = t_vm_lock_depth;
	saved.physical = t_mutex_held;
	if (saved.depth <= 0)
	{
		return saved;
	}
	t_vm_lock_depth = 0;
	if (t_mutex_held)
	{
		t_mutex_held = false;
		VMMutex().unlock();
	}
	else
	{
		t_fast_inflight.fetch_sub(1, std::memory_order_seq_cst);
	}
	return saved;
}

void VMLockResume(const VMLockSuspension &saved)
{
	if (saved.depth <= 0)
	{
		return;
	}
	if (!t_collector_thread)
	{
		if (!t_heap_registration.active)
		{
			t_heap_registration.active = true;
			t_heap_threads.fetch_add(1, std::memory_order_seq_cst);
		}
		while (t_fast_inflight.load(std::memory_order_seq_cst) != 0)
		{
			std::this_thread::yield();
		}
		// The coroutine may have been resumed on another carrier, and a
		// concurrent collection may have started while it was parked, so the
		// fast path is only valid if it is still the sole heap thread.
		if (!saved.physical &&
		    Scheduler::Instance().Parallelism() <= 1 &&
		    t_heap_threads.load(std::memory_order_seq_cst) == 1 &&
		    !t_gc_concurrent.load(std::memory_order_seq_cst))
		{
			t_fast_inflight.fetch_add(1, std::memory_order_seq_cst);
			t_vm_lock_depth = saved.depth;
			return;
		}
	}
	Scheduler::EnterVMLockWait();
	VMMutex().lock();
	t_mutex_held = true;
	t_vm_lock_depth = saved.depth;
	Scheduler::ExitVMLockWait();
}
