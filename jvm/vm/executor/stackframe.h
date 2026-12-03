#pragma once

#include "vm/types.h"
#include "jclass.h"
#include "jmethod.h"
#include "localtable.h"
#include "operstack.h"
#include "exec_common.h"
#include "vm/classfiles/classloader.h"
#include "descriptor.h"
#include "jni/jni.h"

#include <utility>
#include <vector>

class ObjectHeap;

#define STATIC_METHOD 1
#define NORMAL_METHOD 2
#define SPECIAL_METHOD 3

namespace darksjit { struct Program; }
namespace darksllvm { struct Program; }

class JVM_API StackFrame
{

private:
	int pc;
	int last_pc;
	lpClassLoader class_loader;
	lpClass clazz;
	lpMethod method;
	bool inited;
	LPBYTE codes;
	U4 code_length;
	bool static_method;
	bool jit_checked;
	const darksjit::Program *jit_program;
	// LLVM tier: a compiled body driven from ExecuteLlvm.  It publishes its
	// pc and operand depth through JitPoll before every helper call.
	bool llvm_checked;
	const darksllvm::Program *llvm_program;
	// Set for frames driven by the lightweight JIT: a delegated bytecode must
	// return to ExecuteJit after one instruction so it can resume its own pc
	// map.  The default interpreter keeps dispatching inside ExecuteCode.
	bool single_step;
	lpThreadStack thread_stack;
	lpStackFrame prev_frame;
public:
	lpOperStack op_stack;
	lpLocalVarTable local_var_table;
	// One pool block holding this frame object, its operand stack and local
	// table and both slot arrays (see AllocStackFrame).  NULL when the slot
	// counts did not fit a pool class and the parts were allocated on their
	// own, which is what the destructor checks.
	void *frame_block;
	Slot *block_op_slots;
	Slot *block_lv_slots;
	JNIEnv *jni_env;
	// Monitors held by this frame (object monitors and class monitors).  They
	// are released when the frame is popped, which also covers exception
	// unwinding that skips monitorexit.
	std::vector<std::pair<LPOBJECT_REF, lpClass> > monitors_held;
	// Monitor acquired for a synchronized call but not yet attached to a
	// callee frame (native methods have no frame).
	LPOBJECT_REF pending_sync_obj;
	lpClass pending_sync_class;
	bool pending_sync_held;

public:
	StackFrame();

	StackFrame(lpThreadStack thread_stack, lpClass clazz, lpMethod method, lpClassLoader class_loader);

	~StackFrame();

	EventNotify Execute();

	void init(lpVariant vars = NULL, int count = 0);

	// Conservative root scan: every local variable and live operand stack slot
	// may hold an LPOBJECT_REF.
	void MarkRoots(ObjectHeap *heap);

	// Searches this frame's exception table at last_pc and, on a match,
	// replaces the operand stack with the exception and jumps to the handler.
	bool HandleException();

	// After a raise: returns EN_NOOP when the current frame caught it, else
	// EN_EXCEPTION so the caller unwinds.
	EventNotify ExceptionEvent();

	// True when the last operation parked this coroutine on another thread's
	// <clinit>.  Rewinds pc so the instruction is retried after resume.
	bool ClassInitParked();

	// Exceptions created by VM code bypass Throwable's constructor; fill the
	// stackTrace field from the live frames once, at the throw site.
	void AttachStackTrace(LPOBJECT_REF exception_ref);

	bool HasPendingException() const;

	// Diagnostics accessors (deadlock / starvation reports, ThreadMXBean).
	// Only read them for a coroutine that is not currently executing.
	lpClass GetDeclaringClass() const { return clazz; }
	lpMethod GetMethod() const { return method; }
	lpClassLoader GetClassLoader() const { return class_loader; }
	int GetInstructionPc() const { return last_pc; }

	// LLVM tier helper, called from generated code at every back edge: it
	// publishes the pc and operand depth into the frame (so the conservative
	// scan and exception handlers see an exact state) and then runs the same
	// prologue the interpreter uses for the target instruction.
	int JitPoll(int *exit_pc, int *exit_op, int target_pc, int operand_index);

	// LLVM tier helper, called from generated code at a call instruction: it
	// publishes the state and runs exactly that one instruction through the
	// interpreter (virtual dispatch, native callees, monitors, exception
	// tables) so the compiled body can resume at the published pc.
	int JitStep(int target_pc, int operand_index, int *exit_pc, int *exit_op);

	// LLVM tier helper for monitorenter/monitorexit: runs the monitor operation
	// on the frame's operand slots instead of delegating the single instruction
	// to the interpreter.
	int JitMonitor(int target_pc, int operand_index, int op, int *exit_pc,
	               int *exit_op);

