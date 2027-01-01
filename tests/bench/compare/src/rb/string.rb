t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@; m = @M@
s = "Hello, World, again"
total = 0
i = 0
while i < n
  total = total + s.index("o") + s[3, 4].length + s.length
  i += 1
end
text = ""
i = 0
while i < m
  text = text + "ab"
  i += 1
end
total += text.length
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts total
puts "kernel_us=#{t}"
