#pragma once

#include "vm/types.h"
#include "jmethod.h"

// Tier-2 LLVM JIT.
//
// A hot method is translated from bytecode to LLVM IR and compiled to native
// code with ORC (LLJIT).  Only a side-effect-free integer subset is accepted;
// every other method keeps using the interpreter or the lightweight threaded
// tier.  The generated body reads and writes the frame's existing local and
// operand slot arrays, so the conservative GC root scan, safepoints and the
// exception tables keep working unchanged.
//
// Configuration (read once per process):
//   DARKS_JVM_LLVM_JIT=1|on|true       enable (default: disabled)
//   DARKS_JVM_LLVM_JIT_THRESHOLD=N     invocations before compiling (default 50)
//   DARKS_JVM_LLVM_JIT_VERBOSE=1       log compiled/fallback decisions
namespace darksllvm {

// Signature of the generated body.
//
// Returns:
//   2  the method reached a return instruction (exit_pc points at it), and the
//      interpreter replays that single instruction;
//   an EventNotify value (EN_YIELD / EN_SAFEPOINT / EN_EXCEPTION) when the
//      per-instruction prologue asked to leave the compiled code;
//   0  the frame must continue in the interpreter at exit_pc.
typedef int (*Entry)(void *locals, int local_cap, void *operands,
                     int operand_cap, int operand_index, int *exit_pc,
                     int *exit_operand_index, void *frame,
                     int (*poll)(void *frame, int *exit_pc, int *exit_op,
                                 int target_pc, int operand_index));

struct Program
{
	Entry entry;
};

// True when the build has LLVM support and the runtime switch is on.
bool Enabled();

// Counts one invocation and returns the compiled program once the method is
// hot.  NULL when disabled, unsupported, or not compiled yet.
const Program *Acquire(lpMethod method);

} // namespace darksllvm