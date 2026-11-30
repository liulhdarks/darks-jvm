// athrow is delegated to the interpreter's single-step handler, so
// thrower()/caught() compile like any other method while keeping the
// exception-table semantics (in-frame catch deopts to the handler pc, no
// handler unwinds).  syncBlock() compiles through the monitor helper and must
// keep the interpreter's semantics.  The size cap keeps oversized methods
// interpreted too, so big() must report a code-length fallback and still run.
public class JitWidenOps {
    static final Object LOCK = new Object();
    static int counter;

    static void syncBlock(int n) {
        synchronized (LOCK) {
            counter += n;
        }
    }

    static int thrower(int x) {
        if (x < 0) {
            throw new IllegalStateException("neg");
        }
        return x * 2;
    }

    static int caught(int x) {
        try {
            if (x > 0) {
                throw new IllegalArgumentException("pos");
            }
            return 1;
        } catch (IllegalArgumentException e) {
            return 42;
        }
    }

    static int big(int x) {
        int s = 0;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        s += x * 3 + 4;
        s += x * 3 + 5;
        s += x * 3 + 6;
        s += x * 3 + 0;
        s += x * 3 + 1;
        s += x * 3 + 2;
        s += x * 3 + 3;
        return s;
    }

    public static void main(String[] args) {
        for (int i = 0; i < 8; i++) {
            syncBlock(i);
        }
        int twice = thrower(5);
        int uncaught = 0;
        try {
            thrower(-1);
        } catch (IllegalStateException e) {
            uncaught = 1;
        }
        int handler = caught(1);
        int plain = caught(0);
        int large = big(1);
        System.out.println("widen counter=" + counter + " twice=" + twice
                + " uncaught=" + uncaught + " handler=" + handler
                + " plain=" + plain + " big=" + large);
        System.out.println("widen: ok");
    }
}
