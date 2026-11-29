// monitorenter/monitorexit are compiled through the LLVM monitor helper: a
// synchronized block inside a compiled method must stay atomic across
// coroutines, recursive entry must nest, a contended enter must park and retry,
// a null receiver must raise the interpreter's exception, and an exception
// unwinding the frame must release the monitor.
public class JitMonitorOps {
    static final Object LOCK = new Object();
    static final Object NEST = new Object();
    static int shared;
    static int nested;
    static int npeCaught;

    static void bump(int n) {
        synchronized (LOCK) {
            shared += n;
        }
    }

    static int nest(int depth) {
        synchronized (NEST) {
            nested++;
            if (depth <= 0) {
                return 0;
            }
            return 1 + nest(depth - 1);
        }
    }

    static void nullEnter() {
        Object o = null;
        synchronized (o) {
            shared = -1000;
        }
    }

    static void throwInside() {
        synchronized (LOCK) {
            Object o = null;
            shared = o.hashCode();
        }
    }

    static Thread worker(final int count) {
        return new Thread(new Runnable() {
            public void run() {
                for (int i = 0; i < count; i++) {
                    bump(1);
                }
            }
        });
    }

    public static void main(String[] args) throws Exception {
        for (int i = 0; i < 100; i++) {
            bump(1);
        }
        int depth = nest(4);

        Thread a = worker(2000);
        Thread b = worker(2000);
        a.start();
        b.start();
        a.join(30000);
        b.join(30000);
        if (a.isAlive() || b.isAlive()) {
            System.out.println("monitor: stuck");
            return;
        }

        try {
            nullEnter();
        } catch (NullPointerException e) {
            npeCaught += 1;
        }

        Thread t = new Thread(new Runnable() {
            public void run() {
                try {
                    throwInside();
                } catch (NullPointerException e) {
                    npeCaught += 10;
                }
            }
        });
        t.start();
        t.join(30000);

        // The unwinding compiled frame must have released LOCK; otherwise this
        // acquisition parks forever.
        synchronized (LOCK) {
            shared += 0;
        }

        System.out.println("monitor shared=" + shared + " nest=" + depth +
                           " nested=" + nested + " npe=" + npeCaught);
        if (shared == 4100 && depth == 4 && nested == 5 && npeCaught == 11) {
            System.out.println("monitor: ok");
        } else {
            System.out.println("monitor: FAIL");
        }
    }
}