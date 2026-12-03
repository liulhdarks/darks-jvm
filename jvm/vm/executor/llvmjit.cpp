#include "stdafx.h"
#include "llvmjit.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef DARKS_JVM_HAVE_LLVM

#include "llvm/AsmParser/Parser.h"
#include "llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h"
#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/ExecutionEngine/Orc/ThreadSafeModule.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"

// code.h defines the bytecode opcodes as macros, and several of those names
// (lshr, lshr...) collide with LLVM identifiers.  It must therefore come after
// every LLVM header.
#include "code.h"

namespace darksllvm {

namespace {

// EventNotify values the generated code returns unchanged; keep the numbers in
// sync with exec_common.h without including it here (the LLVM headers must be
// the only heavy dependency of this translation unit).
enum
{
	STATUS_DEOPT = 0,
	STATUS_KEEP = 1,         // == EN_KEEP: a callee frame was pushed
	STATUS_RETURNED = 2,     // == EN_POP, value on the operand stack
	STATUS_EXCEPTION = 3,    // == EN_EXCEPTION
	STATUS_NOOP = 4,         // == EN_NOOP, only used by the poll helper
	STATUS_YIELD = 5,        // == EN_YIELD
	STATUS_SAFEPOINT = 6,    // == EN_SAFEPOINT
	// The interpreter step already ran the exception tables and found no
	// handler in this frame; the caller loop must unwind without a second
	// ExceptionEvent() (which would attach the stack trace twice).
	STATUS_UNWIND = 7,
	// _return: no value to hand to the caller, the frame loop only pops.
	STATUS_RETURNED_VOID = 8,
	// lreturn/dreturn: two slots on the operand stack form the value.
	STATUS_RETURNED_WIDE = 9
};

struct ProgramPool
{
	std::mutex mutex;
	std::vector<Program *> programs;
};

ProgramPool &GetProgramPool()
{
	// Process-lifetime: the background compiler may still publish a program
	// while exit handlers run, so the pool must not be torn down at exit.
	static ProgramPool *pool = new ProgramPool();
	return *pool;
}

bool ReadEnabled()
{
	// The tier is on unless the environment turns it off.  A build without the
	// LLVM tier compiles Enabled() to false, so this only sets the runtime
	// default; DARKS_JVM_LLVM_JIT=0 still selects the interpreter for tests and
	// for a deployment that wants the deterministic single-tier profile.
	const char *value = getenv("DARKS_JVM_LLVM_JIT");
	if (!value || !value[0])
	{
		return true;
	}
	if (strcmp(value, "0") == 0 || strcmp(value, "off") == 0 ||
	    strcmp(value, "false") == 0 || strcmp(value, "no") == 0)
	{
		return false;
	}
	return true;
}

int ReadThreshold()
{
	const char *value = getenv("DARKS_JVM_LLVM_JIT_THRESHOLD");
	if (!value || !value[0])
	{
		return 50;
	}
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (end == value || parsed <= 0)
	{
		return 50;
	}
	if (parsed > 1000000)
	{
		parsed = 1000000;
	}
	return static_cast<int>(parsed);
}

// A compilation measures ~9 ms on a cold petclinic start (logs/r6-jit-cost.md),
// so a method that has only run a handful of bytecodes is a net loss to compile.
// The hit threshold alone cannot express that: 50 hits of a 10-byte getter is
// 500 interpreted instructions, far less than one compilation.  The floor is
// therefore expressed in interpreted work, hits times code length, and set so
// that a method has to have burned about one compilation's worth of
// interpreted time before the tier commits: 500000 bytecodes is roughly 15 ms
// at ~30 ns per dispatch.  With it, a cold start compiles 603 methods instead
// of 2347 and reaches READY 10.6% sooner, while the steady mix gains 2.8%
// (logs/r6-jit-cost.md).  DARKS_JVM_LLVM_JIT_MIN_WORK=0 disables the floor (the
// tests use it to keep the tier eager at DARKS_JVM_LLVM_JIT_THRESHOLD=1).
int ReadMinWork()
{
	const char *value = getenv("DARKS_JVM_LLVM_JIT_MIN_WORK");
	if (!value || !value[0])
	{
		return 500000;
	}
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (end == value || parsed < 0)
	{
		return 500000;
	}
	if (parsed > 100000000)
	{
		parsed = 100000000;
	}
	return static_cast<int>(parsed);
}

// Materialising one method is not linear in its bytecode: the IR is roughly
// 200 bytes per bytecode and both the O2 pipeline and LLJIT's codegen grow
// faster than that, so a 1.3 KB method already costs 0.3 s while the 4.5 KB
// CharacterDataLatin1.<clinit> costs 4.2 s (3.6 s in lookup alone).  A method
// above the cap stays interpreted, which keeps the worst case of one
// compilation bounded and lets the hit threshold and the work floor stay low.
// 2048 keeps every method a petclinic cold start compiles (the largest is
// 1274 bytes, 0.31 s) and excludes the 4.5 KB outlier.
int ReadMaxCode()
{
	const char *value = getenv("DARKS_JVM_LLVM_JIT_MAX_CODE");
	if (!value || !value[0])
	{
		return 2048;
	}
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (end == value || parsed <= 0)
	{
		return 2048;
	}
	if (parsed > 16384)
	{
		parsed = 16384;
	}
	return static_cast<int>(parsed);
}

bool Verbose()
{
	const char *value = getenv("DARKS_JVM_LLVM_JIT_VERBOSE");
	return value && value[0] && strcmp(value, "0") != 0;
}

// Deterministic tests assert the compiled/fallback lines, so they can ask for
// the old in-line compilation.  Production keeps compilation on the background
// worker and lets the caller keep interpreting its method.
bool SynchronousCompile()
{
	const char *value = getenv("DARKS_JVM_LLVM_JIT_SYNC");
	return value && value[0] && strcmp(value, "0") != 0;
}

// One line per compilation with the wall time of each stage and the method's
// bytecode length, so the cost of the tier can be attributed per method
// without a sampling profiler:
//   [llvmjit-prof] total build parse opt code code_len name
bool ProfEnabled()
{
	const char *value = getenv("DARKS_JVM_LLVM_JIT_PROF");
	return value && value[0] && strcmp(value, "0") != 0;
}

long long NsSince(std::chrono::steady_clock::time_point start)
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now() - start).count();
}

llvm::orc::LLJIT *GetJit(std::string &error)
{
	static llvm::orc::LLJIT *jit = NULL;
	static bool failed = false;
	static std::once_flag once;
	std::call_once(once, []() {
		llvm::InitializeNativeTarget();
		llvm::InitializeNativeTargetAsmPrinter();
		llvm::InitializeNativeTargetAsmParser();
		auto builder = llvm::orc::JITTargetMachineBuilder::detectHost();
		if (!builder)
		{
			failed = true;
			llvm::consumeError(builder.takeError());
			return;
		}
		builder->setCodeGenOptLevel(llvm::CodeGenOpt::Default);
		llvm::orc::LLJITBuilder jit_builder;
		jit_builder.setJITTargetMachineBuilder(std::move(*builder));
		auto created = jit_builder.create();
		if (!created)
		{
			failed = true;
			llvm::consumeError(created.takeError());
			return;
		}
		jit = created->release();
	});
	if (failed)
	{
		error = "LLJIT initialisation failed";
		return NULL;
	}
	return jit;
}

unsigned short U2At(const U1 *codes, int pc)
{
	return static_cast<unsigned short>((codes[pc] << 8) | codes[pc + 1]);
}

short S2At(const U1 *codes, int pc)
{
	return static_cast<short>(U2At(codes, pc));
}

int S4At(const U1 *codes, int pc)
{
	const unsigned int v = (static_cast<unsigned int>(codes[pc]) << 24) |
		(static_cast<unsigned int>(codes[pc + 1]) << 16) |
		(static_cast<unsigned int>(codes[pc + 2]) << 8) |
		static_cast<unsigned int>(codes[pc + 3]);
	return static_cast<int>(v);
}

struct Decoded
{
	int pc;
	int next;
	int target;
	int a;
	int b;
	unsigned char op;
	// tableswitch/lookupswitch payload: (key, target pc) pairs.
	std::vector<std::pair<int, int> > cases;
	int default_target;
};

