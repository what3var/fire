t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@; passes = @M@
a = Array.new(n, 0)
total = 0
p = 0
while p < passes
  i = 0
  while i < n
    a[i] = i + p
    i += 1
  end
  i = 0
  while i < n
    total += a[i]
    i += 1
  end
  p += 1
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts total
puts "kernel_us=#{t}"
