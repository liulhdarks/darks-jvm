#include "stdafx.h"
#include "context.h"
#include "methodarea.h"
#include "scheduler.h"
#include "llvmjit.h"

lpObjectHeap VMContext::object_heap = NULL;
lpClassLoader VMContext::bootstrap_classloader = NULL;
lpNativeLibraryManager VMContext::native_libs = NULL;
thread_local LPOBJECT_REF VMContext::pending_exception = NULL;
std::vector<void*> VMContext::jni_envs;
size_t VMContext::requested_initial_heap = 0;
size_t VMContext::requested_max_heap = 0;

void VMContext::SetHeapLimits(size_t initial_bytes, size_t max_bytes)
{
	requested_initial_heap = initial_bytes;
	requested_max_heap = max_bytes;
}

LPOBJECT_REF VMContext::PendingException()
{
	return pending_exception;
}

void VMContext::SetPendingException(LPOBJECT_REF value)
{
	pending_exception = value;
}

bool VMContext::initialize()
{
	object_heap = new ObjectHeap();
	if (!object_heap)
	{
		return false;
	}
	object_heap->SetHeapLimits(requested_initial_heap, requested_max_heap);
	object_heap->initialize(1024);
	// The pending exception must stay alive while handlers run and while the
	// uncaught handler prints it.  Each OS thread registers its own TLS slot
	// when it attaches to the scheduler.
	VMContext::pending_exception = NULL;
	Scheduler::Instance().Initialize();
	bootstrap_classloader = new ClassLoader();
	if (!bootstrap_classloader)
	{
		return false;
	}
	native_libs = new NativeLibraryManager();
	if (!native_libs)
	{
		return false;
	}
	native_libs->LoadNativeLibrary("native");
	return true;
}

bool VMContext::destroy()
{
	// Stop coroutine workers before tearing down the heap they reference, so no
	// Java thread can make a new method hot once the compiler below stops.
	Scheduler::Instance().Shutdown();
	// The tier-2 compiler runs on its own thread and reads method bytecode and
	// constant pools; stop it before this teardown frees them.
	darksllvm::Shutdown();
	// Class statics belong to this VM instance; drop them before the heap
	// so the field values do not outlive the objects they point to.  The
	// FieldValues are retired first because interpreter caches may still name
	// them, and released once no GetStatic can run any more.
	MethodArea::ClearStaticFields();
	MethodArea::ReleaseRetiredStaticFields();
	VMContext::pending_exception = NULL;
	if (object_heap)
	{
		delete object_heap;
		object_heap = NULL;
	}
	if (bootstrap_classloader)
	{
		delete bootstrap_classloader;
		bootstrap_classloader = NULL;
	}
	if (native_libs)
	{
		delete native_libs;
		native_libs = NULL;
	}
	return true;
}