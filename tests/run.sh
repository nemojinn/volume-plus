#!/bin/sh
# run.sh <VolumePlus.asi>: checks the rules, then plays the finished mod against a
# stand-in for VISE and the game. Needs g++, mingw-w64 and Wine.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -r "$work"' EXIT
g++ -std=c++20 -Wall -Wextra -o "$work/rules" "$here/rules.cpp"
"$work/rules"
x86_64-w64-mingw32-g++-posix -std=c++20 -O1 -static -I"$here/../sdk" -o "$work/fakegame.exe" "$here/fakegame.cpp"
x86_64-w64-mingw32-gcc -shared -o "$work/vise_core.dll" "$here/fakecore.c"
x86_64-w64-mingw32-gcc -shared -o "$work/SDL3.dll" "$here/fakesdl.c"
cp "$1" "$work/VolumePlus.asi"
wine=$(command -v wine64 || command -v wine || echo /usr/lib/wine/wine64)
WINEPREFIX="${WINEPREFIX:-$work/prefix}" WINEDEBUG=-all "$wine" "$work/fakegame.exe" "Z:$work/VolumePlus.asi"
