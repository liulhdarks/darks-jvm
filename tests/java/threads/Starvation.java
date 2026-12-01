/**
 * Ready-queue starvation: a runnable coroutine must be reported when the only
 * worker cannot dispatch it for longer than the starvation threshold.
 *
 * The starvation is constructed rather than inferred from timing noise: the
 * main coroutine is pinned to its carrier, so while it runs a 50 ms busy loop
 * it cannot be preempted and the twelve burners stay in the ready queue for
 * that whole interval.  The interval is deadline driven (System.nanoTime), so
 * it does not shrink on a fast or idle machine; CPU contention can only make
 * the observed wait longer.  That makes the assertion independent of JIT
 * warm-up, class-loading speed and host load, which is what the old
 * "start twelve burners and hope a dispatch quantum exceeds 2 ms" test
 * depended on.
 *
 * Runs with -Ddarks.diag.starvation=1 -Ddarks.diag.starvation.ms=<small> and
 * must report starvation and exit with code 6.
 */
public final class Starvation
{
    static final int THREADS = 12;
    static final int ITERATIONS = 1500000;
    static final long HOLD_MS = 50;

    static volatile long sink;

    static final class Burner extends Thread
    {
        private final int seed;

        Burner(int id)
        {
            super("burner-" + id);
            this.seed = id;
        }

        public void run()
        {
            long acc = seed;
            for (int i = 0; i < ITERATIONS; i++)
            {
                acc = acc * 1103515245L + 12345L;
            }
            if (acc == 42)
            {
                sink = acc;
            }
        }
    }

    /**
     * Class initialisation runs on the triggering (pinned main) coroutine.
     * The loop is bounded by a monotonic deadline, not by an iteration count,
     * so the worker is held for at least HOLD_MS milliseconds on every host.
     */
    static final class Hold
    {
        static long done;

        static
        {
            long deadline = System.nanoTime() + HOLD_MS * 1000000L;
            long acc = 0x9e3779b97f4a7c15L;
            while (System.nanoTime() < deadline)
            {
                for (int i = 0; i < 4096; i++)
                {
                    acc = acc * 1103515245L + 12345L;
                }
            }
            done = acc;
        }
    }

    public static void main(String[] args) throws Exception
    {
        Thread[] threads = new Thread[THREADS];
        for (int i = 0; i < THREADS; i++)
        {
            threads[i] = new Burner(i);
        }
        for (int i = 0; i < THREADS; i++)
        {
            threads[i].start();
        }

        if (Hold.done == 42)
        {
            sink = 1;
        }

        for (int i = 0; i < THREADS; i++)
        {
            threads[i].join();
        }
        System.out.println("starvation: no starvation detected");
    }
}
