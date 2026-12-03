#pragma once

#include "vm/types.h"
#include "vm/classfiles/constant.h"
#include "vm/executor/attributes.h"
#include "vm/executor/descriptor.h"
#include "jclass.h"

#include <atomic>

namespace darksjit { struct Program; }
namespace darksllvm { struct Program; }

// Parsed method descriptor, built once per Method and shared by every
// invocation (and by reflection/JNI call paths).
struct MethodDescriptor
{
	// Where one declared argument lands in the callee's local variables.
	struct ArgSlot
	{
		// First local slot, counted from the receiver (or from local 0 for a
		// static method).
		int offset;
		// Local slots the argument occupies: 1, or 2 for long/double.
		int width;
	};

	std::vector<TypeDesc> arg_types;
	TypeDesc result_desc;
	// Operand-stack slots occupied by the arguments; dispatch needs this on
	// every call and it never changes.
	int arg_slots;
	// Argument layout in declaration order, built with the descriptor.  The
	// call-frame move (StackFrame::StackToLocal) walks this instead of
	// re-deriving widths and local offsets from the TypeDesc vector.
	std::vector<ArgSlot> arg_layout;
};

class JVM_API Method : public CommonAttributes
{
public:
	U2 accFlag;
	lpUtf8Constant methodName;
	lpUtf8Constant methodDesc;
	U2 attrCount;

	lpCodeAttribute code_attr;
	lpException exception_attr;
	LPSTR fullName;
	lpClass clazz;
	LPSTR jni_method_name;

	// Lightweight-JIT state.  Kept per method so the invocation hot path does
	// not take a global lock: 0 = never invoked, 1 = a thread is compiling,
	// 2 = program published, 3 = compilation not possible.
	std::atomic<int> jit_state;
	std::atomic<int> jit_hit_count;
	std::atomic<const darksjit::Program *> jit_program;

	// LLVM tier state, same protocol: 0 = never invoked, 1 = a coroutine is
	// compiling, 2 = program published, 3 = outside the supported subset.
	std::atomic<int> llvm_state;
	std::atomic<int> llvm_hit_count;
	std::atomic<const darksllvm::Program *> llvm_program;

	// Bounded inlining plan (see StackFrame::TryInline).  inline_kind is 0
	// until analysed; inline_cp holds the getfield/putfield constant index.
	std::atomic<int> inline_kind;
	std::atomic<int> inline_cp;

	// Coroutine-blocking primitive, classified on the first call so that
	// the invoke path does not compare the declaring class and method
	// names on every invocation: -1 = not yet classified, 0 = ordinary
	// method, 1 = Thread.sleep0, 2 = Thread.yield0, 3 = Thread.join0,
	// 4 = Object.wait, 5 = Object.notify, 6 = Object.notifyAll.
	std::atomic<int> entry_kind;

	// Native binding: set by RegisterNatives, or memoised on first dlsym
	// resolution.  A NULL binding means "resolve on next call".
	std::atomic<void *> registered_native;
	std::atomic<void *> native_binding;

	// Lazily parsed method descriptor (NULL until first use).
	std::atomic<MethodDescriptor *> descriptor;
public:
	Method();

	~Method();

	bool isNative()
	{
		return (accFlag & ACM_NATIVE) != 0;
	}

	bool isStatic()
	{
		return (accFlag & ACM_STATIC) != 0;
	}

	bool isSpecial()
	{
		// "<init>" is the only special name, and this test sits on the
		// invoke path of every interpreted call site.  Compare in place
		// instead of going through libc strcmp; the name is a
		// NUL-terminated Utf8Constant.
		const char *name = methodName ? methodName->GetName() : NULL;
		return name && name[0] == '<' && name[1] == 'i' && name[2] == 'n' &&
		       name[3] == 'i' && name[4] == 't' && name[5] == '>' &&
		       name[6] == '\0';
	}

	bool isFinal()
	{
		return (accFlag & ACM_FINAL) != 0;
	}

	LPSTR GetJniName();

	// Returns the shared parsed descriptor, or NULL when the descriptor is
	// missing or malformed (the caller reports the same failure it would
	// have produced by parsing inline).
	const MethodDescriptor *GetDescriptor();
};

typedef Method *lpMethod;