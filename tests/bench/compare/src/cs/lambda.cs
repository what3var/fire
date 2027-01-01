using System; using System.Diagnostics;
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long n = @N@;
        Func<long, long, long> add = (a, b) => a + b;
        long acc = 0;
        for (long i = 0; i < n; i++) acc = add(acc, i);
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(acc); Console.WriteLine("kernel_us=" + t);
    }
}
