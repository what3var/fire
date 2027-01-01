using System; using System.Diagnostics;
static class P {
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long n = @N@; int m = @M@;
        string s = "Hello, World, again"; long total = 0;
        for (long i = 0; i < n; i++) { total = total + s.IndexOf("o", StringComparison.Ordinal) + s.Substring(3, 4).Length + s.Length; }
        string text = "";
        for (int i = 0; i < m; i++) text = text + "ab";
        total += text.Length;
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(total); Console.WriteLine("kernel_us=" + t);
    }
}
