import time
def main():
    t = time.perf_counter_ns()
    n = @N@
    add = lambda a, b: a + b
    acc = 0
    for i in range(n):
        acc = add(acc, i)
    t = time.perf_counter_ns() - t
    print(acc); print("kernel_us=%d" % (t // 1000))
main()
