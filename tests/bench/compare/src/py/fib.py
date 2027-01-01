import time, sys
sys.setrecursionlimit(10000)
def fib(n):
    if n < 2:
        return n
    return fib(n - 1) + fib(n - 2)
t = time.perf_counter_ns()
r = fib(@N@)
t = time.perf_counter_ns() - t
print(r); print("kernel_us=%d" % (t // 1000))
