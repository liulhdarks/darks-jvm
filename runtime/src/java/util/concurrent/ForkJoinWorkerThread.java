package java.util.concurrent;

/**
 * A worker thread of a {@link ForkJoinPool}.  It exists mainly so that code
 * (and tests) can recognise fork/join workers through {@code instanceof}.
 */
public class ForkJoinWorkerThread extends Thread
{
    private final ForkJoinPool pool;

    ForkJoinWorkerThread(ForkJoinPool pool, Runnable target)
    {
        super(target);
        this.pool = pool;
        setDaemon(true);
    }

    public ForkJoinPool getPool()
    {
        return pool;
    }
}