	// LLVM tier helper for getfield: runs the prologue, then resolves and
	// performs the read directly on the frame's operand slots.  Failures go
	// through the frame's exception tables exactly like the interpreter's
	// getfield case, so the compiled body can keep running only when the pc
	// advanced to next_pc.
	int JitGetField(int target_pc, int next_pc, int cp_index,
	                int operand_index, int *exit_pc, int *exit_op);

private:

	EventNotify ExecuteCode();

	// Prologue shared by the interpreter and the JIT loop (safepoints,
	// pending coroutine events, last_pc bookkeeping).
	EventNotify BeginInstruction();

	// Cooperative preemption.  Runs on loop back edges only: a method that
	// does not branch backwards runs a bounded straight-line stretch, so the
	// per-instruction check the prologue used to carry is not needed.
	EventNotify CheckFairness();

	EventNotify Interpret();

	EventNotify ExecuteJit(const darksjit::Program *program);

	EventNotify ExecuteLlvm(const darksllvm::Program *program);

	// LLVM tier: the compiled body stopped on ireturn/areturn/freturn/_return.
	// Moves the return value to the caller frame (or the thread result)
	// exactly like the interpreter's return handler, so the frame loop can pop
	// this frame without replaying the bytecode.
	EventNotify NativeReturn(bool has_value);

	// LLVM tier: the compiled body stopped on lreturn/dreturn, which carry two
	// operand slots (long/double) like the interpreter's handler.
	EventNotify NativeReturnWide();

	U2 ReadU2();

	short ReadShort();
	int ReadInt();

	bool LoadConstant(int index, Slot &slot);

	bool LoadConstantW(int index, Slot &slot1, Slot &slot2);
	bool ExecuteNewObject(U2 index);
	bool ExecuteNewArray(U1 index);
	bool ExecuteNewObjectArray(U2 index);
	bool ExecuteNewMultiArray(U2 index, int count);
	bool ExecuteSpecial(int index);
	bool ExecuteStatic(int index);
	bool ExecuteVirtual(int index, int type);
	// Signature-polymorphic MethodHandle.invoke*/VarHandle access call sites.
	// The interpreter boxes the call-site arguments and calls a Java bridge
	// (invokePolymorphic/accessPolymorphic) instead of linking a fixed method.
	bool IsPolymorphicCallSite(MethodRefConstant *method_ref);
	bool ExecutePolymorphic(MethodRefConstant *method_ref, int kind);
	bool BoxPolymorphicValue(DATA_TYPE type, Slot low, Slot high,
	                         LPOBJECT_REF &boxed);
	bool ExecuteInvokeDynamic(U2 index);
	bool CloneArrayReceiver();
	bool InvokeLambda(int lambda_id, lpMethod call_method,
	                  const vector<TypeDesc> &call_args);
	bool InvokeProxy(lpObject object, lpMethod call_method,
	                 const vector<TypeDesc> &call_args,
	                 const TypeDesc &result_desc);

	// Runs a Java method on a nested ThreadStack frame and returns its value.
	// The caller's frame stays suspended (and therefore stays a GC root), so
	// this is only safe from inside ExecuteCode.
	bool InvokeJavaSync(lpClass target, lpMethod method,
	                    const std::vector<Slot> &vars, Slot &result,
	                    bool &wide);

	// Appends the Java string representation of a value to a UTF-16 buffer.
	bool AppendValueUnits(const TypeDesc &desc, Slot *slots,
	                      std::vector<uint16_t> &out);
	bool AppendStringRefUnits(LPOBJECT_REF ref, std::vector<uint16_t> &out);

	bool ExecuteNormalMethod(lpClass clazz, lpMethod method,
	                         const vector<TypeDesc> &type_desc);
	bool ExecuteNativeMethod(lpClass clazz, lpMethod method,
	                         const vector<TypeDesc> &type_desc,
	                         const TypeDesc &result_desc);

	// Operand-stack based array access.  The value/index/arrayref are peeked
	// (not popped) until validation succeeds, so a GC triggered while the
	// type check runs still traces the array and value through the frame.
	bool SetArrayIndex(int value_slots);
	bool LoadArray(DATA_TYPE data_type);
	bool ArrayLength();

	bool PutStatic(U2 index);
	bool GetStatic(U2 index);
	bool GetField(U2 index);
	bool PutField(U2 index);
	bool TryInline(lpClass declaring, lpMethod method,
	               const MethodDescriptor *desc);
	void TableSwitch();
	void LookupSwitch();
private:

	double popDouble();
	LONG64 popLong();
	bool StackToLocal(lpStackFrame frame, const MethodDescriptor *desc,
	                  bool this_var = true);
};
