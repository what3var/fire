public class Alloc_ {
    static final class Point { final long x, y; Point(long x, long y) { this.x = x; this.y = y; } }
    public static void main(String[] args) {
        long t = System.nanoTime();
        long n = @N@, s = 0;
        for (long i = 0; i < n; i++) { Point p = new Point(i, i + 1); s = s + p.x + p.y; }
        t = (System.nanoTime() - t) / 1000;
        System.out.println(s); System.out.println("kernel_us=" + t);
    }
}
