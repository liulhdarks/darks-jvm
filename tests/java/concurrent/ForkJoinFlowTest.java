import java.util.ArrayList;
import java.util.concurrent.Callable;
import java.util.concurrent.CompletionException;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.Flow;
import java.util.concurrent.ForkJoinPool;
import java.util.concurrent.ForkJoinTask;
import java.util.concurrent.ForkJoinWorkerThread;
import java.util.concurrent.Future;
import java.util.concurrent.RecursiveAction;
import java.util.concurrent.RecursiveTask;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Exercises ForkJoinPool tasks (recursive tasks, actions, raw submissions,
 * common pool) and the Flow interfaces with a small range publisher.
 */
public class ForkJoinFlowTest
{
    static int checks;
    static int failures;

    static void check(boolean ok, String what)
    {
        checks++;
        if (!ok)
        {
            failures++;
            System.out.println("FAIL " + what);
        }
    }

    static final class Fib extends RecursiveTask<Long>
    {
        private final int n;

        Fib(int n)
        {
            this.n = n;
        }

        protected Long compute()
        {
            if (n <= 1)
            {
                return Long.valueOf(n);
            }
            Fib left = new Fib(n - 1);
            Fib right = new Fib(n - 2);
            left.fork();
            right.fork();
            return Long.valueOf(right.join().longValue() + left.join().longValue());
        }
    }

    static final class Sum extends RecursiveTask<Long>
    {
        private final int lo;
        private final int hi;

        Sum(int lo, int hi)
        {
            this.lo = lo;
            this.hi = hi;
        }

        protected Long compute()
        {
            if (hi - lo <= 512)
            {
                long sum = 0;
                for (int i = lo; i < hi; i++)
                {
                    sum += i;
                }
                return Long.valueOf(sum);
            }
            int mid = (lo + hi) >>> 1;
            Sum left = new Sum(lo, mid);
            Sum right = new Sum(mid, hi);
            left.fork();
            long rightValue = right.compute().longValue();
            return Long.valueOf(left.join().longValue() + rightValue);
        }
    }

    static final class Increment extends RecursiveAction
    {
        private final int lo;
        private final int hi;
        private final AtomicLong counter;

        Increment(int lo, int hi, AtomicLong counter)
        {
            this.lo = lo;
            this.hi = hi;
            this.counter = counter;
        }

        protected void compute()
        {
            if (hi - lo <= 256)
            {
                for (int i = lo; i < hi; i++)
                {
                    counter.incrementAndGet();
                }
                return;
            }
            int mid = (lo + hi) >>> 1;
            Increment left = new Increment(lo, mid, counter);
            Increment right = new Increment(mid, hi, counter);
            left.fork();
            right.compute();
            left.join();
        }
    }

    static final class Failing extends RecursiveTask<Integer>
    {
        protected Integer compute()
        {
            throw new IllegalStateException("task failure");
        }
    }

    // A small publisher with demand accounting and cancellation.
    static final class RangePublisher implements Flow.Publisher<Integer>
    {
        private final int count;

        RangePublisher(int count)
        {
            this.count = count;
        }

        public void subscribe(Flow.Subscriber<? super Integer> subscriber)
        {
            RangeSubscription subscription = new RangeSubscription(count, subscriber);
            subscriber.onSubscribe(subscription);
        }
    }

    static final class RangeSubscription implements Flow.Subscription
    {
        private final int count;
        private final Flow.Subscriber<? super Integer> subscriber;
        private boolean cancelled;
        private boolean completed;
        private boolean draining;
        private int demand;
        private int next;

        RangeSubscription(int count, Flow.Subscriber<? super Integer> subscriber)
        {
            this.count = count;
            this.subscriber = subscriber;
        }

        public void request(long n)
        {
            if (n <= 0)
            {
                subscriber.onError(new IllegalArgumentException("non-positive request"));
                return;
            }
            synchronized (this)
            {
                if (n == Long.MAX_VALUE)
                {
                    demand = Integer.MAX_VALUE;
                }
                else if (demand < Integer.MAX_VALUE)
                {
                    long grown = demand + n;
                    demand = grown > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) grown;
                }
                if (draining)
                {
                    return;
                }
                draining = true;
            }
            while (true)
            {
                drain();
                synchronized (this)
                {
                    if (!cancelled && !completed && demand > 0)
                    {
                        continue;
                    }
                    draining = false;
                    return;
                }
            }
        }

        public void cancel()
        {
            synchronized (this)
            {
                cancelled = true;
            }
        }

