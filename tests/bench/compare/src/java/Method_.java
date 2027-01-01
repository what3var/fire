public class Method_ {
    static final class Counter {
        long count = 0, step = 2;
        void inc() { count = count + step; }
        long get() { return count; }
    }
    public static void main(String[] args) {
        long t = System.nanoTime();
        long n = @N@; Counter c = new Counter();
        for (long i = 0; i < n; i++) c.inc();
        long r = c.get();
        t = (System.nanoTime() - t) / 1000;
        System.out.println(r); System.out.println("kernel_us=" + t);
    }
}
