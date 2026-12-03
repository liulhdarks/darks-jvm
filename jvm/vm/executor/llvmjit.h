#pragma once

#include "vm/types.h"
#include "jmethod.h"

// Tier-2 LLVM JIT.
//
// A hot method is translated from bytecode to LLVM IR and compiled to native
// code with ORC (LLJIT).  The accepted subset is integer/control-flow
// instructions plus the operations the interpreter has to perform anyway:
// invokes, field and constant access, casts, arraylength, allocation and array
// element access.  Those are not
// translated; the generated code asks the interpreter to run exactly that one
// instruction, so virtual dispatch, native callees, synchronization, class
// initialisation, GC barriers and exception-table unwinding keep their usual
// semantics.  monitorenter/monitorexit run through a dedicated C++ helper on
// the frame's operand slots, athrow and invokedynamic are delegated to the
// interpreter's single-step handler, and tableswitch/lookupswitch lower to a
// native LLVM switch whose back edges keep their loop polls.  Everything else
// keeps using the interpreter or the lightweight threaded tier.  The generated
// body reads and writes the frame's existing local and
// operand slot arrays, so the conservative GC root scan, safepoints and the
// exception tables keep working unchanged, and the body can be re-entered at
// any bytecode boundary after a call, yield or caught exception.
//
// Configuration (read once per process):
//   DARKS_JVM_LLVM_JIT=0|off|false|no  disable the tier (default: enabled when
//                                      the LLVM tier was built)
//   DARKS_JVM_LLVM_JIT_THRESHOLD=N     invocations before compiling (default 50)
//   DARKS_JVM_LLVM_JIT_MIN_WORK=N      interpreted bytecodes before compiling
//                                      (default 500000, 0 disables the floor)
//   DARKS_JVM_LLVM_JIT_MAX_CODE=N      largest bytecode length that is
//                                      compiled (default 2048)
//   DARKS_JVM_LLVM_JIT_VERBOSE=1       log compiled/fallback decisions
//   DARKS_JVM_LLVM_JIT_SYNC=1          compile on the caller (test hook)
//
// The defaults are the finished tiering: a method must be called 50 times and
// have run at least 500000 interpreted bytecodes (about one compilation's
// worth of dispatch) before the background compiler sees it, and bodies above
// 2048 bytes stay interpreted.  Together they compile ~600 methods during a
// petclinic cold start instead of ~2300, which is what keeps the startup cost
// of the default-on tier below the work it saves.
namespace darksllvm {

// Signature of the generated body.
//
// pc_in makes the body re-entrant: it dispatches to the block of the bytecode
// that stopped it last time, so a call, a yield or a caught exception can hand
// control to the interpreter and come back at the published pc.  The operand
// stack lives in the frame's slot array, so no SSA value has to survive the
// boundary.
//
// Returns:
//   1  the frame keeps running: an invoked callee frame was pushed and the
//      interpreter loop has to execute it; the body resumes later at exit_pc;
//   2  ireturn/areturn: the return value is still on the operand stack
//      (exit_pc points at the return bytecode); the frame loop moves it to the
//      caller frame (or the thread result) and pops this frame;
//   8  _return: the frame loop pops this frame; a top-level frame records that
//      the method returned;
//   an EventNotify value (EN_YIELD / EN_SAFEPOINT / EN_EXCEPTION) when the
//      per-instruction prologue asked to leave the compiled code;
//   7  an exception was already routed by the interpreter step and has to be
//      propagated to the caller without running the tables again;
//   0  the frame must continue in the interpreter at exit_pc.
//
// The monitor helper runs monitorenter/monitorexit itself on the frame's
// operand slots instead of delegating the instruction to the interpreter; `op`
// is the bytecode (monitorenter or monitorexit).
typedef int (*Entry)(void *locals, int local_cap, void *operands,
                     int operand_cap, int operand_index, int pc_in,
                     int *exit_pc, int *exit_operand_index, void *frame,
                     int (*poll)(void *frame, int *exit_pc, int *exit_op,
                                 int target_pc, int operand_index),
                     int (*step)(void *frame, int target_pc, int operand_index,
                                 int *exit_pc, int *exit_op),
                     int (*monitor)(void *frame, int target_pc,
                                    int operand_index, int op,
                                    int *exit_pc, int *exit_op),
                     int (*field_read)(void *frame, int target_pc,
                                       int next_pc, int cp_index,
                                       int operand_index,
                                       int *exit_pc, int *exit_op));

struct Program
{
	Entry entry;
};

// True when the build has LLVM support and the runtime switch is on.
bool Enabled();

// Counts one invocation and returns the compiled program once the method is
// hot.  NULL when disabled, unsupported, or not compiled yet.
const Program *Acquire(lpMethod method);

// Stops the background compiler, finishing the jobs already queued, and waits
// for the worker.  The VM calls this before it frees class metadata: a queued
// method's bytecode and constant pool are not valid afterwards.  A later
// Acquire() after a new VM has been set up starts the worker again.
void Shutdown();

} // namespace darksllvm