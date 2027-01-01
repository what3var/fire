using System; using System.Diagnostics;
static class P {
    static long Fib(long n) => n < 2 ? n : Fib(n - 1) + Fib(n - 2);
    static void Main() {
        long t = Stopwatch.GetTimestamp();
        long r = Fib(@N@);
        t = (Stopwatch.GetTimestamp() - t) * 1000000 / Stopwatch.Frequency;
        Console.WriteLine(r); Console.WriteLine("kernel_us=" + t);
    }
}
