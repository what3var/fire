import time
def main():
    t = time.perf_counter_ns()
    n = @N@
    s = 0
    for i in range(n):
        s += i % 7
    t = time.perf_counter_ns() - t
    print(s); print("kernel_us=%d" % (t // 1000))
main()
