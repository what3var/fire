public class Array_ {
    public static void main(String[] args) {
        long t = System.nanoTime();
        int n = @N@; int passes = @M@;
        long[] a = new long[n];
        long total = 0;
        for (int p = 0; p < passes; p++) {
            for (int i = 0; i < n; i++) a[i] = i + p;
            for (int i = 0; i < n; i++) total += a[i];
        }
        t = (System.nanoTime() - t) / 1000;
        System.out.println(total); System.out.println("kernel_us=" + t);
    }
}
