<?php
$t = hrtime(true);
$n = @N@; $m = @M@;
$s = "Hello, World, again"; $total = 0;
for ($i = 0; $i < $n; $i++) { $total = $total + strpos($s, "o") + strlen(substr($s, 3, 4)) + strlen($s); }
$text = "";
for ($i = 0; $i < $m; $i++) { $text = $text . "ab"; }
$total += strlen($text);
$t = intdiv(hrtime(true) - $t, 1000);
echo $total, "\n", "kernel_us=", $t, "\n";
