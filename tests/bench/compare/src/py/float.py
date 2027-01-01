import time
def main():
    t = time.perf_counter_ns()
    n = @N@
    x = 0.0
    for i in range(n):
        x = x + i * 0.5 - x / 3.0
    r = int(x * 1000.0)
    t = time.perf_counter_ns() - t
    print(r); print("kernel_us=%d" % (t // 1000))
main()
