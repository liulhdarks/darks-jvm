#pragma once

#include <mutex>

// Global VM lock.  Protects the object heap, class metadata and object field
// storage so that the interpreter can run on several OS threads.
std::mutex &VMMutex();

// True when the calling thread already holds VMMutex() (recursive count > 0).
// The concurrent collector must not wait for its marker thread in that case:
// the marker would block on the lock the collecting thread holds.
bool VMLockHeldByCurrentThread();

// Marks the calling thread as one of the collector's background threads.  Such
// a thread always takes the real mutex: it only runs while the mutator waits
// for it, but keeping it on the slow path makes that assumption local to the
// collector instead of the lock.
void VMLockMarkCollectorThread();

// Bracket a concurrent collection cycle (marker/sweeper running alongside the
// mutator).  While the cycle is open every VMLock takes the real mutex, so the
// background threads stay mutually exclusive with heap mutation exactly as
// before.  Enter drains lock-free sections already in flight; the mutator
// itself is the caller here and holds no VMLock.
void VMLockEnterGC();
void VMLockLeaveGC();

// RAII guard for VMMutex().
//
// While a thread is blocked acquiring the lock it cannot touch the heap, so it
// is reported to the scheduler as a safe point.  Without this, a stop-the-world
// collection triggered from inside an allocation (the collector already owns
// VMMutex) would wait forever for a worker that is blocked on the same lock.
//
// Single-mutator fast path: while only one non-collector thread has ever
// entered the heap (DARKS_JVM_MP unset or 1 and no embedder thread), the guard
// only tracks its recursion depth.  A thread arriving later registers first
// and waits until the lock-free sections in flight have drained, so from the
// second thread on every guard takes the mutex again.  The collector threads
// are excluded from that count (see VMLockMarkCollectorThread) and always lock.
// Ownership (mutex vs lock-free section) is tracked per OS thread, not per
// guard, because coroutines can interleave their guard scopes.
class VMLock
{
public:
	VMLock();
	~VMLock();

private:
	VMLock(const VMLock &);
	VMLock &operator=(const VMLock &);
};

// State kept while VMMutex() is handed back to other threads.
struct VMLockSuspension
{
	int depth;
	bool physical;
};

// Hand VMMutex() (and this OS thread's recursion depth) back while a
// coroutine parks inside code that runs under the lock, such as a class
// initialiser resolved from getstatic.  Parking with the mutex owned would
// block every other carrier, and the guard would unwind on whatever carrier
// resumes the coroutine.  VMLockResume reacquires the lock on the thread that
// continues the coroutine, following the same fast-path rules as VMLock.
VMLockSuspension VMLockSuspend();
void VMLockResume(const VMLockSuspension &suspension);
