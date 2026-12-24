#!/bin/sh
# dos/package.sh BUILD_DIR OUTPUT_DIR: collect the DOS release with 8.3 names
set -e
src=$(cd "$(dirname "$0")/.." && pwd); out=$2
mkdir -p "$out/SONGS"
"${STRIP:-i586-pc-msdosdjgpp-strip}" -o "$out/UZETRACK.EXE" "$1/uzetrack.exe"
cp "$src/dos/CWSDPMI.EXE" "$src/dos/CWSDPMI.DOC" "$src/dos/README.TXT" "$out/"
sed 's/$/\r/' "$src/LICENSE" > "$out/LICENSE.TXT"
cp "$src/songs/PATCHES.INC" "$out/PATCHES.INC"
cp "$src/songs/PATCHES.INC" "$src/songs/ORBIT.UZT" "$src/songs/ORBIT.MID" "$src/songs/ORBIT.INC" "$out/SONGS/"
cp "$src/songs/Arkanoid.uzt" "$out/SONGS/ARKANOID.UZT"
cp "$src/songs/Clockwork_Orange_Theme.uzt" "$out/SONGS/CLOCKWRK.UZT"
cp "$src/songs/Delta.uzt" "$out/SONGS/DELTA.UZT"
cp "$src/songs/Ghouls-8.uzt" "$out/SONGS/GHOULS-8.UZT"
cp "$src/songs/Model.uzt" "$out/SONGS/MODEL.UZT"
cp "$src/songs/Telstar.uzt" "$out/SONGS/TELSTAR.UZT"
