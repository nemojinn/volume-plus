#!/bin/sh
# package.sh <built mod>: makes the two zips in dist/. Needs zip.
# The one for VISE Manager has no installer in it, since the manager turns away
# archives with .cmd or .ps1 files.
set -eu
root=$(cd "$(dirname "$0")" && pwd)
version=1.0.2
work=$(mktemp -d)
trap 'rm -r "$work"' EXIT
crlf() { sed 's/\r*$/\r/' "$1" > "$2"; }
mkdir -p "$work/plugins" "$work/installer" "$root/dist"
cp "$1" "$work/plugins/VolumePlus.asi"

crlf "$root/README.txt" "$work/README.txt"
crlf "$root/credits.txt" "$work/credits.txt"
crlf "$root/LICENSE" "$work/LICENSE.txt"
crlf "$root/installer/install.ps1" "$work/installer/install.ps1"
crlf "$root/installer/Install.cmd" "$work/Install.cmd"
crlf "$root/installer/Uninstall.cmd" "$work/Uninstall.cmd"
cd "$work"
rm -f "$root/dist/VolumePlus-$version.zip" "$root/dist/VolumePlus-$version-vise-manager.zip"
zip -qrX "$root/dist/VolumePlus-$version.zip" .
zip -qrX "$root/dist/VolumePlus-$version-vise-manager.zip" plugins README.txt credits.txt LICENSE.txt
