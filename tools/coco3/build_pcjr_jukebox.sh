#!/bin/sh
# Build one PCjr music jukebox disk with an album for each game.
#
# Usage:
#   tools/coco3/build_pcjr_jukebox.sh OUT.DSK MM_DIR ZAK_DIR LOOM_DIR INDY_DIR MONKEY_LEC [MIN_SECONDS]
#
# OUT.DSK is the output jukebox disk. The remaining arguments point to the
# user's game files; no game data is copied into this repository.

set -eu

if [ "$#" -lt 6 ] || [ "$#" -gt 7 ]; then
    sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//' >&2
    exit 2
fi

out=$1
mm=$2
zak=$3
loom=$4
indy=$5
monkey=$6
min=${7:-30}

root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
python=${PYTHON:-python3}

mkdir -p "$(dirname -- "$out")"
make -C "$root" -f Makefile.coco3 pcjrjukebox
"$python" "$root/tools/coco3/pcjrjukebox.py" "$out" "$mm" "$zak" "$loom" "$indy" "$monkey" --min "$min"
