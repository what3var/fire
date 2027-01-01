#!/bin/sh
# counts.sh <scan.awk output> <declindex --counts output>: the classes, the public fields and the public lambdas of the independent scanner (scan.awk) and of the index are the same numbers
c=$(grep -c '^C ' "$1"); p=$(grep -c '^P ' "$1"); e=$(grep -c '^E ' "$1")
ic=$(sed -n 's/^classes //p' "$2"); ip=$(sed -n 's/^scan-fields //p' "$2"); ie=$(sed -n 's/^scan-lambdas //p' "$2")
echo "scan.awk: $c classes, $p public fields, $e public lambdas"
echo "declindex: $ic classes, $ip public fields, $ie public lambdas"
[ "$c" = "$ic" ] && [ "$p" = "$ip" ] && [ "$e" = "$ie" ]
