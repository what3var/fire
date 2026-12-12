t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@; rounds = @M@
total = 0
rounds.times do
  l = []
  i = 0
  while i < n
    l << i
    i += 1
  end
  l.each { |v| total += v }
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts total
puts "kernel_us=#{t}"
