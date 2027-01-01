<?php
class Counter {
    public $count = 0; public $step = 2;
    function inc() { $this->count = $this->count + $this->step; }
    function get() { return $this->count; }
}
$t = hrtime(true);
$n = @N@; $c = new Counter();
for ($i = 0; $i < $n; $i++) { $c->inc(); }
$r = $c->get();
$t = intdiv(hrtime(true) - $t, 1000);
echo $r, "\n", "kernel_us=", $t, "\n";
