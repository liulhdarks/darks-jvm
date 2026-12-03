// java.lang.management diagnostics.
//
// ThreadMXBean used to report only the calling thread.  These natives expose
// the scheduler's diagnostic snapshot (every live coroutine, its Java state,
// its monitor and its Java frames), the wait-for-graph deadlock detector and
// the SIGQUIT dump request.  Rows are packed into strings so the Java side
// owns all object construction; the wire format is:
//
//   field '\x01' field ...                  (see kField* below)
//
// Fields: Thread.getId(), name, Java state code, daemon, inNative, kind,
// monitor text, blocker Thread.getId(), top-frame location, frames.
// Frames are '\x03'-separated, each "class\x02method\x02file\x02line".

#include "stdafx.h"
#include "jni_impl.h"

#include "vm/executor/scheduler.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

const char kFieldSep = '\x01';
const char kFrameFieldSep = '\x02';
const char kFrameSep = '\x03';

// The row format is delimiter based, so embedded separators (and newlines that
// would break the dump) are replaced.  Thread names are user controlled.
std::string Sanitize(const std::string &text)
{
	std::string out(text);
	for (size_t i = 0; i < out.size(); i++)
	{
		unsigned char c = static_cast<unsigned char>(out[i]);
		if (c == 0x01 || c == 0x02 || c == 0x03 || c == '\n' || c == '\r' || c == '\t')
		{
			out[i] = ' ';
		}
	}
	return out;
}

std::string Number(unsigned long long value)
{
	char buf[32];
	snprintf(buf, sizeof(buf), "%llu", value);
	return buf;
}

std::string SignedNumber(long long value)
{
	char buf[32];
	snprintf(buf, sizeof(buf), "%lld", value);
	return buf;
}

// Java Thread.State ordinal, matching Scheduler::JavaThreadState.
int JavaStateCode(const DiagThread &thread)
{
	switch (thread.state)
	{
	case CO_NEW: return 0;
	case CO_READY: return 1;
	case CO_RUNNING: return 1;
	case CO_SLEEPING: return 4;
	case CO_MONITOR: return 2;
	case CO_CLASSINIT: return 2;
	case CO_WAITING: return thread.wait_kind == CO_WAIT_TIMED ? 4 : 3;
	case CO_JOINING: return thread.wait_kind == CO_WAIT_TIMED ? 4 : 3;
	case CO_TERMINATED: return 5;
	default: return 1;
	}
}

std::string RowOf(const DiagThread &thread)
{
	std::string row;
	row += Number(thread.java_id);
	row += kFieldSep;
	row += Sanitize(thread.name);
	row += kFieldSep;
	row += Number(static_cast<unsigned long long>(JavaStateCode(thread)));
	row += kFieldSep;
	row += thread.daemon ? "1" : "0";
	row += kFieldSep;
	row += thread.in_native ? "1" : "0";
	row += kFieldSep;
	row += Number(static_cast<unsigned long long>(thread.kind));
	row += kFieldSep;
	row += Sanitize(thread.monitor);
	row += kFieldSep;
	long long owner_id = -1;
	if (thread.wait_target != 0)
	{
		// The main thread's id is 0, so "no blocker" needs its own value.
		owner_id = static_cast<long long>(thread.wait_target_java_id);
	}
	row += SignedNumber(owner_id);
	row += kFieldSep;
	row += Sanitize(thread.location);
	row += kFieldSep;
	for (size_t i = 0; i < thread.frames.size(); i++)
	{
		if (i > 0)
		{
			row += kFrameSep;
		}
		const DiagFrame &frame = thread.frames[i];
		row += Sanitize(frame.declaring_class);
		row += kFrameFieldSep;
		row += Sanitize(frame.method_name);
		row += kFrameFieldSep;
		row += Sanitize(frame.file_name);
		row += kFrameFieldSep;
		row += SignedNumber(static_cast<long long>(frame.line_number));
	}
	return row;
}

} // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_java_lang_management_ThreadDiagnostics_liveThreadCount(
	JNIEnv *env, jclass clazz)
{
	(void)env;
	(void)clazz;
	return static_cast<jint>(Scheduler::Instance().LiveThreadCount());
}

JNIEXPORT jint JNICALL Java_java_lang_management_ThreadDiagnostics_peakThreadCount(
	JNIEnv *env, jclass clazz)
{
	(void)env;
	(void)clazz;
	return static_cast<jint>(Scheduler::Instance().PeakThreadCount());
}

JNIEXPORT jlong JNICALL Java_java_lang_management_ThreadDiagnostics_startedThreadCount(
	JNIEnv *env, jclass clazz)
{
	(void)env;
	(void)clazz;
	return static_cast<jlong>(Scheduler::Instance().TotalStartedThreadCount());
}

JNIEXPORT jobjectArray JNICALL Java_java_lang_management_ThreadDiagnostics_takeSnapshot(
	JNIEnv *env, jclass clazz, jboolean with_frames)
{
	(void)clazz;
	std::vector<DiagThread> threads;
	Scheduler::Instance().SnapshotThreads(threads, with_frames != 0);
	jclass string_class = env->FindClass("java/lang/String");
	if (!string_class)
	{
		return NULL;
	}
	jobjectArray out = env->NewObjectArray(static_cast<jsize>(threads.size()),
	                                       string_class, NULL);
	if (!out)
	{
		return NULL;
	}
	for (size_t i = 0; i < threads.size(); i++)
	{
		std::string row = RowOf(threads[i]);
		jstring text = env->NewStringUTF(row.c_str());
		if (!text)
		{
			return NULL;
		}
		env->SetObjectArrayElement(out, static_cast<jsize>(i), text);
	}
	return out;
}

JNIEXPORT jlongArray JNICALL Java_java_lang_management_ThreadDiagnostics_deadlockedThreads(
	JNIEnv *env, jclass clazz)
{
	(void)clazz;
	std::vector<DiagThread> cycle;
	std::string report;
	if (!Scheduler::Instance().DetectDeadlock(cycle, report))
	{
		return NULL;
	}
	std::vector<jlong> ids;
	for (size_t i = 0; i < cycle.size(); i++)
	{
		jlong id = static_cast<jlong>(cycle[i].java_id);
		bool seen = false;
		for (size_t k = 0; k < ids.size(); k++)
		{
			if (ids[k] == id)
			{
				seen = true;
				break;
			}
		}
		if (!seen)
		{
			ids.push_back(id);
		}
	}
	jlongArray out = env->NewLongArray(static_cast<jsize>(ids.size()));
	if (!out)
	{
		return NULL;
	}
	if (!ids.empty())
	{
		env->SetLongArrayRegion(out, 0, static_cast<jsize>(ids.size()), ids.data());
	}
	return out;
}

JNIEXPORT void JNICALL Java_java_lang_management_ThreadDiagnostics_requestThreadDump(
	JNIEnv *env, jclass clazz)
{
	(void)env;
	(void)clazz;
	Scheduler::Instance().RequestThreadDump();
}

} // extern "C"
