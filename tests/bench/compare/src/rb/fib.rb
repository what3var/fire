def fib(n)
  return n if n < 2
  fib(n - 1) + fib(n - 2)
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
r = fib(@N@)
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts r
puts "kernel_us=#{t}"