// Bytecode length for the opcodes accepted by this tier. Returns -1 for
// anything else, which makes the whole method unsupported.
int OpLength(unsigned char op)
{
	switch (op)
	{
	case nop:
	case aconst_null:
	case iconst_m1: case iconst_0: case iconst_1: case iconst_2:
	case iconst_3: case iconst_4: case iconst_5:
	case lconst_0: case lconst_1:
	case fconst_0: case fconst_1: case fconst_2:
	case dconst_0: case dconst_1:
	case _pop: case _pop2:
	case dup: case dup2:
	case dup_x1: case dup_x2: case dup2_x1: case dup2_x2: case _swap:
	case iadd: case isub: case imul:
	case iand: case ior: case ixor:
	case ishl: case ishr: case iushr:
	case ineg:
	case ladd: case lsub: case lmul: case ldiv: case lrem: case lneg:
	case land: case lor: case lxor: case lshl: case lshr: case lushr:
	case fadd: case fsub: case fmul: case fdiv: case frem: case fneg:
	case dadd: case dsub: case dmul: case ddiv: case drem: case dneg:
	case idiv: case irem:
	case lcmp: case fcmpl: case fcmpg: case dcmpl: case dcmpg:
	case i2b: case i2c: case i2s:
	case i2l: case i2f: case i2d:
	case l2i: case l2f: case l2d:
	case f2i: case f2l: case f2d:
	case d2i: case d2l: case d2f:
	case ireturn: case lreturn: case freturn: case dreturn: case areturn:
	case _return:
		return 1;

	case bipush:
	case iload: case aload:
	case lload: case dload: case fload:
	case istore: case astore:
	case lstore: case dstore: case fstore:
		return 2;
	case iload_0: case iload_1: case iload_2: case iload_3:
	case aload_0: case aload_1: case aload_2: case aload_3:
	case lload_0: case lload_1: case lload_2: case lload_3:
	case dload_0: case dload_1: case dload_2: case dload_3:
	case fload_0: case fload_1: case fload_2: case fload_3:
	case istore_0: case istore_1: case istore_2: case istore_3:
	case astore_0: case astore_1: case astore_2: case astore_3:
	case lstore_0: case lstore_1: case lstore_2: case lstore_3:
	case dstore_0: case dstore_1: case dstore_2: case dstore_3:
	case fstore_0: case fstore_1: case fstore_2: case fstore_3:
		return 1;

	case newarray:
		return 2;

	case sipush:
	case iinc:
	case ifeq: case ifne: case iflt: case ifge: case ifgt: case ifle:
	case if_icmpeq: case if_icmpne: case if_icmplt:
	case if_icmpge: case if_icmpgt: case if_icmple:
	case if_acmpeq: case if_acmpne:
	case ifnull: case ifnonnull:
	case _goto:
	case invokespecial: case invokestatic: case invokevirtual:
	case getfield: case putfield: case getstatic: case putstatic:
	case ldc_w: case ldc2_w:
	case checkcast: case instanceof:
	case _new: case anewarray:
		return 3;

	case multianewarray:
		return 4;

	case invokeinterface:
		return 5;

	case ldc:
		return 2;

	case invokedynamic:
		return 5;

	case monitorenter: case monitorexit:
	case athrow:
		return 1;

	case arraylength:
	case iaload: case laload: case faload: case daload:
	case aaload: case baload: case caload: case saload:
	case iastore: case lastore: case fastore: case dastore:
	case aastore: case bastore: case castore: case sastore:
		return 1;

	default:
		return -1;
	}
}

// Fills `d` for a tableswitch/lookupswitch at `start`.  Both are padded to a
// 4-byte boundary relative to the method start and carry signed 4-byte
// offsets relative to the opcode's own pc.
bool DecodeSwitch(const U1 *codes, int length, int start, Decoded &d,
                  std::string &why)
{
	const int base = start + 1 + ((4 - ((start + 1) % 4)) % 4);
	if (base + 8 > length)
	{
		why = "truncated switch";
		return false;
	}
	d.default_target = start + S4At(codes, base);
	if (d.op == tableswitch)
	{
		if (base + 12 > length)
		{
			why = "truncated tableswitch";
			return false;
		}
		const int low = S4At(codes, base + 4);
		const int high = S4At(codes, base + 8);
		const long long count = static_cast<long long>(high) - low + 1;
		if (count < 0 || count > 0x100000 ||
		    static_cast<long long>(base) + 12 + 4 * count > length)
		{
			why = "bad tableswitch";
			return false;
		}
		for (long long i = 0; i < count; i++)
		{
			d.cases.push_back(std::make_pair(
				static_cast<int>(low + i),
				start + S4At(codes, base + 12 + 4 * static_cast<int>(i))));
		}
		d.next = base + 12 + 4 * static_cast<int>(count);
		return true;
	}
	const int npairs = S4At(codes, base + 4);
	if (npairs < 0 ||
	    static_cast<long long>(base) + 8 + 8LL * npairs > length)
	{
		why = "bad lookupswitch";
		return false;
	}
	for (int i = 0; i < npairs; i++)
	{
		d.cases.push_back(std::make_pair(
			S4At(codes, base + 8 + 8 * i),
			start + S4At(codes, base + 12 + 8 * i)));
	}
	d.next = base + 8 + 8 * npairs;
	return true;
}

bool Decode(const U1 *codes, int length, std::vector<Decoded> &out, std::string &why)
{
	int pc = 0;
	while (pc < length)
	{
		const int start = pc;
		const unsigned char op = codes[pc];
		Decoded d;
		d.pc = start;
		d.next = start;
		d.target = -1;
		d.a = 0;
		d.b = 0;
		d.op = op;
		d.default_target = -1;
		int len;
		if (op == tableswitch || op == lookupswitch)
		{
			if (!DecodeSwitch(codes, length, start, d, why))
			{
				return false;
			}
			out.push_back(d);
			pc = d.next;
			continue;
		}
		len = OpLength(op);
		if (len < 0)
		{
			char buf[64];
			snprintf(buf, sizeof(buf), "opcode %u at %d", op, start);
			why = buf;
			return false;
		}
		if (start + len > length)
		{
			why = "truncated bytecode";
			return false;
		}
		d.next = start + len;
		switch (op)
		{
		case bipush:
			d.a = static_cast<signed char>(codes[start + 1]);
			break;
		case sipush:
			d.a = S2At(codes, start + 1);
			break;
		case iload: case aload: case istore: case astore:
		case lload: case dload: case fload:
		case lstore: case dstore: case fstore:
			d.a = codes[start + 1];
			break;
		case iload_0: case iload_1: case iload_2: case iload_3:
			d.a = op - iload_0;
			break;
		case aload_0: case aload_1: case aload_2: case aload_3:
			d.a = op - aload_0;
			break;
		case lload_0: case lload_1: case lload_2: case lload_3:
			d.a = op - lload_0;
			break;
		case dload_0: case dload_1: case dload_2: case dload_3:
			d.a = op - dload_0;
			break;
		case fload_0: case fload_1: case fload_2: case fload_3:
			d.a = op - fload_0;
			break;
		case istore_0: case istore_1: case istore_2: case istore_3:
			d.a = op - istore_0;
			break;
		case astore_0: case astore_1: case astore_2: case astore_3:
			d.a = op - astore_0;
			break;
		case lstore_0: case lstore_1: case lstore_2: case lstore_3:
			d.a = op - lstore_0;
			break;
		case dstore_0: case dstore_1: case dstore_2: case dstore_3:
			d.a = op - dstore_0;
			break;
		case fstore_0: case fstore_1: case fstore_2: case fstore_3:
			d.a = op - fstore_0;
			break;
		case iinc:
			d.a = codes[start + 1];
			d.b = static_cast<signed char>(codes[start + 2]);
			break;
		case ifeq: case ifne: case iflt: case ifge: case ifgt: case ifle:
		case if_icmpeq: case if_icmpne: case if_icmplt:
		case if_icmpge: case if_icmpgt: case if_icmple:
		case if_acmpeq: case if_acmpne:
		case ifnull: case ifnonnull:
			d.target = start + S2At(codes, start + 1);
			break;
		case _goto:
			d.target = start + S2At(codes, start + 1);
			break;
		case getfield:
			d.a = U2At(codes, start + 1);
			break;
		default:
			break;
		}
		out.push_back(d);
		pc = d.next;
	}
	return !out.empty();
}

