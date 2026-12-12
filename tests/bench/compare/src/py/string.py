import time
def main():
    t = time.perf_counter_ns()
    n = @N@; m = @M@
    s = "Hello, World, again"
    total = 0
    for i in range(n):
        total = total + s.find("o") + len(s[3:7]) + len(s)
    text = ""
    for i in range(m):
        text = text + "ab"
    total += len(text)
    t = time.perf_counter_ns() - t
    print(total); print("kernel_us=%d" % (t // 1000))
main()
