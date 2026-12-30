#!/bin/sh
# Print each Scheme library as C source: lisp/komodo/world.sld becomes the string array
# KM_LISP_WORLD, ended by nullptr. Each line is one C string, so no literal is longer than C allows.
# Usage: embed_lisp.sh <file.sld> ... > km_lisp.inc
set -eu
[ $# -gt 0 ] || {
    echo "Usage: embed_lisp.sh <file.sld> ... > km_lisp.inc" >&2
    exit 2
}
for file in "$@"; do
    name="$(basename "$file" .sld | tr 'a-z' 'A-Z')"
    echo "static const char* const KM_LISP_${name}[] = {"
    sed -e 's/[\\"]/\\&/g' -e 's/.*/"&\\n",/' "$file"
    echo "nullptr};"
done
