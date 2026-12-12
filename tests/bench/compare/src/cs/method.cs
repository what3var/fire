using System; using System.Diagnostics;
sealed class Counter {
    long count = 0, step = 2;
    public void Inc() { count = count + step; }
    public long Get() => count;
}
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long n = @N@; var c = new Counter();
        for (long i = 0; i < n; i++) c.Inc();
        long r = c.Get();
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(r); Console.WriteLine("kernel_us=" + t);
    }
}
