t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@
s = 0
i = 0
while i < n
  s += i % 7
  i += 1
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts s
puts "kernel_us=#{t}"
