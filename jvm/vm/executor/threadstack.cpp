#include "stdafx.h"
#include "threadstack.h"
#include <cstdio>
#include <cstring>
#include "exec_common.h"
#include "objectheap.h"
#include "scheduler.h"
#include "vmmutex.h"
#include "vmpool.h"

#include <new>

#define LOOP_TRUE 1

// Frames are created and destroyed on every Java call; the frame, its operand
// stack and local table and both slot arrays come out of the size-class pool.
// Taking them as one block costs a single pool operation per call instead of
// five, and StackFrame::init slices the block with the same layout.
static lpStackFrame AllocStackFrame(ThreadStack *thread_stack, lpClass clazz,
                                    lpMethod method, lpClassLoader loader)
{
	const int op_slots = (method && method->code_attr && method->code_attr->max_stack > 0)
		? method->code_attr->max_stack : 1;
	const int lv_slots = (method && method->code_attr && method->code_attr->max_local > 0)
		? method->code_attr->max_local : 1;
	const size_t total = sizeof(StackFrame) + sizeof(OperStack) +
		sizeof(LocalVarTable) +
		sizeof(Slot) * static_cast<size_t>(op_slots + lv_slots);
	void *mem = VmPoolAlloc(total);
	if (!mem)
	{
		// Slot counts beyond the largest pool class: fall back to the
		// separate allocations StackFrame::init performs when frame_block
		// is NULL.
		void *frame_mem = VmPoolAlloc(sizeof(StackFrame));
		if (!frame_mem)
		{
			throw std::bad_alloc();
		}
		return new (frame_mem) StackFrame(thread_stack, clazz, method, loader);
	}
	lpStackFrame frame = new (mem) StackFrame(thread_stack, clazz, method, loader);
	frame->frame_block = mem;
	frame->block_op_slots = reinterpret_cast<Slot *>(
		static_cast<char *>(mem) + sizeof(StackFrame) + sizeof(OperStack) +
		sizeof(LocalVarTable));
	frame->block_lv_slots = frame->block_op_slots + op_slots;
	return frame;
}

static void FreeStackFrame(lpStackFrame frame)
{
	if (!frame)
	{
		return;
	}
	// The block holds the frame object and the contained objects, so it is
	// released only after the destructor (and the member destructors) ran.
	void *block = frame->frame_block;
	frame->~StackFrame();
	VmPoolFree(block ? block : frame);
}

ThreadStack::~ThreadStack()
{
	if (VMContext::object_heap)
	{
		VMContext::object_heap->UnregisterThreadStack(this);
	}

	lpStackFrame top_frame = NULL;
	while (!frames.empty())
	{
		top_frame = frames.back();
		FreeStackFrame(top_frame);
		top_frame = NULL;
		frames.pop_back();
	}

	if (jni_env)
	{
		DarksVM_DestroyJniEnv(jni_env);
		delete jni_env;
		jni_env = NULL;
	}
}

void ThreadStack::MarkRoots(ObjectHeap *heap)
{
	if (!heap)
	{
		return;
	}
	for (size_t i = frames.size(); i > 0; i--)
	{
		lpStackFrame frame = frames[i - 1];
		if (frame)
		{
			frame->MarkRoots(heap);
		}
	}
}

bool ThreadStack::HoldsMonitor() const
{
	for (size_t i = frames.size(); i > 0; i--)
	{
		lpStackFrame frame = frames[i - 1];
		if (frame && !frame->monitors_held.empty())
		{
			return true;
		}
	}
	return false;
}

void ThreadStack::ReleaseMonitors()
{
	for (size_t i = frames.size(); i > 0; i--)
	{
		lpStackFrame frame = frames[i - 1];
		if (frame)
		{
			Scheduler::Instance().ReleaseFrameMonitors(frame);
		}
	}
}

lpClassLoader ThreadStack::TopFrameClassLoader() const
{
	if (frames.empty())
	{
		return class_loader;
	}
	lpStackFrame frame = frames.back();
	if (frame && frame->GetClassLoader())
	{
		return frame->GetClassLoader();
	}
	return class_loader;
}

bool ThreadStack::DescribeTopFrame(std::string &out) const
{
	out.clear();
	if (frames.empty())
	{
		return false;
	}
	lpStackFrame frame = frames.back();
	if (!frame)
	{
		return false;
	}
	lpMethod method = frame->GetMethod();
	const char *class_name = (frame->GetDeclaringClass() && frame->GetDeclaringClass()->thisClass)
		? frame->GetDeclaringClass()->thisClass->GetName() : NULL;
	const char *method_name = (method && method->methodName) ? method->methodName->GetName() : NULL;
	if (class_name)
	{
		out += class_name;
		if (method_name)
		{
			out += '.';
		}
	}
	if (method_name)
	{
		out += method_name;
		if (method->methodDesc && method->methodDesc->GetName())
		{
			out += method->methodDesc->GetName();
		}
	}
	if (out.empty())
	{
		out = "<unknown frame>";
	}
	return true;
}

