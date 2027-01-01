using System; using System.Diagnostics;
using System.Collections.Generic;
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        int n = @N@, rounds = @M@; long total = 0;
        for (int r = 0; r < rounds; r++) {
            var l = new List<long>();
            for (long i = 0; i < n; i++) l.Add(i);
            foreach (var v in l) total += v;
        }
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(total); Console.WriteLine("kernel_us=" + t);
    }
}
