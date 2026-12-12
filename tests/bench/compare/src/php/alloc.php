<?php
class Point {
    public $x; public $y;
    function __construct($x, $y) { $this->x = $x; $this->y = $y; }
}
$t = hrtime(true);
$n = @N@; $s = 0;
for ($i = 0; $i < $n; $i++) { $p = new Point($i, $i + 1); $s = $s + $p->x + $p->y; }
$t = intdiv(hrtime(true) - $t, 1000);
echo $s, "\n", "kernel_us=", $t, "\n";