lpClass ThreadStack::ReflectionCallerClass() const
{
	for (size_t i = frames.size(); i > 0; i--)
	{
		lpStackFrame frame = frames[i - 1];
		if (!frame)
		{
			continue;
		}
		lpClass clazz = frame->GetDeclaringClass();
		const char *name = (clazz && clazz->thisClass)
			? clazz->thisClass->GetName() : NULL;
		if (!name)
		{
			continue;
		}
		// The reflection implementation and Class.newInstance() forward to
		// the members being checked; the JDK skips those frames when it asks
		// Reflection.getCallerClass() for the member's caller.
		if (strncmp(name, "java/lang/reflect/", 18) == 0 ||
		    strcmp(name, "java/lang/Class") == 0)
		{
			continue;
		}
		return clazz;
	}
	return NULL;
}

void ThreadStack::DescribeJavaFrames(std::vector<FrameInfo> &out) const
{
	out.clear();
	for (size_t i = frames.size(); i > 0; i--)
	{
		lpStackFrame frame = frames[i - 1];
		if (!frame)
		{
			continue;
		}
		lpMethod method = frame->GetMethod();
		lpClass clazz = frame->GetDeclaringClass();
		if (!method || !method->methodName)
		{
			continue;
		}
		FrameInfo info;
		info.declaring_class = (clazz && clazz->thisClass && clazz->thisClass->GetName())
			? clazz->thisClass->GetName() : "";
		for (size_t c = 0; c < info.declaring_class.size(); c++)
		{
			if (info.declaring_class[c] == '/')
			{
				info.declaring_class[c] = '.';
			}
		}
		info.method_name = method->methodName->GetName();
		info.file_name = (clazz && clazz->source_file && clazz->source_file->source_file)
			? clazz->source_file->source_file->GetName() : "";
		int line = -1;
		if (method->code_attr && method->code_attr->line_number_table &&
		    method->code_attr->line_number_table->line_table_count > 0)
		{
			int pc = frame->GetInstructionPc();
			lpLineNumberTable table = method->code_attr->line_number_table;
			for (U2 n = 0; n < table->line_table_count; n++)
			{
				if (static_cast<int>(table->line_number_infos[n].start_pc) <= pc)
				{
					line = table->line_number_infos[n].line_number;
				}
			}
		}
		else if (method->isNative())
		{
			line = -2;
		}
		info.line_number = line;
		out.push_back(info);
	}
}

void ThreadStack::CollectHeldMonitors(
	std::vector<std::pair<LPOBJECT_REF, lpClass> > &out) const
{
	out.clear();
	// frames is outermost first; that is the acquisition order the report
	// wants, so walk it directly.
	for (size_t i = 0; i < frames.size(); i++)
	{
		lpStackFrame frame = frames[i];
		if (!frame)
		{
			continue;
		}
		for (size_t m = 0; m < frame->monitors_held.size(); m++)
		{
			out.push_back(frame->monitors_held[m]);
		}
	}
}

void ThreadStack::AddFrame(lpClass clazz, lpMethod method, lpStackFrame &frame)
{
	// Resolve symbolic references of the executed method through the loader
	// that defined its class.  Runtime-defined classes (cglib, proxies) only
	// exist in that loader, so the default (bootstrap) loader would fail to
	// find the class itself when its own bytecode refers to it.
	lpClassLoader loader = (clazz && clazz->classloader)
		? clazz->classloader : class_loader;
	frame = AllocStackFrame(this, clazz, method, loader);
	frames.push_back(frame);
	frame->jni_env = jni_env;
}

EventNotify ThreadStack::execute(lpClass clazz, lpMethod method)
{
	lpStackFrame frame = NULL;
	AddFrame(clazz, method, frame);
	size_t saved_depth = unwind_stop_depth;
	unwind_stop_depth = frames.size() - 1;
	has_return = false;
	yield_pending = false;
	EventNotify result = start();
	unwind_stop_depth = saved_depth;
	return result;
}

EventNotify ThreadStack::execute(lpClass clazz, lpMethod method, lpVariant vars, int count)
{
	lpStackFrame frame = NULL;
	AddFrame(clazz, method, frame);
	try
	{
		frame->init(vars, count);
	}
	catch (...)
	{
		frames.pop_back();
		FreeStackFrame(frame);
		throw;
	}
	size_t saved_depth = unwind_stop_depth;
	unwind_stop_depth = frames.size() - 1;
	has_return = false;
	yield_pending = false;
	EventNotify result = start();
	unwind_stop_depth = saved_depth;
	return result;
}

