class Counter
  def initialize
    @count = 0
    @step = 2
  end
  def inc
    @count = @count + @step
  end
  def get
    @count
  end
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@
c = Counter.new
i = 0
while i < n
  c.inc
  i += 1
end
r = c.get
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts r
puts "kernel_us=#{t}"
