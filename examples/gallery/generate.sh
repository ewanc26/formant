#!/bin/sh
# Regenerates examples/gallery/mouth-gallery.svg from mouth_gestures.txt.
# Needs a built library (build/libformant_core.a) and a C++20 compiler.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../..
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
c++ -std=c++20 -O2 -I"$root/include" "$here/tract_areas.cpp" \
    "$root/build/libformant_core.a" -o "$tmp/tract_areas"
"$tmp/tract_areas" "$here/mouth_gestures.txt" | python3 "$here/make_gallery.py" > "$here/mouth-gallery.svg"
echo "wrote $here/mouth-gallery.svg"
