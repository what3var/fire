<?php
function fib($n) { return $n < 2 ? $n : fib($n - 1) + fib($n - 2); }
$t = hrtime(true);
$r = fib(@N@);
$t = intdiv(hrtime(true) - $t, 1000);
echo $r, "\n", "kernel_us=", $t, "\n";