        private void drain()
        {
            while (true)
            {
                int item;
                synchronized (this)
                {
                    if (cancelled)
                    {
                        return;
                    }
                    if (demand == 0)
                    {
                        return;
                    }
                    if (next >= count)
                    {
                        if (completed)
                        {
                            return;
                        }
                        completed = true;
                        item = -1;
                    }
                    else
                    {
                        item = next;
                        next++;
                        demand--;
                    }
                }
                if (item < 0)
                {
                    subscriber.onComplete();
                    return;
                }
                subscriber.onNext(Integer.valueOf(item));
            }
        }
    }

    public static void main(String[] args) throws Exception
    {
        check(ForkJoinPool.getCommonPoolParallelism() >= 1,
              "common pool has a parallelism");
        check(ForkJoinPool.commonPool() == ForkJoinPool.commonPool(),
              "common pool is a singleton");

        ForkJoinPool pool = new ForkJoinPool(3);
        try
        {
            check(pool.getParallelism() == 3, "reported parallelism");

            long fib = pool.invoke(new Fib(16)).longValue();
            check(fib == 987L, "recursive fib(16) = " + fib);

            long sum = pool.invoke(new Sum(0, 100000)).longValue();
            check(sum == 4999950000L, "parallel range sum = " + sum);

            AtomicLong counter = new AtomicLong();
            pool.invoke(new Increment(0, 10000, counter));
            check(counter.get() == 10000L, "recursive action count = " + counter.get());

            // execute() lands on a real fork/join worker.
            final CountDownLatch workerRan = new CountDownLatch(1);
            pool.execute(new Runnable()
            {
                public void run()
                {
                    if (Thread.currentThread() instanceof ForkJoinWorkerThread)
                    {
                        workerRan.countDown();
                    }
                }
            });
            check(workerRan.await(10, TimeUnit.SECONDS),
                  "execute ran on a ForkJoinWorkerThread");

            // submit(Callable) goes through AbstractExecutorService.
            Future<Integer> submitted = pool.submit(new Callable<Integer>()
            {
                public Integer call()
                {
                    return Integer.valueOf(11);
                }
            });
            check(submitted.get(10, TimeUnit.SECONDS).intValue() == 11,
                  "submit(Callable) result");

            // Task failures surface through invoke as CompletionException.
            try
            {
                pool.invoke(new Failing());
                check(false, "invoke must fail for a throwing task");
            }
            catch (CompletionException e)
            {
                check(e.getCause() instanceof IllegalStateException,
                      "task failure propagated");
            }

            // ForkJoinTask.adapt runs a plain runnable on the pool.
            final CountDownLatch adapted = new CountDownLatch(1);
            pool.invoke(ForkJoinTask.adapt(new Runnable()
            {
                public void run()
                {
                    adapted.countDown();
                }
            }));
            check(adapted.getCount() == 0L, "adapted runnable executed");

            check(!pool.isTerminated(), "pool still alive before shutdown");
        }
        finally
        {
            pool.shutdown();
            check(pool.awaitTermination(10, TimeUnit.SECONDS), "pool terminated");
        }
        check(pool.isShutdown() && pool.isTerminated(), "pool shutdown state");
        try
        {
            pool.execute(new Runnable()
            {
                public void run()
                {
                }
            });
            check(false, "execute after shutdown must be rejected");
        }
        catch (RejectedExecutionException expected)
        {
            check(true, "execute after shutdown rejected");
        }

        // The common pool can run a task without an explicit pool.
        long common = ForkJoinPool.commonPool().invoke(new Sum(0, 4096)).longValue();
        check(common == 8386560L, "common pool range sum = " + common);

        // Flow: request drives delivery, cancel stops it.
        final ArrayList<Integer> received = new ArrayList<Integer>();
        final CountDownLatch done = new CountDownLatch(1);
        final Throwable[] error = new Throwable[1];
        new RangePublisher(10).subscribe(new Flow.Subscriber<Integer>()
        {
            private Flow.Subscription subscription;

            public void onSubscribe(Flow.Subscription s)
            {
                subscription = s;
                s.request(Long.MAX_VALUE);
            }

            public void onNext(Integer item)
            {
                synchronized (received)
                {
                    received.add(item);
                }
            }

            public void onError(Throwable failure)
            {
                error[0] = failure;
                done.countDown();
            }

            public void onComplete()
            {
                done.countDown();
            }
        });
        check(done.await(5, TimeUnit.SECONDS), "flow completed");
        check(error[0] == null, "flow had no error");
        check(received.size() == 10, "flow delivered all items: " + received.size());
        check(received.get(0).intValue() == 0 && received.get(9).intValue() == 9,
              "flow delivered the range in order");

        final int[] bounded = new int[1];
        final Flow.Subscription[] boundedRef = new Flow.Subscription[1];
        new RangePublisher(5).subscribe(new Flow.Subscriber<Integer>()
        {
            public void onSubscribe(Flow.Subscription s)
            {
                boundedRef[0] = s;
                s.request(2);
            }

            public void onNext(Integer item)
            {
                bounded[0]++;
            }

            public void onError(Throwable failure)
            {
            }

            public void onComplete()
            {
            }
        });
        check(bounded[0] == 2, "demand limited delivery to 2");
        boundedRef[0].request(1);
        check(bounded[0] == 3, "further demand delivered one more");
        boundedRef[0].cancel();
        boundedRef[0].request(10);
        check(bounded[0] == 3, "cancel stopped delivery");

        Flow.Processor<Integer, Integer> processor = new Flow.Processor<Integer, Integer>()
        {
            public void subscribe(Flow.Subscriber<? super Integer> subscriber)
            {
            }

            public void onSubscribe(Flow.Subscription subscription)
            {
            }

            public void onNext(Integer item)
            {
            }

            public void onError(Throwable failure)
            {
            }

            public void onComplete()
            {
            }
        };
        check(processor != null, "Flow.Processor is usable");

        System.out.println("forkjoin flow: ok checks=" + checks
                           + " failures=" + failures);
        if (failures != 0)
        {
            System.exit(1);
        }
    }
}
