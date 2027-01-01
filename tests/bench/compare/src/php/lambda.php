<?php
$t = hrtime(true);
$n = @N@;
$add = function ($a, $b) { return $a + $b; };
$acc = 0;
for ($i = 0; $i < $n; $i++) { $acc = $add($acc, $i); }
$t = intdiv(hrtime(true) - $t, 1000);
echo $acc, "\n", "kernel_us=", $t, "\n";
