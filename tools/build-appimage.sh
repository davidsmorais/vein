#!/usr/bin/env bash
# Package a built `omavein` binary as an AppImage.
#
# Usage: tools/build-appimage.sh [path-to-omavein] [output.AppImage]
# Build the binary so that it finds libwgpu_native.so near it
# (rpath $ORIGIN/../lib, see .github/workflows/arch.yml and install.sh).
# The AppImage contains only libwgpu_native. The other libraries (wayland, xcb, xkbcommon,
# harfbuzz, freetype, fontconfig, dbus) must be on the host.
# An Omarchy/Arch system has them.
set -euo pipefail

cd "$(dirname "$0")/.."
BIN="${1:-build/omavein}"
OUT="${2:-build/Omavein-x86_64.AppImage}"
ARCH="${ARCH:-x86_64}"

WGPU_LIB="${WGPU_LIB:-}"
for cand in /usr/local/lib/libwgpu_native.so "$HOME/.local/wgpu-native/lib/libwgpu_native.so"; do
  if [ -z "$WGPU_LIB" ] && [ -f "$cand" ]; then WGPU_LIB="$cand"; fi
done
[ -n "$WGPU_LIB" ] && [ -f "$WGPU_LIB" ] || { echo "error: cannot find libwgpu_native.so. Set WGPU_LIB" >&2; exit 1; }
[ -x "$BIN" ] || { echo "error: cannot find the program, or it is not executable: $BIN" >&2; exit 1; }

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
  echo "Download of appimagetool in progress..."
  curl -fsSL -o "$TOOL" "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-$ARCH.AppImage"
  chmod +x "$TOOL"
fi
ARCH="$ARCH" "$TOOL" --appimage-extract-and-run "$APPDIR" "$OUT"
chmod +x "$OUT"
echo "AppImage: $OUT ($(du -h "$OUT" | cut -f1))"
