// A class initialiser that has to wait for a lock owned by another thread
// must park the initialising thread and be resumed when that thread releases
// it.  <clinit> used to run on a nested executor whose coroutine binding was
// deliberately cleared: Object.wait() then returned without suspending and
// the lock() loop retried forever at 100% CPU while still holding the lock's
// monitor, so the owner could never enter unlock() and the VM hung.
import java.util.concurrent.locks.ReentrantLock;

public class ClinitWaitChecks {
    static final ReentrantLock LOCK = new ReentrantLock();
    static volatile boolean HOLDER_LOCKED;
    static volatile boolean HOLDER_UNLOCKED;

    static class Holder {
        static int VALUE;
        static {
            LOCK.lock();
            try {
                VALUE = 42;
            } finally {
                LOCK.unlock();
            }
        }
    }

    public static void main(String[] args) throws Exception {
        Thread holder = new Thread(new Runnable() {
            public void run() {
                LOCK.lock();
                try {
                    HOLDER_LOCKED = true;
                    try { Thread.sleep(1000); } catch (InterruptedException ignored) { }
                } finally {
                    LOCK.unlock();
                    HOLDER_UNLOCKED = true;
                }
            }
        });
        holder.start();
        while (!HOLDER_LOCKED) {
            Thread.sleep(10);
        }
        int failures = 0;
        int value = Holder.VALUE;
        if (value != 42) {
            System.out.println("unexpected VALUE=" + value);
            failures++;
        }
        holder.join(30000);
        if (!HOLDER_UNLOCKED || holder.isAlive()) {
            System.out.println("holder did not release the lock");
            failures++;
        }
        System.out.println("clinit wait checks=2 failures=" + failures);
        if (failures != 0) {
            System.exit(1);
        }
        System.out.println("clinit wait: ok");
    }
}