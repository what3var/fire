<?php
$t = hrtime(true);
$n = @N@; $rounds = @M@; $total = 0;
for ($r = 0; $r < $rounds; $r++) {
    $l = [];
    for ($i = 0; $i < $n; $i++) { $l[] = $i; }
    foreach ($l as $v) { $total += $v; }
}
$t = intdiv(hrtime(true) - $t, 1000);
echo $total, "\n", "kernel_us=", $t, "\n";
