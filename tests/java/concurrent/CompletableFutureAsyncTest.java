import java.util.concurrent.CancellationException;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CompletionException;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ForkJoinPool;
import java.util.concurrent.TimeUnit;
import java.util.function.BiConsumer;
import java.util.function.Function;
import java.util.function.Supplier;

/**
 * Checks that CompletableFuture stages really run asynchronously: the
 * factory methods return before the supplier finishes, *Async stages run on
 * the common pool, non-async stages stay inline, and allOf never blocks the
 * caller.
 */
public class CompletableFutureAsyncTest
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

    public static void main(String[] args) throws Exception
    {
        final Thread main = Thread.currentThread();

        // supplyAsync returns before the supplier ran, and runs it on a
        // pool worker rather than on the caller.
        final CountDownLatch started = new CountDownLatch(1);
        final CountDownLatch release = new CountDownLatch(1);
        CompletableFuture<String> async = CompletableFuture.supplyAsync(
            new Supplier<String>()
            {
                public String get()
                {
                    started.countDown();
                    try
                    {
                        release.await();
                    }
                    catch (InterruptedException e)
                    {
                        throw new RuntimeException(e);
                    }
                    return Thread.currentThread() == main ? "caller" : "worker";
                }
            });
        check(started.await(5, TimeUnit.SECONDS), "supplyAsync started off the caller");
        check(!async.isDone(), "supplyAsync did not complete inline");
        release.countDown();
        check("worker".equals(async.get(5, TimeUnit.SECONDS)),
              "supplier ran on a pool worker");

        // runAsync obeys the same contract.
        final CountDownLatch ran = new CountDownLatch(1);
        CompletableFuture<Void> run = CompletableFuture.runAsync(new Runnable()
        {
            public void run()
            {
                ran.countDown();
            }
        });
        check(ran.await(5, TimeUnit.SECONDS), "runAsync executed");

        // Non-async stages run inline on the thread that completes the stage.
        final Thread[] inlineThread = new Thread[1];
        CompletableFuture<Integer> base = new CompletableFuture<Integer>();
        CompletableFuture<Integer> inline = base.thenApply(new Function<Integer, Integer>()
        {
            public Integer apply(Integer value)
            {
                inlineThread[0] = Thread.currentThread();
                return value + 1;
            }
        });
        base.complete(41);
        check(inlineThread[0] == main, "thenApply ran on the completing thread");
        check(inline.join() == 42, "thenApply result");

        // Async stages run on the pool, not on the caller.
        final Thread[] asyncThread = new Thread[1];
        CompletableFuture<Integer> base2 = new CompletableFuture<Integer>();
        CompletableFuture<Integer> mapped = base2.thenApplyAsync(
            new Function<Integer, Integer>()
            {
                public Integer apply(Integer value)
                {
                    asyncThread[0] = Thread.currentThread();
                    return value * 2;
                }
            });
        base2.complete(21);
        check(mapped.get(5, TimeUnit.SECONDS) == 42, "thenApplyAsync result");
        check(asyncThread[0] != main, "thenApplyAsync ran on a pool worker");

        // thenAcceptAsync / thenRunAsync side effects.
        final CountDownLatch accepted = new CountDownLatch(1);
        CompletableFuture.completedFuture(Integer.valueOf(3))
            .thenAcceptAsync(new java.util.function.Consumer<Integer>()
            {
                public void accept(Integer value)
                {
                    if (value.intValue() == 3)
                    {
                        accepted.countDown();
                    }
                }
            });
        check(accepted.await(5, TimeUnit.SECONDS), "thenAcceptAsync ran");

        final CountDownLatch ranStage = new CountDownLatch(1);
        CompletableFuture.completedFuture(Integer.valueOf(3)).thenRunAsync(new Runnable()
        {
            public void run()
            {
                ranStage.countDown();
            }
        });
        check(ranStage.await(5, TimeUnit.SECONDS), "thenRunAsync ran");

        // Composition follows the inner completion.
        CompletableFuture<Integer> composed = CompletableFuture
            .completedFuture(Integer.valueOf(4))
            .thenCompose(new Function<Integer, java.util.concurrent.CompletionStage<Integer>>()
            {
                public java.util.concurrent.CompletionStage<Integer> apply(Integer value)
                {
                    return CompletableFuture.supplyAsync(new Supplier<Integer>()
                    {
                        public Integer get()
                        {
                            return Integer.valueOf(8);
                        }
                    });
                }
            });
        check(composed.get(5, TimeUnit.SECONDS).intValue() == 8, "thenCompose result");

        // Failures propagate, exceptionally recovers, handle sees both cases.
        CompletableFuture<Integer> boom = CompletableFuture.supplyAsync(
            new Supplier<Integer>()
            {
                public Integer get()
                {
                    throw new IllegalStateException("boom");
                }
            });
        try
        {
            boom.join();
            check(false, "join must throw for a failed stage");
        }
        catch (CompletionException e)
        {
            check(e.getCause() instanceof IllegalStateException, "join wraps the failure");
        }
        check(boom.exceptionally(new Function<Throwable, Integer>()
        {
            public Integer apply(Throwable failure)
            {
                return Integer.valueOf(7);
            }
        }).get(5, TimeUnit.SECONDS).intValue() == 7, "exceptionally recovered");

        final int[] seen = new int[2];
        boom.handle(new java.util.function.BiFunction<Integer, Throwable, Integer>()
        {
            public Integer apply(Integer value, Throwable failure)
            {
                seen[0] = value == null ? -1 : value.intValue();
                seen[1] = failure == null ? 0 : 1;
                return Integer.valueOf(0);
            }
        }).get(5, TimeUnit.SECONDS);
        check(seen[0] == -1 && seen[1] == 1, "handle saw the failure");

        // allOf returns without blocking and completes when the last input
        // completes, including exceptional inputs.
        final CompletableFuture<Integer> one = new CompletableFuture<Integer>();
        final CompletableFuture<Integer> two = new CompletableFuture<Integer>();
        final CompletableFuture<Void> all = CompletableFuture.allOf(one, two);
        check(!all.isDone(), "allOf returned before its inputs completed");
        one.complete(Integer.valueOf(1));
        check(!all.isDone(), "allOf waits for every input");
        two.completeExceptionally(new IllegalArgumentException("two"));
        check(all.isDone(), "allOf completed after the last input");
        try
        {
            all.join();
            check(false, "allOf must report the failure");
        }
        catch (CompletionException e)
        {
            check(e.getCause() instanceof IllegalArgumentException, "allOf kept the failure");
        }
        check(CompletableFuture.allOf().isDone(), "empty allOf is complete");

        // anyOf completes with the first result.
        final CompletableFuture<Integer> first = new CompletableFuture<Integer>();
        final CompletableFuture<Integer> second = new CompletableFuture<Integer>();
        final CompletableFuture<Object> any = CompletableFuture.anyOf(first, second);
        second.complete(Integer.valueOf(9));
        check(((Integer) any.get(5, TimeUnit.SECONDS)).intValue() == 9, "anyOf picked the first result");

        // Blocking stages submitted to the same pool must not deadlock: two
        // tasks rendezvous on separate latches of a two-worker pool.
        ForkJoinPool pool = new ForkJoinPool(2);
        final CountDownLatch aReady = new CountDownLatch(1);
        final CountDownLatch bReady = new CountDownLatch(1);
        CompletableFuture<Void> ra = CompletableFuture.runAsync(new Runnable()
        {
            public void run()
            {
                aReady.countDown();
                try
                {
                    bReady.await();
                }
                catch (InterruptedException e)
                {
                    throw new RuntimeException(e);
                }
            }
        }, pool);
        CompletableFuture<Void> rb = CompletableFuture.runAsync(new Runnable()
        {
            public void run()
            {
                bReady.countDown();
                try
                {
                    aReady.await();
                }
                catch (InterruptedException e)
                {
                    throw new RuntimeException(e);
                }
            }
        }, pool);
        ra.get(10, TimeUnit.SECONDS);
        rb.get(10, TimeUnit.SECONDS);
        check(ra.isDone() && rb.isDone(), "two async tasks rendezvoused");
        pool.shutdown();
        check(pool.awaitTermination(10, TimeUnit.SECONDS), "dedicated pool terminated");

        System.out.println("completable-future async: ok checks=" + checks
                           + " failures=" + failures);
        if (failures != 0)
        {
            System.exit(1);
        }
    }
}
