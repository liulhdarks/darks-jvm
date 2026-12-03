// ThreadMXBean / ManagementFactory diagnostics: the real coroutine list,
// per-thread Java states, monitor wait graph, stack-trace dumps and the
// SIGQUIT-equivalent dump request.
import java.lang.management.ManagementFactory;
import java.lang.management.ThreadInfo;
import java.lang.management.ThreadMXBean;

public class ThreadDiagTest {
    static final Object GATE = new Object();

    public static void main(String[] args) throws Exception {
        Thread main = Thread.currentThread();
        ThreadMXBean mx = ManagementFactory.getThreadMXBean();

        Thread waiter = new Thread(new Runnable() {
            public void run() {
                try {
                    synchronized (GATE) {
                        GATE.wait();
                    }
                } catch (InterruptedException ignored) {
                }
            }
        }, "diag-waiter");
        waiter.setDaemon(true);

        Thread sleeper = new Thread(new Runnable() {
            public void run() {
                try {
                    Thread.sleep(5000);
                } catch (InterruptedException ignored) {
                }
            }
        }, "diag-sleeper");
        sleeper.setDaemon(true);

        waiter.start();
        sleeper.start();
        Thread.sleep(100);

        int count = mx.getThreadCount();
        if (count < 3) {
            throw new RuntimeException("thread count " + count);
        }
        long[] ids = mx.getAllThreadIds();
        if (!contains(ids, main.getId()) || !contains(ids, waiter.getId())
                || !contains(ids, sleeper.getId())) {
            throw new RuntimeException("thread ids incomplete: " + count);
        }
        if (mx.getPeakThreadCount() < count) {
            throw new RuntimeException("peak " + mx.getPeakThreadCount() + " < " + count);
        }
        if (mx.getTotalStartedThreadCount() < 3L) {
            throw new RuntimeException("started " + mx.getTotalStartedThreadCount());
        }

        ThreadInfo waiterInfo = mx.getThreadInfo(waiter.getId());
        if (waiterInfo == null || !"diag-waiter".equals(waiterInfo.getThreadName())) {
            throw new RuntimeException("waiter info missing");
        }
        if (waiterInfo.getThreadState() != Thread.State.WAITING) {
            throw new RuntimeException("waiter info state " + waiterInfo.getThreadState());
        }
        if (waiterInfo.getLockName() == null) {
            throw new RuntimeException("waiter has no lock name");
        }
        if (waiter.getState() != Thread.State.WAITING) {
            throw new RuntimeException("waiter state " + waiter.getState());
        }

        ThreadInfo sleeperInfo = mx.getThreadInfo(sleeper.getId());
        if (sleeperInfo == null
                || sleeperInfo.getThreadState() != Thread.State.TIMED_WAITING) {
            throw new RuntimeException("sleeper info state "
                    + (sleeperInfo == null ? "null" : sleeperInfo.getThreadState()));
        }
        if (!sleeperInfo.isDaemon()) {
            throw new RuntimeException("sleeper not reported as daemon");
        }
        if (sleeper.getState() != Thread.State.TIMED_WAITING) {
            throw new RuntimeException("sleeper state " + sleeper.getState());
        }
        if (mx.getDaemonThreadCount() < 2) {
            throw new RuntimeException("daemon count " + mx.getDaemonThreadCount());
        }

        final Object left = new Object();
        final Object right = new Object();
        Thread first = deadlockHalf(left, right, "diag-dl-a");
        Thread second = deadlockHalf(right, left, "diag-dl-b");
        first.setDaemon(true);
        second.setDaemon(true);
        first.start();
        second.start();
        Thread.sleep(300);

        long[] deadlocked = mx.findDeadlockedThreads();
        if (deadlocked == null || deadlocked.length < 2
                || !contains(deadlocked, first.getId())
                || !contains(deadlocked, second.getId())) {
            throw new RuntimeException("deadlock not reported");
        }
        ThreadInfo blocked = mx.getThreadInfo(first.getId());
        if (blocked == null || blocked.getThreadState() != Thread.State.BLOCKED) {
            throw new RuntimeException("blocked state "
                    + (blocked == null ? "null" : blocked.getThreadState()));
        }
        if (blocked.getLockOwnerId() != second.getId()) {
            throw new RuntimeException("lock owner " + blocked.getLockOwnerId()
                    + " != " + second.getId());
        }

        ThreadInfo[] dump = mx.dumpAllThreads(false, false);
        if (dump == null || dump.length < 3) {
            throw new RuntimeException("dump size "
                    + (dump == null ? -1 : dump.length));
        }
        boolean stackSeen = false;
        for (int i = 0; i < dump.length; i++) {
            if (dump[i] != null && dump[i].getThreadId() == sleeper.getId()
                    && dump[i].getStackTrace().length > 0) {
                stackSeen = true;
            }
        }
        if (!stackSeen) {
            throw new RuntimeException("no parked stack trace in dump");
        }

        // Same path as SIGQUIT: the scheduler prints the dump at its idle point.
        ManagementFactory.dumpThreads();
        Thread.sleep(100);

        synchronized (GATE) {
            GATE.notifyAll();
        }
        System.out.println("thread-diag ok threads=" + count
                + " deadlocked=" + deadlocked.length + " dump=" + dump.length);
    }

    private static Thread deadlockHalf(final Object hold, final Object want,
                                       String name) {
        return new Thread(new Runnable() {
            public void run() {
                synchronized (hold) {
                    try {
                        Thread.sleep(50);
                    } catch (InterruptedException ignored) {
                    }
                    synchronized (want) {
                    }
                }
            }
        }, name);
    }

    private static boolean contains(long[] values, long value) {
        for (int i = 0; i < values.length; i++) {
            if (values[i] == value) {
                return true;
            }
        }
        return false;
    }
}
