// java.lang.Thread / Object monitor natives.
//
// The interpreter intercepts the blocking forms (Thread.sleep/yield/join and
// Object.wait/notify) before libffi dispatch so a coroutine can suspend.  The
// functions below are the fallback used when the same natives are invoked from
// JNI (Call*Method) or reflection, where the calling C stack cannot be
// suspended; they fall back to OS-level behaviour or report an explicit
// UnsupportedOperationException instead of pretending to work.

#include "stdafx.h"
#include "jni_impl.h"

#include "vm/executor/scheduler.h"
#include "vm/executor/deterministic.h"
#include "vm/executor/context.h"
#include "vm/executor/objectheap.h"
#include "vm/executor/jobject.h"
#include "vm/executor/jfield.h"
#include "vm/executor/javaexception.h"
#include "vm/executor/vmmutex.h"
#include "vm/executor/gc/gcbarrier.h"
#include "vm/classfiles/classloader.h"

#include <cstdio>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace {

void SetRawField(LPOBJECT_REF ref, const char *name, const Variant &value)
{
	VMLock lk;
	lpObject obj = NULL;
	if (!ref || !VMContext::object_heap || !VMContext::object_heap->GetObject(ref, obj) || !obj)
	{
		return;
	}
	// Instance fields live in the slot layout, so resolve the bare name there.
	for (lpClass c = obj->obj_class; c; c = c->super_class)
	{
		for (int i = 0; i < c->fieldCount; i++)
		{
			lpField field = c->fields ? c->fields[i] : NULL;
			if (!field || (field->accFlag & ACF_STATIC) != 0 || field->slot < 0 ||
			    !field->fieldName || !field->fieldName->GetName())
			{
				continue;
			}
			if (strcmp(field->fieldName->GetName(), name) != 0 ||
			    static_cast<size_t>(field->slot) >= obj->instance_slots.size())
			{
				continue;
			}
			lpFieldValue fv = obj->instance_slots[field->slot];
			if (!fv)
			{
				continue;
			}
			if (FieldHoldsReference(fv->field))
			{
				LPOBJECT_REF old_ref = fv->field_value.heapPtr;
				fv->field_value = value;
				GCBarrierWrite(old_ref, value.heapPtr, GCBarrier::FIELD);
			}
			else
			{
				fv->field_value = value;
			}
			return;
		}
	}
}

void ThrowUnsupported(const char *what)
{
	VMContext::SetPendingException(CreateJavaException(
		"java/lang/UnsupportedOperationException", what));
}

LPOBJECT_REF CreateThreadObject()
{
	lpCoroutine co = Scheduler::CurrentJavaThread();
	if (!co)
	{
		return NULL;
	}
	if (co->thread_ref)
	{
		return co->thread_ref;
	}
	if (!VMContext::bootstrap_classloader || !VMContext::object_heap)
	{
		return NULL;
	}
	lpClass thread_class = NULL;
	if (!VMContext::bootstrap_classloader->FindClass("java/lang/Thread", thread_class) ||
	    !thread_class)
	{
		return NULL;
	}
	LPOBJECT_REF ref = NULL;
	if (!VMContext::object_heap->NewObject(thread_class, ref) || !ref)
	{
		return NULL;
	}
	// The fields below allocate (name string, class resolution): keep the
	// half-built Thread object and its name reachable across collections.
	GCRootScope root_ref(VMContext::object_heap, &ref);

	LPOBJECT_REF name_ref = NULL;
	GCRootScope root_name(VMContext::object_heap, &name_ref);
	VMContext::object_heap->NewStringObject(const_cast<LPSTR>("main"), 4, name_ref);
	if (name_ref)
	{
		Variant v;
		v.heapPtr = name_ref;
		SetRawField(ref, "name", v);
	}
	Variant flag;
	flag.iValue = 1;
	SetRawField(ref, "alive", flag);
	SetRawField(ref, "started", flag);
	flag.iValue = 0;
	SetRawField(ref, "daemon", flag);
	SetRawField(ref, "priority", flag);
	Variant tid;
	tid.lValue = 0;
	SetRawField(ref, "tid", tid);
	return ref;
}

// Class initialisation runs on a nested executor with no coroutine attached,
// so Scheduler::Current() is NULL while <clinit> executes.  Java code in a
// static initializer may still ask for the current thread (ThreadLocal, for
// example), which must not observe null.  Hand out one process-wide implicit
// Thread object for that window.
LPOBJECT_REF EnsureImplicitThreadObject()
{
	static LPOBJECT_REF implicit_ref = NULL;
	static bool slot_registered = false;
	static std::mutex implicit_mutex;
	std::lock_guard<std::mutex> lock(implicit_mutex);
	if (!VMContext::object_heap)
	{
		return NULL;
	}
	if (!slot_registered)
	{
		VMContext::object_heap->AddRootSlot(&implicit_ref);
		slot_registered = true;
	}
	if (!implicit_ref)
	{
		implicit_ref = CreateThreadObject();
	}
	return implicit_ref;
}

LPOBJECT_REF EnsureCurrentThreadObject()
{
	lpCoroutine co = Scheduler::Current();
	if (!co)
	{
		// Nested executor (class initialisation) cleared the coroutine for
		// this OS thread; keep reporting the owning Java thread so that its
		// context class loader and thread locals remain visible.
		LPOBJECT_REF owner = Scheduler::CurrentThreadObject();
		if (owner)
		{
			return owner;
		}
		return EnsureImplicitThreadObject();
	}
	if (co->thread_ref)
	{
		return co->thread_ref;
	}
	LPOBJECT_REF ref = CreateThreadObject();
	if (!ref)
	{
		return NULL;
	}
	// Register as the coroutine's Thread object immediately: the slot is a GC
	// root, so the object survives while it is populated.
	co->thread_ref = ref;
	return ref;
}

} // namespace

