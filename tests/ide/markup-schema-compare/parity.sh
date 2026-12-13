#!/bin/sh
# parity.sh <forge> <repository root> <out folder>: the script generated from every .fxml of the repository (not the templates) with the old path (FIRE_FXML=legacy: the table, the old reader and generator) and with Bind and Emit on the derived schema (FIRE_FXML=derived) is the same; the arguments of `new X(...)` are not compared, nor the texts of the problems (Bind has its own: E8xxx with the column; a file that fails fails on both sides) (the files with `RelativeSource` and the files of the broken-binding tests with `Binding="..."` and those with `DataType` are left out: the old reader has none; the table writes `("", 0, 0)` where the code says `("")`); `path.SetData("...")` of the table is `path.Data = UI.Geometry.Parse("...")` (Data is a property of Path now)
set -e
forge=$1; root=$2; out=$3
export LC_ALL=C
mkdir -p "$out"
( cd "$root" && find . -name '*.fxml' -not -path '*/templates/*' -not -path '*/out/*' -not -path './.claude/*' -not -path '*/bin/*' -not -path '*/markup-bind/old.fxml' -not -path '*/declindex/src/Toolbar.fxml' -not -path '*/markup-root/*' -not -path '*/serve-markup-project/*' -not -path '*/markup-ui-project/*' -not -path '*/markup-package-classes/*' -not -path '*/markup/DataType*' -not -path '*/markup-members/*' -not -path '*/native/markup/Card4856.fxml' -not -path '*/markup-bind/package.fxml' -not -path '*/markup-bind/target.fxml' -not -path '*/markup-bind/target-ok.fxml' -not -path '*/ui/testing/MarkupToolbar.fxml' -not -path '*/ui/testing/MarkupBadge.fxml' -not -path '*/ui/testing/MarkupCard.fxml' -not -path '*/ui/testing/MarkupScoped.fxml' -not -path '*/ui/testing/MarkupSources.fxml' -not -path '*/native/markup/Sources4857.fxml' -not -path '*/native/markup/Ancestor4858.fxml' -not -path '*/markup-bind/sources-*.fxml' -not -path '*/markup-warnings/*' -not -path '*/native/markup/Lax4859.fxml' -not -path '*/native/markup/Strict*4860.fxml' -not -path '*/ui/testing/MarkupBroken*.fxml' -not -path '*/markup-datatype/*' -not -path '*/ui/testing/MarkupDataType*.fxml' -not -path '*/native/markup/DataType*.fxml' | sort | sed "s|^\./|$root/|" ) > "$out/list.txt"
test -s "$out/list.txt"
rm -rf "$out/legacy" "$out/derived" "$out/n-legacy" "$out/n-derived" "$out/legacy-src"
# the old reader knows no prefixes of elements and imports the packages of the elements by itself: it reads a copy without `namespace:p="UI.Docking"` and without the prefixes of those namespaces
# (docs/ROADMAP_FXML.md, decision P4.1: the markup binds the namespaces of the other packages, the new path needs them)
: > "$out/list-legacy.txt"
while read -r f; do
    rel=${f#"$root"/}
    mkdir -p "$out/legacy-src/$(dirname "$rel")"
    sed -E 's/ namespace:[A-Za-z0-9_]+="(UI\.(Docking|Code|Host)|Markdown)"//g; s/<(\/?)(dock|code|host|md):/<\1/g' "$f" > "$out/legacy-src/$rel"
    echo "$out/legacy-src/$rel" >> "$out/list-legacy.txt"
done < "$out/list.txt"
FIRE_FXML=legacy "$forge" markup --list "$out/list-legacy.txt" --out "$out/legacy" > /dev/null
FIRE_FXML=derived FIRE_MARKUP_SOURCES="$root/packages" "$forge" markup --list "$out/list.txt" --out "$out/derived" > /dev/null
for d in legacy derived; do
    mkdir -p "$out/n-$d"
    for f in "$out/$d"/*; do sed -E '/^[^ ]+\.fxml[:(]/d; /^#using (UI\.(Docking|Code|Host)|Markdown)$/d; s/(var e[0-9]+ = new [A-Za-z.]+)\(.*\)$/\1/; s/\.SetData\(("[^"]*")\)$/.Data = UI.Geometry.Parse(\1)/' "$f" > "$out/n-$d/$(basename "$f")"; done
done
test "$(ls "$out/n-legacy" | wc -l)" -ge 20
diff -r "$out/n-legacy" "$out/n-derived"
