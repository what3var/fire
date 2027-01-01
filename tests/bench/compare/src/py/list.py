import time
def main():
    t = time.perf_counter_ns()
    n = @N@; rounds = @M@
    total = 0
    for r in range(rounds):
        l = []
        for i in range(n):
            l.append(i)
        for v in l:
            total += v
    t = time.perf_counter_ns() - t
    print(total); print("kernel_us=%d" % (t // 1000))
main()
