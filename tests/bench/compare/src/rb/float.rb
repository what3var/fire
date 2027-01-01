t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@
x = 0.0
i = 0
while i < n
  x = x + i * 0.5 - x / 3.0
  i += 1
end
r = (x * 1000.0).to_i
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts r
puts "kernel_us=#{t}"
