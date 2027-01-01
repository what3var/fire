public class Fib_ {
    static long fib(long n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
    public static void main(String[] a) {
        long t = System.nanoTime();
        long r = fib(@N@);
        t = (System.nanoTime() - t) / 1000;
        System.out.println(r); System.out.println("kernel_us=" + t);
    }
}
