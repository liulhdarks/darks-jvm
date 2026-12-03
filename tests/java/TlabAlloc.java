// Allocation-heavy multithreaded workload for the TLAB accounting: four
// workers allocate short-lived node chains, so registrations cross batches and
// (with a small threshold) several collections.
public class TlabAlloc {
    static final int THREADS = 4;
    static final int ROUNDS = 50000;

    static class Node {
        long value;
        Object payload;
        Node next;
    }

    static class Worker implements Runnable {
        final int id;
        long sum;

        Worker(int id) {
            this.id = id;
        }

        public void run() {
            Node head = null;
            long s = 0;
            for (int i = 0; i < ROUNDS; i++) {
                Node n = new Node();
                n.value = i + id;
                n.payload = new byte[8];
                n.next = head;
                head = n;
                if ((i & 63) == 0) {
                    head = null;
                }
                s += n.value;
            }
            sum = s;
        }
    }

    public static void main(String[] args) throws Exception {
        Worker[] workers = new Worker[THREADS];
        Thread[] threads = new Thread[THREADS];
        for (int i = 0; i < THREADS; i++) {
            workers[i] = new Worker(i);
            threads[i] = new Thread(workers[i]);
            threads[i].start();
        }
        long total = 0;
        for (int i = 0; i < THREADS; i++) {
            threads[i].join();
            total += workers[i].sum;
        }
        System.out.println("tlab sum=" + total);
        System.out.println("tlab alloc: ok");
    }
}
