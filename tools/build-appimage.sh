#!/usr/bin/env bash
# Package a built `omavein` binary as an AppImage.
#
# Usage: tools/build-appimage.sh [path-to-omavein] [output.AppImage]
# The binary must be built to find libwgpu_native.so next to it
# (rpath $ORIGIN/../lib — see .github/workflows/arch.yml and install.sh).
# Only libwgpu_native is bundled; the rest (wayland, xcb, xkbcommon,
# harfbuzz, freetype, fontconfig, dbus) are expected from the host,
# which an Omarchy/Arch system provides.
set -euo pipefail

cd "$(dirname "$0")/.."
BIN="${1:-build/omavein}"
OUT="${2:-build/Omavein-x86_64.AppImage}"
ARCH="${ARCH:-x86_64}"

WGPU_LIB="${WGPU_LIB:-}"
for cand in /usr/local/lib/libwgpu_native.so "$HOME/.local/wgpu-native/lib/libwgpu_native.so"; do
  if [ -z "$WGPU_LIB" ] && [ -f "$cand" ]; then WGPU_LIB="$cand"; fi
done
[ -n "$WGPU_LIB" ] && [ -f "$WGPU_LIB" ] || { echo "error: libwgpu_native.so not found (set WGPU_LIB)" >&2; exit 1; }
[ -x "$BIN" ] || { echo "error: binary not found or not executable: $BIN" >&2; exit 1; }

WORK="$(mktemp -d)"
APPDIR="$WORK/Omavein.AppDir"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" \
         "$APPDIR/usr/share/applications" \
         "$APPDIR/usr/share/icons/hicolor/256x256/apps"

install -Dm755 "$BIN" "$APPDIR/usr/bin/omavein"
ln -s omavein "$APPDIR/usr/bin/vein"
install -Dm755 "$WGPU_LIB" "$APPDIR/usr/lib/libwgpu_native.so"
install -Dm644 packaging/omavein.desktop "$APPDIR/usr/share/applications/omavein.desktop"
install -Dm644 packaging/omavein.desktop "$APPDIR/omavein.desktop"
install -Dm644 docs/logo.png "$APPDIR/usr/share/icons/hicolor/256x256/apps/omavein.png"
install -Dm644 docs/logo.png "$APPDIR/omavein.png"
ln -s usr/share/icons/hicolor/256x256/apps/omavein.png "$APPDIR/.DirIcon"
cat > "$APPDIR/AppRun" <<'EOF'
#!/bin/sh
exec "$APPDIR/usr/bin/omavein" "$@"
EOF
chmod +x "$APPDIR/AppRun" "$APPDIR/usr/bin/omavein"

mkdir -p build
TOOL="build/appimagetool-$ARCH.AppImage"
if [ ! -x "$TOOL" ]; then
  echo "Downloading appimagetool..."
  curl -fsSL -o "$TOOL" "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-$ARCH.AppImage"
  chmod +x "$TOOL"
fi
ARCH="$ARCH" "$TOOL" --appimage-extract-and-run "$APPDIR" "$OUT"
chmod +x "$OUT"
echo "AppImage: $OUT ($(du -h "$OUT" | cut -f1))"
