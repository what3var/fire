public class Float_ {
    public static void main(String[] a) {
        long t = System.nanoTime();
        long n = @N@; double x = 0.0;
        for (long i = 0; i < n; i++) { x = x + i * 0.5 - x / 3.0; }
        long r = (long) (x * 1000.0);
        t = (System.nanoTime() - t) / 1000;
        System.out.println(r); System.out.println("kernel_us=" + t);
    }
}
