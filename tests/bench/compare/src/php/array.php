<?php
$t = hrtime(true);
$n = @N@; $passes = @M@;
$a = array_fill(0, $n, 0);
$total = 0;
for ($p = 0; $p < $passes; $p++) {
    for ($i = 0; $i < $n; $i++) { $a[$i] = $i + $p; }
    for ($i = 0; $i < $n; $i++) { $total += $a[$i]; }
}
$t = intdiv(hrtime(true) - $t, 1000);
echo $total, "\n", "kernel_us=", $t, "\n";
