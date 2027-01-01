#!/usr/bin/env bash
# Install Omavein on Linux (Omarchy/Arch): build it with Blood and put
# `omavein` on PATH plus a launcher entry, so it opens from the command line,
# the app launcher, and (optionally) "Open with" for folders.
#
# Usage:
#   ./tools/install.sh [--set-default] [--install-deps] [--skip-test]
#                      [PREFIX]          default: ~/.local
set -euo pipefail

cd "$(dirname "$0")/.."
PREFIX="${HOME}/.local"
SET_DEFAULT=0
INSTALL_DEPS=0
SKIP_TEST=0
for arg in "$@"; do
  case "$arg" in
    --set-default) SET_DEFAULT=1 ;;
    --install-deps) INSTALL_DEPS=1 ;;
    --skip-test) SKIP_TEST=1 ;;
    -*) echo "unknown option: $arg" >&2; exit 2 ;;
    *) PREFIX="$arg" ;;
  esac
done

# --- tools ---------------------------------------------------------------
BLOOD="$(command -v blood || echo "${HOME}/.blood/bin/blood")"
if [ ! -x "$BLOOD" ]; then
  echo "error: blood not found. Install Blood 0.0.29 first:" >&2
  echo "  https://github.com/anomalyco/blood/releases (Linux x86_64 archive into ~/.blood)" >&2
  exit 1
fi
command -v clang >/dev/null || { echo "error: clang 16+ not found (sudo pacman -S clang)" >&2; exit 1; }

# Runtime helpers the native layer shells out to (all standard on Omarchy).
missing=""
for tool in wl-copy wl-paste zenity xdg-open; do
  command -v "$tool" >/dev/null || missing="$missing $tool"
done
if [ -n "$missing" ]; then
  echo "warning: missing runtime tools:$missing" >&2
  if [ "$INSTALL_DEPS" = 1 ]; then
    sudo pacman -S --needed wl-clipboard zenity xdg-utils
  else
    echo "  install them with: sudo pacman -S wl-clipboard zenity xdg-utils   (or re-run with --install-deps)" >&2
  fi
fi

# --- wgpu-native (the Blood ui Linux renderer needs it in a system path) --
# Blood only accepts headers from a package root or a system include dir, and
# ui's manifest already searches /usr/local/include + /usr/local/lib, so the
# clean install target is /usr/local (or an AUR wgpu-native in /usr). Without
# sudo, build inside a user namespace that bind-mounts the same paths and
# bake an rpath to ~/.local/wgpu-native/lib into the binary instead.
WGPU_VERSION="v29.0.1.1"
WGPU_MODE="system"
ensure_wgpu() {
  if [ -f /usr/include/webgpu/webgpu.h ] || [ -f /usr/local/include/webgpu/webgpu.h ]; then
    return 0 # system install found, plain build works
  fi
  local prefix="$HOME/.local/wgpu-native"
  WGPU_MODE="namespace"
  if [ ! -f "$prefix/include/webgpu/webgpu.h" ]; then
    local arch="x86_64"
    [ "$(uname -m)" = "aarch64" ] && arch="aarch64"
    local zip="/tmp/wgpu-native-$WGPU_VERSION-$arch.zip"
    echo "Downloading wgpu-native $WGPU_VERSION (linux-$arch)..."
    curl -fsSL -o "$zip" "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSION/wgpu-linux-$arch-release.zip"
    rm -rf "$prefix" /tmp/wgpu-native-x && mkdir -p /tmp/wgpu-native-x
    python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$zip" /tmp/wgpu-native-x
    mkdir -p "$prefix"
    cp -r /tmp/wgpu-native-x/include /tmp/wgpu-native-x/lib "$prefix/"
  fi
  # Prefer a real system install when we can get one.
  if sudo -n true 2>/dev/null || [ -t 0 ]; then
    echo "Installing wgpu-native into /usr/local (sudo)..."
    if sudo install -Dm644 "$prefix/include/webgpu/webgpu.h" /usr/local/include/webgpu/webgpu.h &&
       sudo install -Dm644 "$prefix/include/webgpu/wgpu.h" /usr/local/include/webgpu/wgpu.h &&
       sudo install -Dm755 "$prefix/lib/libwgpu_native.so" /usr/local/lib/libwgpu_native.so; then
      WGPU_MODE="system"
      return 0
    fi
  fi
  if command -v unshare >/dev/null && unshare -rm true 2>/dev/null; then
    echo "No sudo: will build in a user namespace against $prefix" >&2
    return 0
  fi
  echo "error: wgpu-native is required. Either run with sudo available, or:" >&2
  echo "  sudo install -Dm644 $prefix/include/webgpu/*.h /usr/local/include/webgpu/" >&2
  echo "  sudo install -Dm755 $prefix/lib/libwgpu_native.so /usr/local/lib/" >&2
  echo "or install the AUR package: yay -S wgpu-native   (then re-run this script)" >&2
  exit 1
}
ensure_wgpu

build_app() {
  if [ "$WGPU_MODE" = "namespace" ]; then
    local prefix="$HOME/.local/wgpu-native"
    cat > build/omavein-cc <<CCEOF
#!/bin/sh
exec clang -Wl,-rpath,"$prefix/lib" "\$@"
CCEOF
    chmod +x build/omavein-cc
    BLOOD_BIN="$BLOOD" WGPU_PREFIX="$prefix" unshare -rm sh -c '
      mount -t tmpfs tmpfs /usr/local
      mkdir -p /usr/local/include/webgpu /usr/local/lib
      mount --bind "$WGPU_PREFIX/include/webgpu" /usr/local/include/webgpu
      touch /usr/local/lib/libwgpu_native.so
      mount --bind "$WGPU_PREFIX/lib/libwgpu_native.so" /usr/local/lib/libwgpu_native.so
      BLOOD_CC="$PWD/build/omavein-cc" "$BLOOD_BIN" build --release -o build/omavein
    '
  else
    "$BLOOD" build --release -o build/omavein
  fi
}

# --- build ---------------------------------------------------------------
"$BLOOD" pkg fetch
[ "$SKIP_TEST" = 1 ] || "$BLOOD" test
mkdir -p build
build_app

# --- install -------------------------------------------------------------
install -Dm755 build/omavein "$PREFIX/bin/omavein"
ln -sf omavein "$PREFIX/bin/vein" # alias, kept since 0.1
install -Dm644 docs/logo.png "$PREFIX/share/icons/hicolor/256x256/apps/omavein.png"
install -Dm644 packaging/omavein.desktop "$PREFIX/share/applications/omavein.desktop"
rm -f "$PREFIX/share/applications/vein.desktop" "$PREFIX/share/icons/hicolor/256x256/apps/vein.png"
command -v update-desktop-database >/dev/null && update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -f "$PREFIX/share/icons/hicolor" >/dev/null 2>&1 || true

if [ "$SET_DEFAULT" = 1 ]; then
  xdg-mime default omavein.desktop inode/directory
  command -v gio >/dev/null && gio mime inode/directory omavein.desktop || true
  echo "Omavein is now the default handler for folders (xdg-mime + gio)."
fi

case ":$PATH:" in
  *":$PREFIX/bin:"*) ;;
  *) echo "warning: $PREFIX/bin is not on your PATH; add it or use the full path." >&2 ;;
esac

echo "Installed: $PREFIX/bin/omavein (alias: vein)"
echo "Usage:     omavein [FOLDER...]   # e.g. omavein ~/Downloads, omavein . (here), omavein /tmp"
echo "           omavein --help"
[ "$SET_DEFAULT" = 1 ] || echo "Tip: --set-default makes Omavein the default file explorer for folders."
