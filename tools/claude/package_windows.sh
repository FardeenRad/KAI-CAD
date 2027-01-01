#!/usr/bin/env bash
# Collects KiCad and everything it needs into one folder that runs without MSYS2.
# Use: package_windows.sh <build folder> <output folder>
set -euo pipefail

build=$1
out=$2/KiCad-Claude
root=/ucrt64

rm -rf "$2"
mkdir -p "$2/stage"
DESTDIR="$(cygpath -m "$2/stage")" cmake --install "$build"

# The install prefix is a Windows path, so look for the folder that holds the program.
staged=$(dirname "$(dirname "$(find "$2/stage" -name kicad.exe | head -1)")")
mv "$staged" "$out"
rm -rf "$2/stage" "$out/share/kicad/demos"

for name in symbols footprints template; do
    mkdir -p "$out/share/kicad/$name"
    cp -rn "$root/share/kicad/$name/." "$out/share/kicad/$name/"
done

# Python, without the parts that only developers use
python_dir=$(basename "$(find $root/lib -maxdepth 1 -type d -name 'python3.*' | head -1)")
mkdir -p "$out/lib"
cp -r "$root/lib/$python_dir" "$out/lib/"
rm -rf "$out/lib/$python_dir"/{test,idlelib,ensurepip,tkinter}
find "$out/lib/$python_dir" -name __pycache__ -type d -prune -exec rm -rf {} +
cp $root/bin/python.exe $root/bin/pythonw.exe "$out/bin/"

# Files that the libraries read while they run
cp -r $root/lib/ngspice "$out/lib/"
mkdir -p "$out/etc" "$out/share"
for path in etc/ssl etc/pki etc/fonts share/ngspice; do
    if [ -e "$root/$path" ]; then cp -rL "$root/$path" "$out/$(dirname $path)/"; fi
done
cp $root/bin/libngspice*.dll "$out/bin/"
cp $root/bin/WebView2Loader.dll "$out/bin/" 2>/dev/null || true

# Libraries, until there is nothing new to add
while :; do
    added=0
    while read -r dll; do
        if [ ! -e "$out/bin/$(basename "$dll")" ]; then
            cp "$dll" "$out/bin/"
            added=1
        fi
    done < <(find "$out" \( -name '*.exe' -o -name '*.dll' -o -name '*.pyd' -o -name '*.kiface' \) -print0 \
             | PATH="$out/bin:$PATH" xargs -0 -n 40 ldd 2>/dev/null \
             | awk '$3 ~ /^\/ucrt64\/bin\// { print $3 }' | sort -u)
    [ $added = 1 ] || break
done

du -sh "$out"
