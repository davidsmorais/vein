#!/bin/sh
# Wraps the macOS program into VeinExplorer.app.
# Usage: tools/build-app.sh PROGRAM DESTINATION_FOLDER
set -eu

[ $# -eq 2 ] || { echo "usage: $0 PROGRAM DESTINATION_FOLDER" >&2; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/^ *version: "\(.*\)"$/\1/p' "$root/package.blood")
app="$2/VeinExplorer.app"
icons=$(mktemp -d)
trap 'rm -rf "$icons"' EXIT

mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$icons/vein.iconset"
install -m 755 "$1" "$app/Contents/MacOS/VeinExplorer"
# The `vein` command travels inside. The installer puts its folder on the PATH, see build-pkg.sh.
mkdir -p "$app/Contents/Resources/bin"
install -m 755 "$root/packaging/macos/vein" "$app/Contents/Resources/bin/vein"
# macOS only accepts numbers as the version, so what comes after the dash is left out.
sed "s/@VERSION@/${version%%-*}/" "$root/packaging/macos/Info.plist" > "$app/Contents/Info.plist"

for side in 16 32 128 256 512; do
  sips -z "$side" "$side" "$root/docs/logo.png" --out "$icons/vein.iconset/icon_${side}x${side}.png" > /dev/null
  sips -z $((side * 2)) $((side * 2)) "$root/docs/logo.png" --out "$icons/vein.iconset/icon_${side}x${side}@2x.png" > /dev/null
done
iconutil -c icns "$icons/vein.iconset" -o "$app/Contents/Resources/vein.icns"

# Signed without an identity: enough for this Mac, others ask before the first start.
codesign --force --sign - "$app"
echo "$app"
