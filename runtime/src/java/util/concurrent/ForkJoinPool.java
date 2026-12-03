package java.util.concurrent;

import java.util.ArrayList;
import java.util.List;

/**
 * A small fork/join executor that runs its workers as darks-jvm threads
 * (coroutines).  Forked tasks sit on a shared queue; a join that finds an
 * unclaimed task runs it on the joining thread, so recursive divide and
 * conquer work always makes progress with a bounded number of workers.
 *
 * <p>The common pool backs {@link CompletableFuture}'s asynchronous factory
 * and stage methods.
 */
public class ForkJoinPool extends AbstractExecutorService
{
    private static final ForkJoinPool COMMON = new ForkJoinPool(
        Math.max(1, Runtime.getRuntime().availableProcessors() - 1));

    private static final ThreadLocal<ForkJoinPool> CONTEXT =
        new ThreadLocal<ForkJoinPool>();

    private static int poolSeq;

    private static synchronized int nextPoolId()
    {
        poolSeq++;
        return poolSeq;
    }

    private final Object lock = new Object();
    private final ArrayList<ForkJoinTask<?>> queue = new ArrayList<ForkJoinTask<?>>();
    private final ArrayList<Thread> workers = new ArrayList<Thread>();
    private final int parallelism;
    private final ThreadFactory factory;
    private int head;
    private int workerCount;
    private boolean shutdown;

    public ForkJoinPool()
    {
        this(Math.max(1, Runtime.getRuntime().availableProcessors() - 1));
    }

    public ForkJoinPool(int parallelism)
    {
        if (parallelism <= 0)
        {
            throw new IllegalArgumentException("parallelism <= 0");
        }
        this.parallelism = parallelism;
        this.factory = new WorkerFactory("ForkJoinPool-" + nextPoolId() + "-worker-");
    }

    public static ForkJoinPool commonPool()
    {
        return COMMON;
    }

    public static int getCommonPoolParallelism()
    {
        return COMMON.getParallelism();
    }

    public int getParallelism()
    {
        return parallelism;
    }

    // ------------------------------------------------------------------
    // Context of the pool a task runs in, used by ForkJoinTask.fork().
    // ------------------------------------------------------------------

    static ForkJoinPool current()
    {
        return CONTEXT.get();
    }

    static void pushContext(ForkJoinPool pool)
    {
        CONTEXT.set(pool);
    }

    static void popContext(ForkJoinPool previous)
    {
        if (previous == null)
        {
            CONTEXT.remove();
        }
        else
        {
            CONTEXT.set(previous);
        }
    }

    // ------------------------------------------------------------------
    // Task submission.
    // ------------------------------------------------------------------

    final void submitTask(ForkJoinTask<?> task)
    {
        task.bindPool(this);
        synchronized (lock)
        {
            if (shutdown)
            {
                throw new RejectedExecutionException("pool is shut down");
            }
            if (!task.markQueued())
            {
                return;
            }
            queue.add(task);
            lock.notify();
        }
        growWorkers();
    }

    public void execute(Runnable command)
    {
        if (command == null)
        {
            throw new NullPointerException("command");
        }
        submitTask(ForkJoinTask.adapt(command));
    }

    public <T> T invoke(ForkJoinTask<T> task)
    {
        if (task == null)
        {
            throw new NullPointerException("task");
        }
        task.bindPool(this);
        ForkJoinPool previous = current();
        pushContext(this);
        try
        {
            return task.invoke();
        }
        finally
        {
            popContext(previous);
        }
    }

    // ------------------------------------------------------------------
    // Worker management.
    // ------------------------------------------------------------------

    private void growWorkers()
    {
        Thread worker = null;
        synchronized (lock)
        {
            if (!shutdown && workerCount < parallelism)
            {
                workerCount++;
                worker = factory.newThread(new Worker());
                workers.add(worker);
            }
        }
        if (worker != null)
        {
            try
            {
                worker.start();
            }
            catch (RuntimeException failure)
            {
                synchronized (lock)
                {
                    workerCount--;
                    workers.remove(worker);
                    lock.notifyAll();
                }
                throw failure;
            }
        }
    }

    private void compactQueue()
    {
        if (head == 0)
        {
            return;
        }
        int size = queue.size();
        for (int i = head; i < size; i++)
        {
            queue.set(i - head, queue.get(i));
        }
        while (queue.size() > size - head)
        {
            queue.remove(queue.size() - 1);
        }
        head = 0;
    }

