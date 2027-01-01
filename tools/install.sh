#!/usr/bin/env bash
# Install Omavein on Linux (Omarchy/Arch). The script builds it with Blood, and puts
# `omavein` on PATH and an entry in the app launcher. Thus, the user can open it from the
# command line,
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
  echo "error: cannot find blood. Install Blood 0.0.30 first:" >&2
  echo "  https://github.com/anomalyco/blood/releases (Linux x86_64 archive, extract it to ~/.blood)" >&2
  exit 1
fi
command -v clang >/dev/null || { echo "error: cannot find clang 16 or newer. Install it (sudo pacman -S clang)" >&2; exit 1; }

# The programs that the native layer runs (all are standard on Omarchy).
missing=""
for tool in wl-copy wl-paste zenity xdg-open; do
  command -v "$tool" >/dev/null || missing="$missing $tool"
done
if [ -n "$missing" ]; then
  echo "warning: these tools are not installed:$missing" >&2
  if [ "$INSTALL_DEPS" = 1 ]; then
    sudo pacman -S --needed wl-clipboard zenity xdg-utils
  else
    echo "  to install them: sudo pacman -S wl-clipboard zenity xdg-utils   (or run this script again with --install-deps)" >&2
  fi
fi

# --- wgpu-native (the Blood ui Linux renderer needs it in a system path) --
# Blood accepts headers only from a package root or a system include folder. The ui
# manifest already searches /usr/local/include + /usr/local/lib. Thus, the
# clean install target is /usr/local (or an AUR wgpu-native in /usr). Without
# sudo, build in a user namespace that bind-mounts the same paths, and
# write an rpath to ~/.local/wgpu-native/lib into the binary.
WGPU_VERSION="v29.0.1.1"
WGPU_MODE="system"
ensure_wgpu() {
  if [ -f /usr/include/webgpu/webgpu.h ] || [ -f /usr/local/include/webgpu/webgpu.h ]; then
    return 0 # The system has the library. Thus, a plain build works.
  fi
  local prefix="$HOME/.local/wgpu-native"
  WGPU_MODE="namespace"
  if [ ! -f "$prefix/include/webgpu/webgpu.h" ]; then
    local arch="x86_64"
    [ "$(uname -m)" = "aarch64" ] && arch="aarch64"
    local zip="/tmp/wgpu-native-$WGPU_VERSION-$arch.zip"
    echo "Download of wgpu-native $WGPU_VERSION (linux-$arch) in progress..."
    curl -fsSL -o "$zip" "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSION/wgpu-linux-$arch-release.zip"
    rm -rf "$prefix" /tmp/wgpu-native-x && mkdir -p /tmp/wgpu-native-x
    python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$zip" /tmp/wgpu-native-x
    mkdir -p "$prefix"
    cp -r /tmp/wgpu-native-x/include /tmp/wgpu-native-x/lib "$prefix/"
  fi
  # Use a real system install if it is possible.
  if sudo -n true 2>/dev/null || [ -t 0 ]; then
    echo "Installation of wgpu-native to /usr/local (sudo) in progress..."
    if sudo install -Dm644 "$prefix/include/webgpu/webgpu.h" /usr/local/include/webgpu/webgpu.h &&
       sudo install -Dm644 "$prefix/include/webgpu/wgpu.h" /usr/local/include/webgpu/wgpu.h &&
       sudo install -Dm755 "$prefix/lib/libwgpu_native.so" /usr/local/lib/libwgpu_native.so; then
      WGPU_MODE="system"
      return 0
    fi
  fi
  if command -v unshare >/dev/null && unshare -rm true 2>/dev/null; then
    echo "sudo is not available. The build uses a user namespace and $prefix" >&2
    return 0
  fi
  echo "error: wgpu-native is necessary. Run this script with sudo available, or use these commands:" >&2
  echo "  sudo install -Dm644 $prefix/include/webgpu/*.h /usr/local/include/webgpu/" >&2
  echo "  sudo install -Dm755 $prefix/lib/libwgpu_native.so /usr/local/lib/" >&2
  echo "or install the AUR package: yay -S wgpu-native   (then run this script again)" >&2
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
./tools/stage-linux.sh build/omavein build/linux
[ "$SET_DEFAULT" = 1 ] && set -- --set-default "$PREFIX" || set -- "$PREFIX"
./build/linux/install.sh "$@"
