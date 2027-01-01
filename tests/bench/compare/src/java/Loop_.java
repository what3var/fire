public class Loop_ {
    public static void main(String[] a) {
        long t = System.nanoTime();
        long n = @N@, s = 0;
        for (long i = 0; i < n; i++) { s += i % 7; }
        t = (System.nanoTime() - t) / 1000;
        System.out.println(s); System.out.println("kernel_us=" + t);
    }
}
