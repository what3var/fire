using System; using System.Diagnostics;
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long n = @N@; double x = 0.0;
        for (long i = 0; i < n; i++) { x = x + i * 0.5 - x / 3.0; }
        long r = (long)(x * 1000.0);
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(r); Console.WriteLine("kernel_us=" + t);
    }
}
