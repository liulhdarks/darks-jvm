// Long-run multi-carrier smoke test: without DARKS_JVM_MP the scheduler now
// starts one carrier per usable CPU.  Four contended workers plus a timed
// main loop keep several carriers dispatching for over a second, so a lost
// wakeup or a ready-queue starvation shows up as a timeout instead of hiding
// in short tests.
public class MtLongRun
{
    private static final Object lock = new Object();
    private static volatile boolean stop;
    private static long counter;

    private static final class Worker extends Thread
    {
        long local;

        public void run()
        {
            while (!stop)
            {
                for (int i = 0; i < 200; i++)
                {
                    synchronized (lock)
                    {
                        counter++;
                    }
                    local++;
                    if ((i & 31) == 0)
                    {
                        Thread.yield();
                    }
                }
                try
                {
                    Thread.sleep(1);
                }
                catch (InterruptedException e)
                {
                    return;
                }
            }
        }
    }

    public static void main(String[] args) throws Exception
    {
        Worker[] workers = new Worker[4];
        for (int i = 0; i < workers.length; i++)
        {
            workers[i] = new Worker();
            workers[i].start();
        }
        long deadline = System.currentTimeMillis() + 1200;
        while (System.currentTimeMillis() < deadline)
        {
            Thread.sleep(15);
        }
        stop = true;
        long local = 0;
        for (int i = 0; i < workers.length; i++)
        {
            workers[i].join();
            local += workers[i].local;
        }
        long total;
        synchronized (lock)
        {
            total = counter;
        }
        if (total <= 0 || local <= 0)
        {
            System.out.println("mt-long-run failed: counter=" + total +
                " local=" + local);
            return;
        }
        System.out.println("mt-long-run ok counter=" + total +
            " local=" + local);
    }
}
