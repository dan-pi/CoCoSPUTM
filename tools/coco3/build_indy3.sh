#!/bin/sh
# SPUTM-CoCo - Indiana Jones and the Last Crusade's disks, with Darasco's
# Roland MT-32 music if you give his CD32 port.
#
#   tools/coco3/build_indy3.sh EGADIR [CD32] [make options]
#
# EGADIR  the DOS EGA game's files (00.LFL, 01.LFL ... 98.LFL, 99.LFL)
# CD32    optional: Indy_Last_crusade_CD32.lha as downloaded (needs the lha
#         command: sudo apt install lhasa), or the indy_cd32.iso in it, or a
#         directory with its monkey2.000 and monkey2.001
#
# The disks go to build/indy3/m5/indy3 (BUILD=dir to change build/indy3).
# Your own files are only read. The music is the game's data: for your own
# use, not to share.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
set -e
usage() { sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }
[ $# -ge 1 ] && [ -d "$1" ] || usage
game=$(cd "$1" && pwd)
shift
music=
if [ $# -ge 1 ]; then
  case $1 in
    *=*) ;;
    *) [ -e "$1" ] || { echo "$1: no such file or directory" >&2; exit 1; }
       music=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
       shift ;;
  esac
fi
cd "$(dirname "$0")/../.."
build=build/indy3
for option; do
  case $option in BUILD=*) build=${option#BUILD=} ;; esac
done
files=$build/files
rm -rf "$files"
mkdir -p "$files"
find "$game" -maxdepth 1 -type f -iname '[0-9][0-9].lfl' -exec cp {} "$files" \;
[ -n "$(find "$files" -iname 00.lfl)" ] || { echo "$game has no 00.LFL" >&2; exit 1; }
if [ -n "$music" ]; then
  find "$files" -iname 88.lfl -exec rm {} \;
  python3 tools/coco3/mkindymt32.py "$music" "$files" "$build/mt32"
  cp "$build/mt32/88.LFL" "$files"
fi
make -f Makefile.coco3 m5lfldisks GAME=indy3 BUILD="$build" V3_GAMEDIR="$files" "$@"
echo
echo "The disks are in $build/m5/indy3: boot lfl-boot.dsk with DOS."
if [ -n "$music" ]; then
  echo "They have Darasco's MT-32 music, played when a MIDI cartridge is found."
fi
