#!/bin/sh
# Puts the Linux program in a folder with all the files that it uses, ready for a tarball or for its
# install.sh.
# Usage: tools/stage-linux.sh PROGRAM FOLDER [LIBWGPU_NATIVE]
set -eu

[ $# -ge 2 ] || { echo "usage: $0 PROGRAM FOLDER [LIBWGPU_NATIVE]" >&2; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)

rm -rf "$2"
install -Dm755 "$1" "$2/omavein"
install -Dm755 "$root/packaging/linux/install.sh" "$2/install.sh"
install -Dm644 "$root/packaging/omavein.desktop" "$2/share/applications/omavein.desktop"
install -Dm644 "$root/docs/logo.png" "$2/share/icons/hicolor/256x256/apps/omavein.png"
if [ $# -ge 3 ]; then install -Dm755 "$3" "$2/lib/libwgpu_native.so"; fi