extern "C" {

JNIEXPORT void JNICALL Java_java_lang_Thread_start0(JNIEnv *env, jobject thiz)
{
	(void)env;
	if (!Scheduler::Instance().StartThread(JniRef(thiz)))
	{
		VMContext::SetPendingException(CreateJavaException(
			"java/lang/IllegalThreadStateException", "cannot start thread"));
	}
}

JNIEXPORT void JNICALL Java_java_lang_Thread_startVirtual0(JNIEnv *env, jobject thiz)
{
	(void)env;
	if (!Scheduler::Instance().StartVirtualThread(JniRef(thiz)))
	{
		VMContext::SetPendingException(CreateJavaException(
			"java/lang/IllegalThreadStateException", "cannot start virtual thread"));
	}
}

JNIEXPORT void JNICALL Java_java_lang_Thread_sleep0(JNIEnv *env, jclass clazz, jlong millis)
{
	(void)env;
	(void)clazz;
	if (millis > 0)
	{
		// Interpreted code suspends on the scheduler and uses the virtual
		// clock; this native path is only reached from JNI/reflection, where
		// the C stack cannot be suspended.  In deterministic mode it must not
		// sleep on the wall clock, so mark the boundary and return.
		DarksDeterministic &det = DarksDeterministic::Instance();
		if (det.Enabled())
		{
			det.Boundary("thread.sleep.native");
			return;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<long long>(millis)));
	}
}

JNIEXPORT void JNICALL Java_java_lang_Thread_yield0(JNIEnv *env, jclass clazz)
{
	(void)env;
	(void)clazz;
	std::this_thread::yield();
}

JNIEXPORT void JNICALL Java_java_lang_Thread_join0(JNIEnv *env, jobject thiz, jlong millis)
{
	(void)env;
	// Fallback path only (reflection/JNI invocation): poll the alive flag.
	LPOBJECT_REF target = JniRef(thiz);
	DarksDeterministic &det = DarksDeterministic::Instance();
	if (det.Enabled())
	{
		// Same limitation as sleep0: a native frame cannot be suspended, and
		// wall-clock polling would break reproducibility.
		det.Boundary("thread.join.native");
		return;
	}
	long long waited = 0;
	while (Scheduler::Instance().ThreadAlive(target))
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
		waited += 1;
		if (millis > 0 && waited >= millis)
		{
			break;
		}
	}
}

JNIEXPORT void JNICALL Java_java_lang_Thread_interrupt0(JNIEnv *env, jobject thiz)
{
	(void)env;
	Scheduler::Instance().InterruptThread(JniRef(thiz));
}

JNIEXPORT jboolean JNICALL Java_java_lang_Thread_isInterrupted0(JNIEnv *env, jobject thiz,
                                                                jboolean clear)
{
	(void)env;
	return Scheduler::Instance().IsInterrupted(JniRef(thiz), clear != 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_java_lang_Thread_interrupted0(JNIEnv *env, jclass clazz)
{
	(void)env;
	(void)clazz;
	LPOBJECT_REF ref = EnsureCurrentThreadObject();
	return Scheduler::Instance().IsInterrupted(ref, true) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jobject JNICALL Java_java_lang_Thread_currentThread0(JNIEnv *env, jclass clazz)
{
	(void)clazz;
	LPOBJECT_REF ref = EnsureCurrentThreadObject();
	if (!ref)
	{
		return NULL;
	}
	jobject result = JniObject(ref);
	JniAddLocalRef(env, result);
	return result;
}

JNIEXPORT jint JNICALL Java_java_lang_Thread_state0(JNIEnv *env, jobject thiz)
{
	(void)env;
	return static_cast<jint>(Scheduler::Instance().JavaThreadState(JniRef(thiz)));
}

// ---- Object monitor fallbacks --------------------------------------------
JNIEXPORT void JNICALL Java_java_lang_Object_wait(JNIEnv *env, jobject thiz)
{
	(void)env;
	(void)thiz;
	ThrowUnsupported("Object.wait() is only supported from interpreted code");
}

JNIEXPORT void JNICALL Java_java_lang_Object_wait__J(JNIEnv *env, jobject thiz, jlong millis)
{
	(void)env;
	(void)thiz;
	(void)millis;
	ThrowUnsupported("Object.wait(long) is only supported from interpreted code");
}

JNIEXPORT void JNICALL Java_java_lang_Object_wait__JI(JNIEnv *env, jobject thiz,
                                                      jlong millis, jint nanos)
{
	(void)env;
	(void)thiz;
	(void)millis;
	(void)nanos;
	ThrowUnsupported("Object.wait(long,int) is only supported from interpreted code");
}

JNIEXPORT void JNICALL Java_java_lang_Object_notify(JNIEnv *env, jobject thiz)
{
	(void)env;
	(void)thiz;
	ThrowUnsupported("Object.notify() is only supported from interpreted code");
}

JNIEXPORT void JNICALL Java_java_lang_Object_notifyAll(JNIEnv *env, jobject thiz)
{
	(void)env;
	(void)thiz;
	ThrowUnsupported("Object.notifyAll() is only supported from interpreted code");
}

} // extern "C"
