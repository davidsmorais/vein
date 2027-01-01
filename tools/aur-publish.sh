#!/usr/bin/env bash
# Publish (or update) the vein-bin package on the AUR.
#
# Usage: tools/aur-publish.sh [version] [tarball]
#   version   defaults to the version in package.blood
#   tarball   defaults to downloading omavein-<version>-linux-x86_64.tar.gz
#             from the GitHub release for that version
#
# An SSH key registered on your AUR account is necessary
# (https://aur.archlinux.org/account -> SSH Public Key). For example:
#   ssh -i ~/.ssh/id_ed25519 -T aur@aur.archlinux.org
# In GitHub Actions, the arch workflow calls this script with the
# AUR_SSH_PRIVATE_KEY secret and a tarball that the workflow built.
set -euo pipefail

cd "$(dirname "$0")/.."
VERSION="${1:-}"
if [ -z "$VERSION" ]; then
  VERSION="$(sed -n 's/.*version: *"\([^"]*\)".*/\1/p' package.blood | head -1)"
fi
VERSION="${VERSION#v}"
TARBALL="${2:-}"

if [ ! -f "$TARBALL" ]; then
  TARBALL="/tmp/omavein-$VERSION-linux-x86_64.tar.gz"
  echo "Download of $TARBALL from the $VERSION release in progress..."
  curl -fsSL -o "$TARBALL" \
    "https://github.com/davidsmorais/vein/releases/download/v$VERSION/omavein-$VERSION-linux-x86_64.tar.gz"
fi
SHA="$(sha256sum "$TARBALL" | cut -d' ' -f1)"

WORK="$(mktemp -d)"
echo "Clone of vein-bin from the AUR in progress..."
git clone "ssh://aur@aur.archlinux.org/vein-bin.git" "$WORK/vein-bin" 2>/dev/null \
  || { mkdir -p "$WORK/vein-bin"; git -C "$WORK/vein-bin" init -q; git -C "$WORK/vein-bin" remote add origin "ssh://aur@aur.archlinux.org/vein-bin.git"; }
cd "$WORK/vein-bin"

sed -e "s/^pkgver=.*/pkgver=$VERSION/" \
    -e 's|/download/${pkgver}/|/download/v${pkgver}/|' \
    -e "s/^sha256sums=.*/sha256sums=('$SHA')/" \
    "$OLDPWD/packaging/aur/PKGBUILD" > PKGBUILD
if [ "$(id -u)" != "0" ] && command -v makepkg >/dev/null; then
  makepkg --printsrcinfo > .SRCINFO
else
  # makepkg does not operate as root (CI containers). Generate the same file here.
  python3 - "$VERSION" "$SHA" <<'PYEOF'
import sys
version, sha = sys.argv[1], sys.argv[2]
lines = [
    "pkgbase = vein-bin",
    f"\tpkgdesc = Omavein — a blood-themed file explorer for Omarchy (binary release)",
    f"\tpkgver = {version}",
    "\tpkgrel = 1",
    "\turl = https://github.com/davidsmorais/vein",
    "\tarch = x86_64",
    "\tlicense = unknown",
    "\tprovides = omavein",
    "\tconflicts = omavein",
    "\tdepends = glibc",
    "\tdepends = wayland",
    "\tdepends = libxcb",
    "\tdepends = libxkbcommon",
    "\tdepends = harfbuzz",
    "\tdepends = freetype2",
    "\tdepends = fontconfig",
    "\tdepends = dbus",
    "\toptdepends = wl-clipboard: file clipboard",
    "\toptdepends = zenity: background picture picker",
    "\toptdepends = xdg-utils: opening files",
    "\tmakedepends = patchelf",
    f"\tsource = https://github.com/davidsmorais/vein/releases/download/v{version}/omavein-{version}-linux-x86_64.tar.gz",
    f"\tsha256sums = {sha}",
    "",
    "pkgname = vein-bin",
    "",
]
open(".SRCINFO", "w").write("\n".join(lines))
PYEOF
fi
grep -E "^(pkgver|sha256sums)" PKGBUILD

git add PKGBUILD .SRCINFO
if git diff --cached --quiet; then
  echo "The version of vein-bin in the AUR is already $VERSION."
  exit 0
fi
git commit -q -m "Update to $VERSION"
git push origin HEAD:master
echo "The AUR now contains vein-bin $VERSION."
