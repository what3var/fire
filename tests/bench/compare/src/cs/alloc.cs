using System; using System.Diagnostics;
sealed class Point { public long x, y; public Point(long x, long y) { this.x = x; this.y = y; } }
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long n = @N@, s = 0;
        for (long i = 0; i < n; i++) { var p = new Point(i, i + 1); s = s + p.x + p.y; }
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(s); Console.WriteLine("kernel_us=" + t);
    }
}