class IrBuilder
{
public:
	IrBuilder(int max_local, int max_stack)
		: max_local(max_local), max_stack(max_stack), temp_id(0),
		  block_id(0), cast_id(0)
	{
	}

	std::string Build(const std::vector<Decoded> &insns, const std::string &fn)
	{
		out = "define i32 @" + fn +
			"(i8* %locals, i32 %local_cap, i8* %ops, i32 %op_cap, "
			"i32 %op_in, i32 %pc_in, i32* %exit_pc, i32* %exit_op, "
			"i8* %frame, i32 (i8*, i32*, i32*, i32, i32)* %poll, "
			"i32 (i8*, i32, i32, i32*, i32*)* %step, "
			"i32 (i8*, i32, i32, i32, i32*, i32*)* %monitor, "
			"i32 (i8*, i32, i32, i32, i32, i32*, i32*)* %field_read) {\n";
		out += "entry:\n";
		out += "  %sp = alloca i32, align 4\n";
		out += "  %locals8 = bitcast i8* %locals to i64*\n";
		out += "  %ops8 = bitcast i8* %ops to i64*\n";
		out += "  store i32 %op_in, i32* %sp, align 4\n";
		const std::string ok_local = Temp();
		const std::string ok_ops = Temp();
		const std::string ok = Temp();
		out += "  " + ok_local + " = icmp sge i32 %local_cap, " + Int(max_local) + "\n";
		out += "  " + ok_ops + " = icmp sge i32 %op_cap, " + Int(max_stack) + "\n";
		out += "  " + ok + " = and i1 " + ok_local + ", " + ok_ops + "\n";
		out += "  br i1 " + ok + ", label %dispatch, label %deopt\n";
		// Re-entry can land on any bytecode boundary: a call, a yield or a
		// caught exception publishes the pc and the compiled body resumes
		// there.  All state lives in the frame slots, so every block is a
		// valid entry point.
		out += "dispatch:\n";
		out += "  switch i32 %pc_in, label %deopt [ ";
		for (size_t i = 0; i < insns.size(); i++)
		{
			out += "i32 " + Int(insns[i].pc) + ", label %" + BcLabel(insns[i].pc) + " ";
		}
		out += "]\n";
		out += "deopt:\n";
		out += "  store i32 %pc_in, i32* %exit_pc, align 4\n";
		out += "  store i32 %op_in, i32* %exit_op, align 4\n";
		out += "  ret i32 0\n";

		for (size_t i = 0; i < insns.size(); i++)
		{
			EmitInsn(insns[i]);
		}
		// Fall-through past the last instruction: the interpreter reports the
		// frame as broken (pc >= code_length) exactly as it would have.
		const int code_length = insns.empty() ? 0 : insns.back().next;
		out += BcLabel(code_length) + ":\n";
		out += "  store i32 " + Int(code_length) + ", i32* %exit_pc, align 4\n";
		const std::string end_sp = LoadSp();
		out += "  store i32 " + end_sp + ", i32* %exit_op, align 4\n";
		out += "  ret i32 0\n";
		out += "}\n";
		return out;
	}

private:
	std::string out;
	int max_local;
	int max_stack;
	int temp_id;
	int block_id;
	int cast_id;

	static std::string Int(long v)
	{
		char buf[32];
		snprintf(buf, sizeof(buf), "%ld", v);
		return buf;
	}

	std::string Temp()
	{
		char buf[32];
		snprintf(buf, sizeof(buf), "%%t%d", ++temp_id);
		return buf;
	}

	// The float/double literals pushed by fconst_/dconst_ appear only as the
	// small integers 0..2.  LLVM writes floating point constants as the 64-bit
	// double bit pattern and converts to the declared type, so a float literal
	// uses the same text.
	static std::string Float(int v)
	{
		static const char *const kBits[3] = {
			"0x0000000000000000", "0x3FF0000000000000", "0x4000000000000000"
		};
		return kBits[v < 0 ? 0 : (v > 2 ? 2 : v)];
	}

	static std::string Double(int v)
	{
		static const char *const kBits[2] = {
			"0x0000000000000000", "0x3FF0000000000000"
		};
		return kBits[v == 0 ? 0 : 1];
	}

	std::string Block(const std::string &base)
	{
		char buf[64];
		snprintf(buf, sizeof(buf), "%s%d", base.c_str(), ++block_id);
		return buf;
	}

	std::string BcLabel(int pc)
	{
		return "bc" + Int(pc);
	}

	// Address of local slot `index` as i64*.
	std::string LocalSlot(int index)
	{
		const std::string p = Temp();
		out += "  " + p + " = getelementptr i64, i64* %locals8, i32 " +
			Int(index) + "\n";
		return p;
	}

	// Address of operand slot `index` (an i32 SSA value) as i64*.
	std::string OpSlot(const std::string &index)
	{
		const std::string p = Temp();
		out += "  " + p + " = getelementptr i64, i64* %ops8, i32 " + index + "\n";
		return p;
	}

	std::string I32Ptr(const std::string &i64ptr)
	{
		char name[32];
		snprintf(name, sizeof(name), "%%c%d", ++cast_id);
		std::string q = name;
		out += "  " + q + " = bitcast i64* " + i64ptr + " to i32*\n";
		return q;
	}

	std::string LoadSp()
	{
		const std::string t = Temp();
		out += "  " + t + " = load i32, i32* %sp, align 4\n";
		return t;
	}

	void StoreSp(const std::string &value)
	{
		out += "  store i32 " + value + ", i32* %sp, align 4\n";
	}

	std::string PopI32()
	{
		const std::string t = LoadSp();
		const std::string d = Temp();
		out += "  " + d + " = sub i32 " + t + ", 1\n";
		StoreSp(d);
		const std::string p = OpSlot(d);
		const std::string q = I32Ptr(p);
		const std::string v = Temp();
		out += "  " + v + " = load i32, i32* " + q + ", align 4\n";
		return v;
	}

	std::string PopI64()
	{
		const std::string t = LoadSp();
		const std::string d = Temp();
		out += "  " + d + " = sub i32 " + t + ", 1\n";
		StoreSp(d);
		const std::string p = OpSlot(d);
		const std::string v = Temp();
		out += "  " + v + " = load i64, i64* " + p + ", align 8\n";
		return v;
	}

	void PushI32(const std::string &value)
	{
		const std::string t = LoadSp();
		const std::string p = OpSlot(t);
		const std::string q = I32Ptr(p);
		out += "  store i32 " + value + ", i32* " + q + ", align 4\n";
		const std::string n = Temp();
		out += "  " + n + " = add i32 " + t + ", 1\n";
		StoreSp(n);
	}

	void PushI64(const std::string &value)
	{
		const std::string t = LoadSp();
		const std::string p = OpSlot(t);
		out += "  store i64 " + value + ", i64* " + p + ", align 8\n";
		const std::string n = Temp();
		out += "  " + n + " = add i32 " + t + ", 1\n";
		StoreSp(n);
	}

	void AdjustSp(int delta)
	{
		const std::string t = LoadSp();
		const std::string n = Temp();
		out += "  " + n + " = add i32 " + t + ", " + Int(delta) + "\n";
		StoreSp(n);
	}

	// Long and double values occupy two operand slots, low 32 bits in the
	// lower slot, matching OperStack::push(LONG64) and StackFrame::popLong.
	std::string PopLong()
	{
		const std::string hi = PopI32();
		const std::string lo = PopI32();
		const std::string lo64 = Temp();
		out += "  " + lo64 + " = zext i32 " + lo + " to i64\n";
		const std::string hi64 = Temp();
		out += "  " + hi64 + " = zext i32 " + hi + " to i64\n";
		const std::string sh = Temp();
		out += "  " + sh + " = shl i64 " + hi64 + ", 32\n";
		const std::string v = Temp();
		out += "  " + v + " = or i64 " + lo64 + ", " + sh + "\n";
		return v;
	}

	void PushLong(const std::string &v)
	{
		const std::string lo = Temp();
		out += "  " + lo + " = trunc i64 " + v + " to i32\n";
		const std::string sh = Temp();
		out += "  " + sh + " = lshr i64 " + v + ", 32\n";
		const std::string hi = Temp();
		out += "  " + hi + " = trunc i64 " + sh + " to i32\n";
		PushI32(lo);
		PushI32(hi);
	}

