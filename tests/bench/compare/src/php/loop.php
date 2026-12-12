<?php
$t = hrtime(true);
$n = @N@; $s = 0;
for ($i = 0; $i < $n; $i++) { $s += $i % 7; }
$t = intdiv(hrtime(true) - $t, 1000);
echo $s, "\n", "kernel_us=", $t, "\n";
