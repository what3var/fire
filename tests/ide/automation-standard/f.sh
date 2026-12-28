# forge with exactly these scripts allowed (the tests may run as root): sh f.sh <expected exit code> <command> <project | solution> [arguments]
want=$1; cmd=$2; file=$3; shift 3
hash=$("$FORGE" trust --show "$file" 2> /dev/null | head -1)
"$FORGE" "$cmd" "$file" --trust "$hash" "$@" 2>&1 < /dev/null
code=$?
echo "exit $code"
[ $code = $want ]