	std::string PopDouble()
	{
		const std::string v = PopLong();
		const std::string d = Temp();
		out += "  " + d + " = bitcast i64 " + v + " to double\n";
		return d;
	}

	void PushDouble(const std::string &d)
	{
		const std::string v = Temp();
		out += "  " + v + " = bitcast double " + d + " to i64\n";
		PushLong(v);
	}

	std::string PopFloat()
	{
		const std::string v = PopI32();
		const std::string f = Temp();
		out += "  " + f + " = bitcast i32 " + v + " to float\n";
		return f;
	}

	void PushFloat(const std::string &f)
	{
		const std::string v = Temp();
		out += "  " + v + " = bitcast float " + f + " to i32\n";
		PushI32(v);
	}

	std::string LoadLocalHalf(int index)
	{
		const std::string q = I32Ptr(LocalSlot(index));
		const std::string v = Temp();
		out += "  " + v + " = load i32, i32* " + q + ", align 4\n";
		return v;
	}

	void StoreLocalHalf(int index, const std::string &v)
	{
		const std::string q = I32Ptr(LocalSlot(index));
		out += "  store i32 " + v + ", i32* " + q + ", align 4\n";
	}

	void EmitI64Binop(const char *mnemonic)
	{
		const std::string b = PopLong();
		const std::string a = PopLong();
		const std::string r = Temp();
		out += "  " + r + " = " + mnemonic + " i64 " + a + ", " + b + "\n";
		PushLong(r);
	}

	void EmitI64Shift(const char *mnemonic)
	{
		const std::string amt_raw = PopI32();
		const std::string a = PopLong();
		const std::string amt = Temp();
		out += "  " + amt + " = and i32 " + amt_raw + ", 63\n";
		const std::string amt64 = Temp();
		out += "  " + amt64 + " = zext i32 " + amt + " to i64\n";
		const std::string r = Temp();
		out += "  " + r + " = " + mnemonic + " i64 " + a + ", " + amt64 + "\n";
		PushLong(r);
	}

	void EmitI64Compare()
	{
		const std::string b = PopLong();
		const std::string a = PopLong();
		const std::string gt = Temp();
		out += "  " + gt + " = icmp sgt i64 " + a + ", " + b + "\n";
		const std::string lt = Temp();
		out += "  " + lt + " = icmp slt i64 " + a + ", " + b + "\n";
		const std::string pos = Temp();
		out += "  " + pos + " = select i1 " + gt + ", i32 1, i32 0\n";
		const std::string neg = Temp();
		out += "  " + neg + " = select i1 " + lt + ", i32 -1, i32 0\n";
		const std::string r = Temp();
		out += "  " + r + " = add i32 " + pos + ", " + neg + "\n";
		PushI32(r);
	}

	// fcmpl/fcmpg pick opposite results for NaN, so `nan` is -1 or 1.
	void EmitFloatCompare(const char *type, int nan)
	{
		const std::string b = PopI32();
		const std::string a = PopI32();
		const std::string bf = Temp();
		out += "  " + bf + " = bitcast i32 " + b + " to " + type + "\n";
		const std::string af = Temp();
		out += "  " + af + " = bitcast i32 " + a + " to " + type + "\n";
		const std::string gt = Temp();
		out += "  " + gt + " = fcmp ogt " + type + " " + af + ", " + bf + "\n";
		const std::string lt = Temp();
		out += "  " + lt + " = fcmp olt " + type + " " + af + ", " + bf + "\n";
		const std::string eq = Temp();
		out += "  " + eq + " = fcmp oeq " + type + " " + af + ", " + bf + "\n";
		const std::string less = Temp();
		out += "  " + less + " = select i1 " + lt + ", i32 -1, i32 " + Int(nan) + "\n";
		const std::string same = Temp();
		out += "  " + same + " = select i1 " + eq + ", i32 0, i32 " + less + "\n";
		const std::string r = Temp();
		out += "  " + r + " = select i1 " + gt + ", i32 1, i32 " + same + "\n";
		PushI32(r);
	}

	void EmitDoubleCompare(int nan)
	{
		const std::string b = PopDouble();
		const std::string a = PopDouble();
		const std::string gt = Temp();
		out += "  " + gt + " = fcmp ogt double " + a + ", " + b + "\n";
		const std::string lt = Temp();
		out += "  " + lt + " = fcmp olt double " + a + ", " + b + "\n";
		const std::string eq = Temp();
		out += "  " + eq + " = fcmp oeq double " + a + ", " + b + "\n";
		const std::string neg = Temp();
		out += "  " + neg + " = select i1 " + lt + ", i32 -1, i32 " + Int(nan) + "\n";
		const std::string mid = Temp();
		out += "  " + mid + " = select i1 " + eq + ", i32 0, i32 " + neg + "\n";
		const std::string r = Temp();
		out += "  " + r + " = select i1 " + gt + ", i32 1, i32 " + mid + "\n";
		PushI32(r);
	}

	void CopySlots(int src_base_delta, int count)
	{
		// Copies `count` slots starting at sp+src_base_delta to sp.
		const std::string t = LoadSp();
		for (int i = 0; i < count; i++)
		{
			const std::string src = Temp();
			out += "  " + src + " = add i32 " + t + ", " +
				Int(src_base_delta + i) + "\n";
			const std::string sp_ptr = OpSlot(src);
			const std::string v = Temp();
			out += "  " + v + " = load i64, i64* " + sp_ptr + ", align 8\n";
			const std::string dst = Temp();
			out += "  " + dst + " = add i32 " + t + ", " + Int(i) + "\n";
			const std::string dp = OpSlot(dst);
			out += "  store i64 " + v + ", i64* " + dp + ", align 8\n";
		}
		AdjustSp(count);
	}

	void EmitExit(int pc, int status)
	{
		out += "  store i32 " + Int(pc) + ", i32* %exit_pc, align 4\n";
		const std::string sp = LoadSp();
		out += "  store i32 " + sp + ", i32* %exit_op, align 4\n";
		out += "  ret i32 " + Int(status) + "\n";
	}

	// Emits a poll block for a back edge into `target` and returns its label.
	std::string EmitPoll(int pc, int target)
	{
		const std::string poll_label = Block("poll");
		const std::string event_label = Block("event");
		out += "br label %" + poll_label + "\n";
		out += poll_label + ":\n";
		const std::string sp = LoadSp();
		const std::string ev = Temp();
		out += "  " + ev + " = call i32 %poll(i8* %frame, i32* %exit_pc, "
			"i32* %exit_op, i32 " + Int(target) + ", i32 " + sp + ")\n";
		const std::string cont = Temp();
		out += "  " + cont + " = icmp eq i32 " + ev + ", " + Int(STATUS_NOOP) + "\n";
		out += "  br i1 " + cont + ", label %" + BcLabel(target) + ", label %" +
			event_label + "\n";
		out += event_label + ":\n";
		out += "  ret i32 " + ev + "\n";
		return poll_label;
	}

