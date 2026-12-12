import time
class Point:
    __slots__ = ("x", "y")
    def __init__(self, x, y):
        self.x = x
        self.y = y
def main():
    t = time.perf_counter_ns()
    n = @N@
    s = 0
    for i in range(n):
        p = Point(i, i + 1)
        s = s + p.x + p.y
    t = time.perf_counter_ns() - t
    print(s); print("kernel_us=%d" % (t // 1000))
main()
