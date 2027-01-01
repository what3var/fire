#!/bin/sh
# The installer and the uninstaller of fire are the templates "Installer" and "Uninstaller" with a Product.fire, a build script, a license and pictures of their own. This copies everything else from
# templates/ again, after something was changed there; `sync-templates.sh --check` only says what differs (tests/ide/setup-fire runs it).
here=$(cd "$(dirname "$0")" && pwd)
templates=${TEMPLATES:-$here/../../templates}/Project
license=${LICENSE:-$here/../../LICENSE}
different=0

# copy <from> <to>
copy() {
    cmp -s "$1" "$2" && return
    if [ "$check" ]; then echo "differs: $2 (from $1)"; different=1; return; fi
    mkdir -p "$(dirname "$2")"
    cp "$1" "$2"
    echo "$2"
}

[ "$1" = --check ] && check=1
for pair in Installer:Setup Uninstaller:Uninstall; do
    from=$templates/${pair%:*}
    to=$here/${pair#*:}
    for file in $(cd "$from" && find . -type f ! -name '*.fireproj' ! -name Product.fire ! -name license.txt ! -name template.json ! -path ./icon.png ! -path './images/*' ! -path './automation/*' ! -path './testing/*' | sort); do
        # (forge puts the name of the project in place of $name$)
        sed "s/\\\$name\\\$/${pair#*:}/g" "$from/$file" > "$here/.sync"
        copy "$here/.sync" "$to/${file#./}"
    done
done
rm -f "$here/.sync"
copy "$license" "$here/Setup/license.txt"
exit $different