	void EmitInsn(const Decoded &d)
	{
		out += "bc" + Int(d.pc) + ":\n";
		switch (d.op)
		{
		case nop:
			break;
		case aconst_null:
			PushI64("0");
			break;
		case iconst_m1: case iconst_0: case iconst_1: case iconst_2:
		case iconst_3: case iconst_4: case iconst_5:
			PushI32(Int(d.op - iconst_0));
			break;
		case lconst_0: case lconst_1:
			PushLong(Int(d.op - lconst_0));
			break;
		case fconst_0: case fconst_1: case fconst_2:
			PushFloat(Float(d.op - fconst_0));
			break;
		case dconst_0: case dconst_1:
			PushDouble(Double(d.op - dconst_0));
			break;
		case bipush:
		case sipush:
			PushI32(Int(d.a));
			break;

		case iload: case iload_0: case iload_1: case iload_2: case iload_3:
		case fload: case fload_0: case fload_1: case fload_2: case fload_3:
		{
			const std::string p = LocalSlot(d.a);
			const std::string q = I32Ptr(p);
			const std::string v = Temp();
			out += "  " + v + " = load i32, i32* " + q + ", align 4\n";
			PushI32(v);
			break;
		}
		case lload: case lload_0: case lload_1: case lload_2: case lload_3:
		case dload: case dload_0: case dload_1: case dload_2: case dload_3:
		{
			// A wide local occupies two slots, low half first.
			const std::string lo = LoadLocalHalf(d.a);
			const std::string hi = LoadLocalHalf(d.a + 1);
			PushI32(lo);
			PushI32(hi);
			break;
		}
		case aload: case aload_0: case aload_1: case aload_2: case aload_3:
		{
			const std::string p = LocalSlot(d.a);
			const std::string v = Temp();
			out += "  " + v + " = load i64, i64* " + p + ", align 8\n";
			PushI64(v);
			break;
		}
		case istore: case istore_0: case istore_1: case istore_2: case istore_3:
		case fstore: case fstore_0: case fstore_1: case fstore_2: case fstore_3:
		{
			const std::string v = PopI32();
			const std::string p = LocalSlot(d.a);
			const std::string q = I32Ptr(p);
			out += "  store i32 " + v + ", i32* " + q + ", align 4\n";
			break;
		}
		case lstore: case lstore_0: case lstore_1: case lstore_2: case lstore_3:
		case dstore: case dstore_0: case dstore_1: case dstore_2: case dstore_3:
		{
			const std::string hi = PopI32();
			const std::string lo = PopI32();
			StoreLocalHalf(d.a, lo);
			StoreLocalHalf(d.a + 1, hi);
			break;
		}
		case astore: case astore_0: case astore_1: case astore_2: case astore_3:
		{
			const std::string v = PopI64();
			const std::string p = LocalSlot(d.a);
			out += "  store i64 " + v + ", i64* " + p + ", align 8\n";
			break;
		}
		case iinc:
		{
			const std::string p = LocalSlot(d.a);
			const std::string q = I32Ptr(p);
			const std::string v = Temp();
			out += "  " + v + " = load i32, i32* " + q + ", align 4\n";
			const std::string n = Temp();
			out += "  " + n + " = add i32 " + v + ", " + Int(d.b) + "\n";
			out += "  store i32 " + n + ", i32* " + q + ", align 4\n";
			break;
		}

		case _pop:
			AdjustSp(-1);
			break;
		case _pop2:
			AdjustSp(-2);
			break;
		case dup:
			CopySlots(-1, 1);
			break;
		case dup2:
			CopySlots(-2, 2);
			break;

		case iadd: case isub: case imul: case iand: case ior: case ixor:
		{
			const std::string b = PopI32();
			const std::string a = PopI32();
			const char *mnemonic = "add";
			switch (d.op)
			{
			case iadd: mnemonic = "add"; break;
			case isub: mnemonic = "sub"; break;
			case imul: mnemonic = "mul"; break;
			case iand: mnemonic = "and"; break;
			case ior: mnemonic = "or"; break;
			default: mnemonic = "xor"; break;
			}
			const std::string r = Temp();
			out += "  " + r + " = " + mnemonic + " i32 " + a + ", " + b + "\n";
			PushI32(r);
			break;
		}
		case ishl: case ishr: case iushr:
		{
			const std::string amt_raw = PopI32();
			const std::string a = PopI32();
			const std::string amt = Temp();
			out += "  " + amt + " = and i32 " + amt_raw + ", 31\n";
			const char *mnemonic = d.op == ishl ? "shl"
				: (d.op == ishr ? "ashr" : "lshr");
			const std::string r = Temp();
			out += "  " + r + " = " + mnemonic + " i32 " + a + ", " + amt + "\n";
			PushI32(r);
			break;
		}
		case ineg:
		{
			const std::string a = PopI32();
			const std::string r = Temp();
			out += "  " + r + " = sub i32 0, " + a + "\n";
			PushI32(r);
			break;
		}
		case i2b:
		{
			const std::string a = PopI32();
			const std::string t = Temp();
			out += "  " + t + " = trunc i32 " + a + " to i8\n";
			const std::string r = Temp();
			out += "  " + r + " = sext i8 " + t + " to i32\n";
			PushI32(r);
			break;
		}
		case i2c:
		{
			const std::string a = PopI32();
			const std::string t = Temp();
			out += "  " + t + " = trunc i32 " + a + " to i16\n";
			const std::string r = Temp();
			out += "  " + r + " = zext i16 " + t + " to i32\n";
			PushI32(r);
			break;
		}
		case i2s:
		{
			const std::string a = PopI32();
			const std::string t = Temp();
			out += "  " + t + " = trunc i32 " + a + " to i16\n";
			const std::string r = Temp();
			out += "  " + r + " = sext i16 " + t + " to i32\n";
			PushI32(r);
			break;
		}

		case ladd: case lsub: case lmul: case land: case lor: case lxor:
		{
			const char *mnemonic = "add";
			switch (d.op)
			{
			case ladd: mnemonic = "add"; break;
			case lsub: mnemonic = "sub"; break;
			case lmul: mnemonic = "mul"; break;
			case land: mnemonic = "and"; break;
			case lor: mnemonic = "or"; break;
			default: mnemonic = "xor"; break;
			}
			EmitI64Binop(mnemonic);
			break;
		}
		case lshl: case lshr: case lushr:
		{
			const char *mnemonic = d.op == lshl ? "shl"
				: (d.op == lshr ? "ashr" : "lshr");
			EmitI64Shift(mnemonic);
			break;
		}
		case lneg:
		{
			const std::string a = PopLong();
			const std::string r = Temp();
			out += "  " + r + " = sub i64 0, " + a + "\n";
			PushLong(r);
			break;
		}
		case fadd: case fsub: case fmul: case fdiv:
		{
			const std::string b = PopFloat();
			const std::string a = PopFloat();
			const char *mnemonic = "fadd";
			switch (d.op)
			{
			case fadd: mnemonic = "fadd"; break;
			case fsub: mnemonic = "fsub"; break;
			case fmul: mnemonic = "fmul"; break;
			default: mnemonic = "fdiv"; break;
			}
			const std::string r = Temp();
			out += "  " + r + " = " + mnemonic + " float " + a + ", " + b + "\n";
			PushFloat(r);
			break;
		}
		case fneg:
		{
			const std::string a = PopFloat();
			const std::string r = Temp();
			out += "  " + r + " = fneg float " + a + "\n";
			PushFloat(r);
			break;
		}
		case dadd: case dsub: case dmul: case ddiv:
		{
			const std::string b = PopDouble();
			const std::string a = PopDouble();
			const char *mnemonic = "fadd";
			switch (d.op)
			{
			case dadd: mnemonic = "fadd"; break;
			case dsub: mnemonic = "fsub"; break;
			case dmul: mnemonic = "fmul"; break;
			default: mnemonic = "fdiv"; break;
			}
			const std::string r = Temp();
			out += "  " + r + " = " + mnemonic + " double " + a + ", " + b + "\n";
			PushDouble(r);
			break;
		}
		case dneg:
		{
			const std::string a = PopDouble();
			const std::string r = Temp();
			out += "  " + r + " = fneg double " + a + "\n";
			PushDouble(r);
			break;
		}

		case lcmp:
			EmitI64Compare();
			break;
		case fcmpl:
			EmitFloatCompare("float", -1);
			break;
		case fcmpg:
			EmitFloatCompare("float", 1);
			break;
		case dcmpl:
			EmitDoubleCompare(-1);
			break;
		case dcmpg:
			EmitDoubleCompare(1);
			break;

		case i2l:
		{
			const std::string a = PopI32();
			const std::string r = Temp();
			out += "  " + r + " = sext i32 " + a + " to i64\n";
			PushLong(r);
			break;
		}
		case i2f:
		{
			const std::string a = PopI32();
			const std::string r = Temp();
			out += "  " + r + " = sitofp i32 " + a + " to float\n";
			PushFloat(r);
			break;
		}
		case i2d:
		{
			const std::string a = PopI32();
			const std::string r = Temp();
			out += "  " + r + " = sitofp i32 " + a + " to double\n";
			PushDouble(r);
			break;
		}
		case l2i:
		{
			const std::string a = PopLong();
			const std::string r = Temp();
			out += "  " + r + " = trunc i64 " + a + " to i32\n";
			PushI32(r);
			break;
		}
		case l2f:
		{
			const std::string a = PopLong();
			const std::string r = Temp();
			out += "  " + r + " = sitofp i64 " + a + " to float\n";
			PushFloat(r);
			break;
		}
		case l2d:
		{
			const std::string a = PopLong();
			const std::string r = Temp();
			out += "  " + r + " = sitofp i64 " + a + " to double\n";
			PushDouble(r);
			break;
		}
		case f2d:
		{
			const std::string a = PopFloat();
			const std::string r = Temp();
			out += "  " + r + " = fpext float " + a + " to double\n";
			PushDouble(r);
			break;
		}
		case d2f:
		{
			const std::string a = PopDouble();
			const std::string r = Temp();
			out += "  " + r + " = fptrunc double " + a + " to float\n";
			PushFloat(r);
			break;
		}

		case ifeq: case ifne: case iflt: case ifge: case ifgt: case ifle:
		{
			const std::string a = PopI32();
			const char *cmp = "eq";
			switch (d.op)
			{
			case ifeq: cmp = "eq"; break;
			case ifne: cmp = "ne"; break;
			case iflt: cmp = "slt"; break;
			case ifge: cmp = "sge"; break;
			case ifgt: cmp = "sgt"; break;
			default: cmp = "sle"; break;
			}
			const std::string r = Temp();
			out += "  " + r + " = icmp " + cmp + " i32 " + a + ", 0\n";
			EmitCondBranch(d, r);
			return;
		}
		case if_icmpeq: case if_icmpne: case if_icmplt:
		case if_icmpge: case if_icmpgt: case if_icmple:
		{
			const std::string b = PopI32();
			const std::string a = PopI32();
			const char *cmp = "eq";
			switch (d.op)
			{
			case if_icmpeq: cmp = "eq"; break;
			case if_icmpne: cmp = "ne"; break;
			case if_icmplt: cmp = "slt"; break;
			case if_icmpge: cmp = "sge"; break;
			case if_icmpgt: cmp = "sgt"; break;
			default: cmp = "sle"; break;
			}
			const std::string r = Temp();
			out += "  " + r + " = icmp " + cmp + " i32 " + a + ", " + b + "\n";
			EmitCondBranch(d, r);
			return;
		}
		case if_acmpeq: case if_acmpne:
		{
			const std::string b = PopI64();
			const std::string a = PopI64();
			const char *cmp = d.op == if_acmpeq ? "eq" : "ne";
			const std::string r = Temp();
			out += "  " + r + " = icmp " + cmp + " i64 " + a + ", " + b + "\n";
			EmitCondBranch(d, r);
			return;
		}
		case ifnull: case ifnonnull:
		{
			const std::string a = PopI64();
			const char *cmp = d.op == ifnull ? "eq" : "ne";
			const std::string r = Temp();
			out += "  " + r + " = icmp " + cmp + " i64 " + a + ", 0\n";
			EmitCondBranch(d, r);
			return;
		}
		case _goto:
			if (d.target <= d.pc)
			{
				EmitPoll(d.pc, d.target);
			}
			else
			{
				out += "br label %" + BcLabel(d.target) + "\n";
			}
			return;

		case tableswitch:
		case lookupswitch:
			EmitSwitch(d);
			return;

		case getfield:
			EmitGetField(d);
			return;

		case invokespecial: case invokestatic: case invokevirtual:
		case invokeinterface:
		case invokedynamic:
		case putfield: case getstatic: case putstatic:
		case ldc: case ldc_w: case ldc2_w:
		case checkcast: case instanceof:
		case arraylength:
		case iaload: case laload: case faload: case daload:
		case aaload: case baload: case caload: case saload:
		case iastore: case lastore: case fastore: case dastore:
		case aastore: case bastore: case castore: case sastore:
		case _new: case newarray: case anewarray: case multianewarray:
			EmitStep(d);
			return;

		case dup_x1: case dup_x2: case dup2_x1: case dup2_x2: case _swap:
			// These depend on the category of the slots they move, which the
			// verifier tracks but a flat slot stack does not; the interpreter
			// already reorders the slots exactly.
		case idiv: case irem: case ldiv: case lrem:
			// Divide-by-zero and MIN/-1 are exceptions or wrap-around cases.
		case f2i: case f2l: case d2i: case d2l:
			// Java saturates and maps NaN to zero; the LLVM casts are poison
			// outside the representable range.
		case frem: case drem:
			// frem/drem lower to the libm calls fmodf/fmod, which are not
			// resolvable from the JIT; the interpreter computes them in-process.
			EmitStep(d);
			return;

		case monitorenter: case monitorexit:
			EmitMonitor(d);
			return;

		case athrow:
			// The interpreter's throw handler runs the exception tables (and
			// raises NullPointerException for a null reference); the body
			// deopts to the handler pc or unwinds.  Delegating keeps the
			// semantics for plain throws and for the implicit handler javac
			// wraps around a synchronized block (monitorexit + athrow).
			EmitStep(d);
			return;

		case ireturn:
		case freturn:
		case areturn:
			EmitExit(d.pc, STATUS_RETURNED);
			return;

		case lreturn:
		case dreturn:
			EmitExit(d.pc, STATUS_RETURNED_WIDE);
			return;

		case _return:
			EmitExit(d.pc, STATUS_RETURNED_VOID);
			return;

		default:
			// Unreachable: Decode rejects everything else.
			out += "br label %deopt\n";
			return;
		}
		out += "br label %" + BcLabel(d.next) + "\n";
	}

