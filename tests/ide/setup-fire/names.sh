# The names at the top of out\spark, as build.bat makes it (without ".exe" and without `packages`, which stays): sh names.sh <forge> <repository>
out=$(mktemp -d)
{
    # native/, Source/, Templates/, ...: what package-dist lists
    FIRE_NATIVE_ROOT=$2/native FIRE_TABLES=$2/native/tables "$1" package-dist "$out/none" --packages "$2/packages" --dry-run | sed -n 's|^  \([A-Za-z]*\)/.*|\1|p'
    for vm in fire fire-f32 fire-i16 fire-i16-f32 fire-i32 fire-i32-f32; do echo $vm; echo $vm.exe.key; done
    for library in fireforge firevm; do echo $library.dll; echo $library.dll.key; done
    # what build.bat copies and builds itself
    sed 's/%OUT%\\/\n&/g' "$2/build.bat" | sed -n 's/^%OUT%\\\([A-Za-z]*\).*/\1/p'
} | grep -v '^packages$' | LC_ALL=C sort -u
rmdir "$out"
