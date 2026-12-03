package java.util.concurrent;

/**
 * A task that can be forked and joined inside a {@link ForkJoinPool}.
 *
 * Unlike the JDK implementation this one does not rely on a work-stealing
 * deques: a forked task is queued on its pool, and {@link #join()} helps by
 * running the task inline when it has not been claimed yet.  That keeps a
 * recursive fork/join computation making progress even when every pool
 * worker is already busy, without spawning a thread per fork.
 */
public abstract class ForkJoinTask<V> implements Future<V>
{
    private static final int NEW = 0;
    private static final int RUNNING = 1;
    private static final int DONE = 2;
    private static final int CANCELLED = 3;

    private final Object lock = new Object();
    private int state = NEW;
    private Throwable failure;
    private Thread runner;
    private ForkJoinPool pool;
    private boolean queued;

    protected abstract boolean exec();

    public abstract V getRawResult();

    protected abstract void setRawResult(V value);

    /**
     * Queues this task on the current pool (or the common pool when called
     * outside a pool) so that a worker, or a joiner, can run it.
     */
    public final ForkJoinTask<V> fork()
    {
        ForkJoinPool target = ForkJoinPool.current();
        if (target == null)
        {
            target = ForkJoinPool.commonPool();
        }
        target.submitTask(this);
        return this;
    }

    /**
     * Waits for the task and returns its raw result.  If the task has not
     * been claimed by a worker yet, the caller runs it inline.
     */
    public final V join()
    {
        runOrWait();
        return reportResult();
    }

    /** Runs the task and returns its result, propagating failures. */
    public final V invoke()
    {
        ForkJoinPool previous = ForkJoinPool.current();
        ForkJoinPool target = pool;
        if (target == null)
        {
            target = previous != null ? previous : ForkJoinPool.commonPool();
        }
        ForkJoinPool.pushContext(target);
        try
        {
            runOrWait();
            return reportResult();
        }
        finally
        {
            ForkJoinPool.popContext(previous);
        }
    }

    public final boolean isDone()
    {
        synchronized (lock)
        {
            return state == DONE || state == CANCELLED;
        }
    }

    public final boolean isCancelled()
    {
        synchronized (lock)
        {
            return state == CANCELLED;
        }
    }

    public final boolean isCompletedNormally()
    {
        synchronized (lock)
        {
            return state == DONE && failure == null;
        }
    }

    public final Throwable getException()
    {
        synchronized (lock)
        {
            if (state == CANCELLED)
            {
                return new CancellationException();
            }
            return failure;
        }
    }

    public boolean cancel(boolean mayInterruptIfRunning)
    {
        synchronized (lock)
        {
            if (state != NEW)
            {
                return false;
            }
            state = CANCELLED;
            lock.notifyAll();
            return true;
        }
    }

    public final V get() throws InterruptedException, ExecutionException
    {
        if (claim())
        {
            runBody();
        }
        synchronized (lock)
        {
            while (state == RUNNING)
            {
                if (runner == Thread.currentThread())
                {
                    throw new IllegalStateException("cannot join a task from its own execution");
                }
                lock.wait();
            }
            return reportLocked();
        }
    }

    public final V get(long timeout, TimeUnit unit)
        throws InterruptedException, ExecutionException, TimeoutException
    {
        long millis = unit.toMillis(timeout);
        if (timeout > 0 && millis <= 0)
        {
            millis = 1;
        }
        long deadline = System.currentTimeMillis() + millis;
        if (claim())
        {
            runBody();
        }
        synchronized (lock)
        {
            while (state == RUNNING)
            {
                if (runner == Thread.currentThread())
                {
                    throw new IllegalStateException("cannot join a task from its own execution");
                }
                long remaining = deadline - System.currentTimeMillis();
                if (remaining <= 0)
                {
                    throw new TimeoutException("Timeout after " + millis + " milliseconds");
                }
                lock.wait(remaining);
            }
            return reportLocked();
        }
    }

