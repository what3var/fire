class Point
  attr_reader :x, :y
  def initialize(x, y)
    @x = x
    @y = y
  end
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond)
n = @N@
s = 0
i = 0
while i < n
  p = Point.new(i, i + 1)
  s = s + p.x + p.y
  i += 1
end
t = Process.clock_gettime(Process::CLOCK_MONOTONIC, :microsecond) - t
puts s
puts "kernel_us=#{t}"