	void EmitStep(const Decoded &d)
	{
		// Instructions whose meaning depends on runtime resolution, class
		// initialisation, GC barriers or exception dispatch (invokes, field and
		// constant access, casts, arraylength) are not translated: the
		// interpreter runs exactly this one instruction.  It publishes the
		// frame state, catches in-frame (pc moves to the handler), unwinds
		// (EN_EXCEPTION) or, for a call, pushes the callee frame (EN_KEEP).
		// The body resumes at the next bytecode only when the pc really
		// advanced there; everything else hands the frame back to the
		// interpreter.
		const std::string sp = LoadSp();
		const std::string ev = Temp();
		out += "  " + ev + " = call i32 %step(i8* %frame, i32 " + Int(d.pc) +
			", i32 " + sp + ", i32* %exit_pc, i32* %exit_op)\n";
		EmitHelperTail(d, ev);
	}

	void EmitGetField(const Decoded &d)
	{
		// Instance field read: the helper resolves the constant, pops the
		// receiver, reads the slot and pushes the value.  It still runs the
		// per-instruction prologue, so safepoints and pending coroutine
		// events keep their usual latency.  Any failure (null receiver,
		// resolution error) routes through the interpreter's exception
		// tables inside the helper, so the compiled body only has to
		// continue when the pc really advanced to d.next.
		const std::string sp = LoadSp();
		const std::string ev = Temp();
		out += "  " + ev + " = call i32 %field_read(i8* %frame, i32 " +
			Int(d.pc) + ", i32 " + Int(d.next) + ", i32 " + Int(d.a) +
			", i32 " + sp + ", i32* %exit_pc, i32* %exit_op)\n";
		EmitHelperTail(d, ev);
	}

	void EmitSwitch(const Decoded &d)
	{
		// Native lowering: one LLVM switch on the popped key.  Forward targets
		// branch straight to the bytecode block; a target at or before this pc
		// is a loop back edge and goes through a poll stub so safepoints and
		// coroutine yields keep firing exactly as they do for compiled loops.
		const std::string key = PopI32();
		std::vector<std::pair<int, std::string> > stubs;
		const std::string default_label =
			SwitchTargetLabel(d.default_target, d.pc, stubs);
		out += "  switch i32 " + key + ", label %" + default_label + " [";
		for (size_t i = 0; i < d.cases.size(); i++)
		{
			out += " i32 " + Int(d.cases[i].first) + ", label %" +
				SwitchTargetLabel(d.cases[i].second, d.pc, stubs);
		}
		out += " ]\n";
		// The switch never falls through, so the poll stubs can be emitted
		// right here; each ends in a branch or a ret.
		for (size_t i = 0; i < stubs.size(); i++)
		{
			out += stubs[i].second + ":\n";
			const std::string sp = LoadSp();
			const std::string ev = Temp();
			out += "  " + ev + " = call i32 %poll(i8* %frame, i32* %exit_pc, "
				"i32* %exit_op, i32 " + Int(stubs[i].first) + ", i32 " + sp + ")\n";
			const std::string cont = Temp();
			out += "  " + cont + " = icmp eq i32 " + ev + ", " +
				Int(STATUS_NOOP) + "\n";
			const std::string event_label = Block("sw_event");
			out += "  br i1 " + cont + ", label %" + BcLabel(stubs[i].first) +
				", label %" + event_label + "\n";
			out += event_label + ":\n";
			out += "  ret i32 " + ev + "\n";
		}
	}

