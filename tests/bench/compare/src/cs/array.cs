using System; using System.Diagnostics;
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        int n = @N@, passes = @M@;
        long[] a = new long[n]; long total = 0;
        for (int p = 0; p < passes; p++) {
            for (int i = 0; i < n; i++) a[i] = i + p;
            for (int i = 0; i < n; i++) total += a[i];
        }
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(total); Console.WriteLine("kernel_us=" + t);
    }
}
