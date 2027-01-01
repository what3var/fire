import time
def main():
    t = time.perf_counter_ns()
    n = @N@; passes = @M@
    a = [0] * n
    total = 0
    for p in range(passes):
        for i in range(n):
            a[i] = i + p
        for i in range(n):
            total += a[i]
    t = time.perf_counter_ns() - t
    print(total); print("kernel_us=%d" % (t // 1000))
main()