    private final class Worker implements Runnable
    {
        public void run()
        {
            ForkJoinPool previous = CONTEXT.get();
            pushContext(ForkJoinPool.this);
            try
            {
                while (true)
                {
                    ForkJoinTask<?> task;
                    synchronized (lock)
                    {
                        while (!shutdown && head >= queue.size())
                        {
                            try
                            {
                                lock.wait();
                            }
                            catch (InterruptedException ignored)
                            {
                            }
                        }
                        if (head >= queue.size())
                        {
                            workerCount--;
                            workers.remove(Thread.currentThread());
                            lock.notifyAll();
                            return;
                        }
                        task = queue.get(head);
                        queue.set(head, null);
                        head++;
                        if (head > 64 && head * 2 >= queue.size())
                        {
                            compactQueue();
                        }
                    }
                    try
                    {
                        task.execFromPool();
                    }
                    catch (Throwable ignored)
                    {
                        // A failing task must not kill the worker.
                    }
                }
            }
            finally
            {
                popContext(previous);
            }
        }
    }

    private final class WorkerFactory implements ThreadFactory
    {
        private final String prefix;
        private int counter;

        WorkerFactory(String prefix)
        {
            this.prefix = prefix;
        }

        public Thread newThread(Runnable runnable)
        {
            ForkJoinWorkerThread thread =
                new ForkJoinWorkerThread(ForkJoinPool.this, runnable);
            synchronized (this)
            {
                counter++;
                thread.setName(prefix + counter);
            }
            return thread;
        }
    }

    // ------------------------------------------------------------------
    // Lifecycle and statistics.
    // ------------------------------------------------------------------

    public void shutdown()
    {
        synchronized (lock)
        {
            if (!shutdown)
            {
                shutdown = true;
                lock.notifyAll();
            }
        }
    }

    public List<Runnable> shutdownNow()
    {
        ArrayList<Runnable> pending = new ArrayList<Runnable>();
        ArrayList<Thread> toInterrupt = new ArrayList<Thread>();
        synchronized (lock)
        {
            shutdown = true;
            for (int i = head; i < queue.size(); i++)
            {
                final ForkJoinTask<?> task = queue.get(i);
                if (task != null)
                {
                    pending.add(new Runnable()
                    {
                        public void run()
                        {
                            task.execFromPool();
                        }
                    });
                }
            }
            queue.clear();
            head = 0;
            toInterrupt.addAll(workers);
            lock.notifyAll();
        }
        for (int i = 0; i < toInterrupt.size(); i++)
        {
            toInterrupt.get(i).interrupt();
        }
        return pending;
    }

    public boolean isShutdown()
    {
        synchronized (lock)
        {
            return shutdown;
        }
    }

    public boolean isTerminated()
    {
        synchronized (lock)
        {
            return shutdown && workerCount == 0 && head >= queue.size();
        }
    }

    public boolean awaitTermination(long timeout, TimeUnit unit)
        throws InterruptedException
    {
        long millis = unit.toMillis(timeout);
        if (timeout > 0 && millis <= 0)
        {
            millis = 1;
        }
        long deadline = System.currentTimeMillis() + millis;
        synchronized (lock)
        {
            while (true)
            {
                if (shutdown && workerCount == 0 && head >= queue.size())
                {
                    return true;
                }
                long remaining = deadline - System.currentTimeMillis();
                if (remaining <= 0)
                {
                    return false;
                }
                lock.wait(remaining);
            }
        }
    }

    public int getPoolSize()
    {
        synchronized (lock)
        {
            return workerCount;
        }
    }

    public int getActiveThreadCount()
    {
        synchronized (lock)
        {
            return workerCount;
        }
    }

    public int getRunningThreadCount()
    {
        synchronized (lock)
        {
            return workerCount;
        }
    }

    public int getQueuedTaskCount()
    {
        synchronized (lock)
        {
            return queue.size() - head;
        }
    }

    public long getStealCount()
    {
        return 0L;
    }

    public String toString()
    {
        synchronized (lock)
        {
            return "ForkJoinPool[parallelism=" + parallelism
                + ", workers=" + workerCount
                + ", queued=" + (queue.size() - head) + "]";
        }
    }
}
