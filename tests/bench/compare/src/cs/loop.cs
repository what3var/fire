using System; using System.Diagnostics;
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long n = @N@, s = 0;
        for (long i = 0; i < n; i++) { s += i % 7; }
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(s); Console.WriteLine("kernel_us=" + t);
    }
}