EventNotify ThreadStack::executeNested(lpClass clazz, lpMethod method, lpVariant vars, int count)
{
	lpStackFrame frame = NULL;
	AddFrame(clazz, method, frame);
	try
	{
		frame->init(vars, count);
	}
	catch (...)
	{
		frames.pop_back();
		FreeStackFrame(frame);
		throw;
	}
	size_t saved_depth = unwind_stop_depth;
	unwind_stop_depth = frames.size() - 1;
	has_return = false;
	yield_pending = false;
	EventNotify result = start();
	// A blocking primitive suspended the coroutine while the native frame
	// (Method.invoke, JNI Call*Method) is still on the C stack.  Keep the
	// native alive: park, let other coroutines run and resume the invocation
	// so that its return value and exception semantics stay intact.
	Scheduler &sched = Scheduler::Instance();
	while (result == EN_YIELD || result == EN_SAFEPOINT)
	{
		// The suspended Java code may run under the global VM mutex (a class
		// initialiser resolved from getstatic/putstatic does).  Hand the mutex
		// back while parked: another carrier that needs it - including the one
		// that has to release a lock the initialiser waits for - would block
		// forever otherwise, and the guard would unwind on whatever carrier
		// resumes this coroutine.
		VMLockSuspension suspended = VMLockSuspend();
		// Other coroutines (including GC) must be able to run while this
		// invocation is parked, so the carrier thread is not "in native"
		// during the wait.
		sched.ExitNative();
		bool progressed = (result == EN_SAFEPOINT)
			? sched.CompleteSafepoint()
			: sched.AwaitCurrentResume(this);
		sched.EnterNative();
		VMLockResume(suspended);
		if (!progressed)
		{
			break;
		}
		result = start();
	}
	unwind_stop_depth = saved_depth;
	return result;
}

namespace {

thread_local ThreadStack *t_active_stack = NULL;

struct ActiveStackScope
{
	ThreadStack *saved;
	explicit ActiveStackScope(ThreadStack *ts) : saved(t_active_stack)
	{
		t_active_stack = ts;
	}
	~ActiveStackScope()
	{
		t_active_stack = saved;
	}
};

} // namespace

ThreadStack *DarksVM_ActiveThreadStack()
{
	return t_active_stack;
}

EventNotify ThreadStack::start()
{
	ActiveStackScope active_scope(this);
	while (LOOP_TRUE)
	{
		if (frames.empty())
		{
			return EN_RETURN;
		}
		// A nested execute() (JNI Call*Method or a native->Java callback)
		// must stop as soon as its own frame has returned; otherwise this
		// loop would resume the suspended caller frame while the native
		// function is still on the C stack.
		if (frames.size() <= unwind_stop_depth)
		{
			return EN_RETURN;
		}
		lpStackFrame top_frame = frames.back();
		if (!top_frame)
		{
			return EN_RETURN;
		}

		EventNotify ev = top_frame->Execute();
		if (ev == EN_POP)
		{
			Scheduler::Instance().ReleaseFrameMonitors(top_frame);
			FreeStackFrame(top_frame);
			frames.pop_back();
		}
		else if (ev == EN_KEEP)
		{
			continue;
		}
		else if (ev == EN_YIELD || ev == EN_SAFEPOINT)
		{
			// Suspend without touching the Java frame stack: the coroutine is
			// resumed by calling start() again.
			return ev;
		}
		else if (ev == EN_RETURN)
		{
			Scheduler::Instance().ReleaseFrameMonitors(top_frame);
			FreeStackFrame(top_frame);
			frames.pop_back();
			return EN_RETURN;
		}
		else if (ev == EN_EXCEPTION)
		{
			Scheduler::Instance().ReleaseFrameMonitors(top_frame);
			FreeStackFrame(top_frame);
			frames.pop_back();
			// Unwind the Java stack looking for an exception-table handler.
			// Frames at or below unwind_stop_depth belong to an outer
			// invocation (for example the native method that called us) and
			// must survive so the pending exception can be observed there.
			bool handled = false;
			while (frames.size() > unwind_stop_depth)
			{
				lpStackFrame caller = frames.back();
				if (caller && caller->HandleException())
				{
					handled = true;
					break;
				}
				Scheduler::Instance().ReleaseFrameMonitors(caller);
				FreeStackFrame(caller);
				frames.pop_back();
			}
			if (!handled)
			{
				return EN_EXCEPTION;
			}
		}
	}
}
