t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@
add = ->(a, b) { a + b }
acc = 0
i = 0
while i < n
  acc = add.(acc, i)
  i += 1
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts acc
puts "kernel_us=#{t}"
