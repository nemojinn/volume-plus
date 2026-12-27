#!/bin/sh
# build.sh <new .asi>: needs mingw-w64 (g++ 13 or later).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
x86_64-w64-mingw32-g++-posix -std=c++20 -O2 -Wall -Wextra -shared -static -s \
    -I"$here/sdk" -o "$1" "$here/src/volume_plus.cpp"
