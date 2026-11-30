// String concatenation compiles to an invokedynamic call site (StringConcat
// Factory.makeConcatWithConstants); the LLVM tier delegates the instruction to
// the interpreter's single-step handler, so a hot concatenation loop compiles
// whole instead of falling back.
public class JitConcatOps {
    static String build(int i) {
        return "v=" + i + " sq=" + (i * i);
    }

    public static void main(String[] args) {
        String last = "";
        for (int i = 0; i < 5; i++) {
            last = build(i);
        }
        System.out.println(last);
        System.out.println("concat: ok");
    }
}
