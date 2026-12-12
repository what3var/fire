import time
class Counter:
    def __init__(self):
        self.count = 0
        self.step = 2
    def inc(self):
        self.count = self.count + self.step
    def get(self):
        return self.count
def main():
    t = time.perf_counter_ns()
    n = @N@
    c = Counter()
    for i in range(n):
        c.inc()
    r = c.get()
    t = time.perf_counter_ns() - t
    print(r); print("kernel_us=%d" % (t // 1000))
main()