	// Label a switch target branches to, recording a poll stub for back edges.
	std::string SwitchTargetLabel(int target, int pc,
	                              std::vector<std::pair<int, std::string> > &stubs)
	{
		if (target > pc)
		{
			return BcLabel(target);
		}
		for (size_t i = 0; i < stubs.size(); i++)
		{
			if (stubs[i].first == target)
			{
				return stubs[i].second;
			}
		}
		const std::string label = Block("sw_poll");
		stubs.push_back(std::make_pair(target, label));
		return label;
	}

	void EmitMonitor(const Decoded &d)
	{		// monitorenter/monitorexit run through a small C++ helper that owns the
		// operand slot bookkeeping and the scheduler monitor calls, so a
		// synchronized block inside a compiled method no longer round-trips
		// through the interpreter.  A contended enter parks the coroutine and
		// re-enters the body at this pc; a null receiver raises the same
		// exception the interpreter would.
		const std::string sp = LoadSp();
		const std::string ev = Temp();
		out += "  " + ev + " = call i32 %monitor(i8* %frame, i32 " + Int(d.pc) +
			", i32 " + sp + ", i32 " + Int(d.op) +
			", i32* %exit_pc, i32* %exit_op)\n";
		EmitHelperTail(d, ev);
	}

	// Shared exit logic for the interpreter-delegated and monitor helpers.
	void EmitHelperTail(const Decoded &d, const std::string &ev)
	{
		const std::string done = Temp();
		out += "  " + done + " = icmp eq i32 " + ev + ", " + Int(STATUS_NOOP) + "\n";
		const std::string finished = Block("stepped");
		const std::string event = Block("step_event");
		out += "  br i1 " + done + ", label %" + finished + ", label %" + event + "\n";
		out += event + ":\n";
		const std::string is_exc = Temp();
		out += "  " + is_exc + " = icmp eq i32 " + ev + ", " + Int(STATUS_EXCEPTION) + "\n";
		const std::string unwind = Block("unwind");
		const std::string propagate = Block("propagate");
		out += "  br i1 " + is_exc + ", label %" + unwind + ", label %" + propagate + "\n";
		out += unwind + ":\n";
		out += "  ret i32 " + Int(STATUS_UNWIND) + "\n";
		out += propagate + ":\n";
		out += "  ret i32 " + ev + "\n";
		out += finished + ":\n";
		const std::string pc_out = Temp();
		out += "  " + pc_out + " = load i32, i32* %exit_pc, align 4\n";
		const std::string at_next = Temp();
		out += "  " + at_next + " = icmp eq i32 " + pc_out + ", " + Int(d.next) + "\n";
		const std::string resume = Block("resume");
		const std::string leave = Block("leave");
		out += "  br i1 " + at_next + ", label %" + resume + ", label %" + leave + "\n";
		out += leave + ":\n";
		out += "  ret i32 " + Int(STATUS_DEOPT) + "\n";
		out += resume + ":\n";
		const std::string depth = Temp();
		out += "  " + depth + " = load i32, i32* %exit_op, align 4\n";
		out += "  store i32 " + depth + ", i32* %sp, align 4\n";
		out += "  br label %" + BcLabel(d.next) + "\n";
	}

	void EmitCondBranch(const Decoded &d, const std::string &cond)
	{
		if (d.target <= d.pc)
		{
			const std::string poll_label = Block("poll");
			out += "  br i1 " + cond + ", label %" + poll_label + ", label %" +
				BcLabel(d.next) + "\n";
			out += poll_label + ":\n";
			const std::string sp = LoadSp();
			const std::string ev = Temp();
			out += "  " + ev + " = call i32 %poll(i8* %frame, i32* %exit_pc, "
				"i32* %exit_op, i32 " + Int(d.target) + ", i32 " + sp + ")\n";
			const std::string cont = Temp();
			out += "  " + cont + " = icmp eq i32 " + ev + ", " +
				Int(STATUS_NOOP) + "\n";
			const std::string event_label = Block("event");
			out += "  br i1 " + cont + ", label %" + BcLabel(d.target) +
				", label %" + event_label + "\n";
			out += event_label + ":\n";
			out += "  ret i32 " + ev + "\n";
			return;
		}
		out += "  br i1 " + cond + ", label %" + BcLabel(d.target) +
			", label %" + BcLabel(d.next) + "\n";
	}
};

std::string MethodName(lpMethod method)
{
	if (!method)
	{
		return std::string("?");
	}
	std::string name = (method->clazz && method->clazz->thisClass &&
	                    method->clazz->thisClass->GetName())
		? method->clazz->thisClass->GetName() : "?";
	if (method->methodName && method->methodName->GetName())
	{
		name += ".";
		name += method->methodName->GetName();
	}
	if (method->methodDesc && method->methodDesc->GetName())
	{
		name += method->methodDesc->GetName();
	}
	return name;
}

// Builds the IR for one method. Returns false when the method is outside the
// supported subset; `why` carries the reason for the verbose log.
bool BuildIr(lpMethod method, const std::string &fn, std::string &ir,
             std::string &why)
{
	lpCodeAttribute code = method->code_attr;
	static const int max_code = ReadMaxCode();
	if (code->code_length == 0 || code->code_length > max_code)
	{
		why = "code length";
		return false;
	}
	std::vector<Decoded> insns;
	if (!Decode(code->codes, static_cast<int>(code->code_length), insns, why))
	{
		return false;
	}
	IrBuilder builder(code->max_local, code->max_stack);
	ir = builder.Build(insns, fn);
	return true;
}

bool CompileAndPublish(lpMethod method, Program *program, std::string &why,
                       unsigned int hits)
{
	static std::atomic<int> next_id(0);
	char fn[64];
	snprintf(fn, sizeof(fn), "darks_jit_body_%d", next_id.fetch_add(1));

	const bool prof = ProfEnabled();
	const std::chrono::steady_clock::time_point started =
		std::chrono::steady_clock::now();
	long long ns_build = 0;
	long long ns_parse = 0;
	long long ns_opt = 0;
	long long ns_code = 0;
	const int code_len = (method && method->code_attr)
		? static_cast<int>(method->code_attr->code_length) : 0;
	struct ProfLine
	{
		bool on;
		bool ok;
		lpMethod method;
		int code_len;
		long long build, parse, opt, code;
		unsigned int hits;
		const std::chrono::steady_clock::time_point &start;
		~ProfLine()
		{
			if (!on)
			{
				return;
			}
			long long total = std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now() - start).count();
			fprintf(stderr, "[llvmjit-prof] %lld %lld %lld %lld %lld %d %d %u %s\n",
				total, build, parse, opt, code, code_len, ok ? 1 : 0, hits,
				MethodName(method).c_str());
		}
	} prof_line = { prof, false, method, code_len, 0, 0, 0, 0, hits, started };

	std::string ir;
	if (!BuildIr(method, fn, ir, why))
	{
		return false;
	}
	ns_build = NsSince(started);
	prof_line.build = ns_build;

	// Codegen through the one shared LLJIT is serialised.  A cold start
	// compiles many methods from several carrier threads at once, and
	// concurrent codegen corrupted the shared target/assembler state
	// (SIGILL/SIGSEGV inside libLLVM).  Each method is compiled once, and the
	// background worker is the single owner in the default path, so the lock
	// stays off the mutator's path.
	static std::mutex compile_mutex;
	std::lock_guard<std::mutex> compile_lock(compile_mutex);

	std::string error;
	llvm::orc::LLJIT *jit = GetJit(error);
	if (!jit)
	{
		why = error;
		return false;
	}

	std::unique_ptr<llvm::LLVMContext> context(new llvm::LLVMContext());
	llvm::SMDiagnostic diag;
	std::unique_ptr<llvm::Module> module = llvm::parseAssembly(
		llvm::MemoryBufferRef(llvm::StringRef(ir), fn), diag, *context);
	if (!module)
	{
		std::string text;
		llvm::raw_string_ostream stream(text);
		diag.print("darks-jit", stream);
		why = stream.str();
		return false;
	}
	module->setTargetTriple(jit->getTargetTriple().str());
	module->setDataLayout(jit->getDataLayout());

	std::string verifier_error;
	llvm::raw_string_ostream verifier_stream(verifier_error);
	if (llvm::verifyModule(*module, &verifier_stream))
	{
		why = "verifier: " + verifier_error;
		return false;
	}
	ns_parse = NsSince(started) - ns_build;
	prof_line.parse = ns_parse;

	llvm::LoopAnalysisManager loop_am;
	llvm::FunctionAnalysisManager function_am;
	llvm::CGSCCAnalysisManager cgscc_am;
	llvm::ModuleAnalysisManager module_am;
	llvm::PassBuilder pass_builder;
	pass_builder.registerModuleAnalyses(module_am);
	pass_builder.registerCGSCCAnalyses(cgscc_am);
	pass_builder.registerFunctionAnalyses(function_am);
	pass_builder.registerLoopAnalyses(loop_am);
	pass_builder.crossRegisterProxies(loop_am, function_am, cgscc_am, module_am);
	llvm::ModulePassManager pipeline =
		pass_builder.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O2);
	pipeline.run(*module, module_am);
	ns_opt = NsSince(started) - ns_build - ns_parse;
	prof_line.opt = ns_opt;

	llvm::orc::ThreadSafeModule tsm(std::move(module), std::move(context));
	if (llvm::Error err = jit->addIRModule(std::move(tsm)))
	{
		why = llvm::toString(std::move(err));
		return false;
	}

	auto symbol = jit->lookup(fn);
	if (!symbol)
	{
		why = llvm::toString(symbol.takeError());
		return false;
	}
	ns_code = NsSince(started) - ns_build - ns_parse - ns_opt;
	prof_line.code = ns_code;
	program->entry = reinterpret_cast<Entry>(symbol->getValue());
	prof_line.ok = program->entry != NULL;
	return program->entry != NULL;
}

