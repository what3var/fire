<?php
$t = hrtime(true);
$n = @N@; $x = 0.0;
for ($i = 0; $i < $n; $i++) { $x = $x + $i * 0.5 - $x / 3.0; }
$r = (int)($x * 1000.0);
$t = intdiv(hrtime(true) - $t, 1000);
echo $r, "\n", "kernel_us=", $t, "\n";
