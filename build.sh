#!/bin/sh
# build.sh <new .asi>: needs mingw-w64 (g++ 13 or later).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
x86_64-w64-mingw32-g++-posix -std=c++20 -O2 -Wall -Wextra -shared -static -s \
    -I"$here/sdk" -I"$here/sdk/pad" -o "$1" "$here/src/volume_plus.cpp" \
    "$here/sdk/pad/input_pad.cpp" "$here/sdk/pad/sony_pad.cpp" -lsetupapi -lhid