// One background compiler owns the shared LLJIT.  A caller that makes a method
// hot only queues it and keeps interpreting, so a compilation never stalls the
// coroutine that happened to cross the threshold.  The job keeps the method
// alive: class metadata is a permanent GC root and methods are never freed.
struct CompileQueue
{
	std::mutex mutex;
	std::condition_variable ready;
	std::deque<lpMethod> jobs;
	std::thread worker;
	bool stopping = false;
};

CompileQueue &GetCompileQueue()
{
	static CompileQueue *queue = new CompileQueue();
	return *queue;
}

// Stops the worker and waits for it to finish the jobs already queued.  The VM
// calls this before it frees class metadata: a queued job refers to a method
// whose constant pool is gone after teardown, and compiling it there crashed
// LLVM's code generator.  Draining while the VM is still alive keeps the async
// path deterministic (a method that became hot is compiled or falls back) and
// only costs the shutdown, never the request path.
void StopCompileWorker()
{
	CompileQueue &queue = GetCompileQueue();
	{
		std::lock_guard<std::mutex> lock(queue.mutex);
		queue.stopping = true;
	}
	queue.ready.notify_all();
	if (queue.worker.joinable())
	{
		queue.worker.join();
	}
}

void CompileWorker()
{
	CompileQueue &queue = GetCompileQueue();
	for (;;)
	{
		lpMethod method = NULL;
		{
			std::unique_lock<std::mutex> lock(queue.mutex);
			queue.ready.wait(lock, [&queue]
			{
				return queue.stopping || !queue.jobs.empty();
			});
			if (queue.stopping && queue.jobs.empty())
			{
				break;
			}
			method = queue.jobs.front();
			queue.jobs.pop_front();
		}
		const unsigned int hits =
			method->llvm_hit_count.load(std::memory_order_relaxed);
		Program *program = new Program();
		program->entry = NULL;
		std::string why;
		if (!CompileAndPublish(method, program, why, hits))
		{
			delete program;
			method->llvm_state.store(3, std::memory_order_release);
			if (Verbose())
			{
				fprintf(stderr, "[llvmjit] fallback %s (%s)\n",
					MethodName(method).c_str(), why.c_str());
			}
			continue;
		}
		{
			ProgramPool &pool = GetProgramPool();
			std::lock_guard<std::mutex> lock(pool.mutex);
			pool.programs.push_back(program);
		}
		// Publish the program before advertising the compiled state.
		method->llvm_program.store(program, std::memory_order_release);
		method->llvm_state.store(2, std::memory_order_release);
		if (Verbose())
		{
			fprintf(stderr, "[llvmjit] compiled %s\n",
				MethodName(method).c_str());
		}
	}
}

void EnqueueCompile(lpMethod method)
{
	// Backstop for an exit that never reaches VMContext::destroy; the normal
	// shutdown goes through darksllvm::Shutdown below.
	static std::once_flag once;
	std::call_once(once, []
	{
		std::atexit(StopCompileWorker);
	});
	CompileQueue &queue = GetCompileQueue();
	{
		std::lock_guard<std::mutex> lock(queue.mutex);
		// Tests may initialise and destroy more than one VM in a process, so a
		// queue stopped by the previous instance starts a fresh worker.
		if (!queue.worker.joinable())
		{
			queue.stopping = false;
			queue.worker = std::thread(CompileWorker);
		}
		queue.jobs.push_back(method);
	}
	queue.ready.notify_one();
}

} // namespace

bool Enabled()
{
	static const bool enabled = ReadEnabled();
	return enabled;
}

void Shutdown()
{
	StopCompileWorker();
}

const Program *Acquire(lpMethod method)
{
	if (!Enabled() || !method || method->isNative() || !method->code_attr)
	{
		return NULL;
	}
	if ((method->accFlag & ACM_SYNCHRONIZED) != 0)
	{
		return NULL;
	}
	int state = method->llvm_state.load(std::memory_order_acquire);
	if (state == 2)
	{
		return method->llvm_program.load(std::memory_order_acquire);
	}
	if (state != 0)
	{
		// Compiling elsewhere, or known to be unsupported.
		return NULL;
	}
	static const int threshold = ReadThreshold();
	static const int min_work = ReadMinWork();
	const unsigned int hits =
		method->llvm_hit_count.fetch_add(1, std::memory_order_relaxed) + 1;
	if (static_cast<int>(hits) < threshold)
	{
		return NULL;
	}
	if (min_work > 0 &&
	    static_cast<long long>(hits) * method->code_attr->code_length <
	    static_cast<long long>(min_work))
	{
		return NULL;
	}
	int expected = 0;
	if (!method->llvm_state.compare_exchange_strong(expected, 1,
	        std::memory_order_acq_rel))
	{
		return expected == 2
			? method->llvm_program.load(std::memory_order_acquire) : NULL;
	}
	if (!SynchronousCompile())
	{
		// Keep interpreting this invocation; the worker publishes the program
		// for the next one.  A compile takes milliseconds while the method that
		// just became hot may be on a latency-sensitive startup path.
		EnqueueCompile(method);
		return NULL;
	}
	Program *program = new Program();
	program->entry = NULL;
	std::string why;
	if (!CompileAndPublish(method, program, why, hits))
	{
		delete program;
		method->llvm_state.store(3, std::memory_order_release);
		if (Verbose())
		{
			fprintf(stderr, "[llvmjit] fallback %s (%s)\n",
				MethodName(method).c_str(), why.c_str());
		}
		return NULL;
	}
	{
		ProgramPool &pool = GetProgramPool();
		std::lock_guard<std::mutex> lock(pool.mutex);
		pool.programs.push_back(program);
	}
	method->llvm_program.store(program, std::memory_order_release);
	method->llvm_state.store(2, std::memory_order_release);
	if (Verbose())
	{
		fprintf(stderr, "[llvmjit] compiled %s\n", MethodName(method).c_str());
	}
	return program;
}

} // namespace darksllvm

#else // !DARKS_JVM_HAVE_LLVM

namespace darksllvm {

bool Enabled()
{
	return false;
}

const Program *Acquire(lpMethod method)
{
	(void)method;
	return NULL;
}

void Shutdown()
{
}

} // namespace darksllvm

#endif // DARKS_JVM_HAVE_LLVM