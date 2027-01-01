#!/bin/sh
# Wraps the macOS program into an installer: the app in /Applications, and the folder of its `vein`
# command in the PATH of every new terminal.
# Usage: tools/build-pkg.sh PROGRAM DESTINATION_FOLDER
set -eu

[ $# -eq 2 ] || { echo "usage: $0 PROGRAM DESTINATION_FOLDER" >&2; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/^ *version: "\(.*\)"$/\1/p' "$root/package.blood")
architecture=$(lipo -archs "$1" | tr ' ' ',')
package="$2/VeinExplorer-$version-macos-$(lipo -archs "$1" | tr ' ' '-').pkg"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

mkdir -p "$work/files/Applications" "$work/files/private/etc/paths.d"
"$root/tools/build-app.sh" "$1" "$work/files/Applications" > /dev/null
# Not in /usr/local/bin: the installer would take that folder from Homebrew, which owns it on some Macs.
echo "/Applications/VeinExplorer.app/Contents/Resources/bin" > "$work/files/private/etc/paths.d/VeinExplorer"

# Without this, the installer would write over another copy of the app wherever it finds one.
pkgbuild --analyze --root "$work/files" "$work/parts.plist" > /dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$work/parts.plist"

pkgbuild --root "$work/files" --component-plist "$work/parts.plist" --identifier dev.vein.explorer \
  --version "${version%%-*}" --install-location / --ownership recommended "$work/vein.pkg" > /dev/null
sed -e "s/@VERSION@/${version%%-*}/" -e "s/@ARCHITECTURE@/$architecture/" "$root/packaging/macos/distribution.xml" > "$work/distribution.xml"
productbuild --distribution "$work/distribution.xml" --package-path "$work" "$package" > /dev/null
echo "$package"