    /** Joins without throwing the task's failure. */
    public final void quietlyJoin()
    {
        try
        {
            join();
        }
        catch (RuntimeException ignored)
        {
        }
    }

    public static void invokeAll(ForkJoinTask<?>... tasks)
    {
        if (tasks == null)
        {
            throw new NullPointerException("tasks");
        }
        for (int i = 0; i < tasks.length; i++)
        {
            if (tasks[i] == null)
            {
                throw new NullPointerException("tasks[" + i + "]");
            }
            tasks[i].fork();
        }
        for (int i = 0; i < tasks.length; i++)
        {
            tasks[i].join();
        }
    }

    public static ForkJoinTask<?> adapt(Runnable runnable)
    {
        if (runnable == null)
        {
            throw new NullPointerException("runnable");
        }
        return new AdaptedRunnable(runnable);
    }

    public static <T> ForkJoinTask<T> adapt(Callable<? extends T> callable)
    {
        if (callable == null)
        {
            throw new NullPointerException("callable");
        }
        return new AdaptedCallable<T>(callable);
    }

    // ------------------------------------------------------------------
    // Package-private hooks used by ForkJoinPool.
    // ------------------------------------------------------------------

    final void bindPool(ForkJoinPool target)
    {
        synchronized (lock)
        {
            if (pool == null)
            {
                pool = target;
            }
        }
    }

    final boolean markQueued()
    {
        synchronized (lock)
        {
            if (state != NEW || queued)
            {
                return false;
            }
            queued = true;
            return true;
        }
    }

    final void execFromPool()
    {
        if (claim())
        {
            runBody();
        }
    }

    // ------------------------------------------------------------------
    // Internals.
    // ------------------------------------------------------------------

    private boolean claim()
    {
        synchronized (lock)
        {
            if (state == NEW)
            {
                state = RUNNING;
                queued = false;
                runner = Thread.currentThread();
                return true;
            }
            return false;
        }
    }

    private void runOrWait()
    {
        if (claim())
        {
            runBody();
            return;
        }
        synchronized (lock)
        {
            while (state == RUNNING)
            {
                if (runner == Thread.currentThread())
                {
                    throw new IllegalStateException("cannot join a task from its own execution");
                }
                try
                {
                    lock.wait();
                }
                catch (InterruptedException e)
                {
                    Thread.currentThread().interrupt();
                    throw new CompletionException(e);
                }
            }
        }
    }

    private void runBody()
    {
        boolean ok = false;
        Throwable thrown = null;
        try
        {
            ok = exec();
        }
        catch (Throwable t)
        {
            thrown = t;
        }
        synchronized (lock)
        {
            if (state != CANCELLED)
            {
                if (!ok && thrown == null)
                {
                    state = CANCELLED;
                }
                else
                {
                    failure = thrown;
                    state = DONE;
                }
            }
            lock.notifyAll();
        }
    }

    private V reportResult()
    {
        synchronized (lock)
        {
            return reportLocked();
        }
    }

    private V reportLocked()
    {
        if (state == CANCELLED)
        {
            throw new CancellationException();
        }
        if (failure != null)
        {
            throw new CompletionException(failure);
        }
        return getRawResult();
    }

    private static final class AdaptedRunnable extends ForkJoinTask<Void>
    {
        private final Runnable runnable;

        AdaptedRunnable(Runnable runnable)
        {
            this.runnable = runnable;
        }

        protected boolean exec()
        {
            runnable.run();
            return true;
        }

        public Void getRawResult()
        {
            return null;
        }

        protected void setRawResult(Void value)
        {
        }
    }

    private static final class AdaptedCallable<T> extends ForkJoinTask<T>
    {
        private final Callable<? extends T> callable;
        private T result;

        AdaptedCallable(Callable<? extends T> callable)
        {
            this.callable = callable;
        }

        protected boolean exec()
        {
            try
            {
                result = callable.call();
            }
            catch (Exception e)
            {
                throw new CompletionException(e);
            }
            return true;
        }

        public T getRawResult()
        {
            return result;
        }

        protected void setRawResult(T value)
        {
            result = value;
        }
    }
}
