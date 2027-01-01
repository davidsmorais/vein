#!/bin/sh
# Installs Omavein for one user from the folder that contains this file. It installs the `omavein`
# command
# (and `vein`) and its entry in the launcher, and it changes the PATH if necessary. It never asks for
# sudo.
#
# Usage: ./install.sh [--set-default] [--uninstall] [PREFIX]          default: ~/.local
set -eu

here=$(cd "$(dirname "$0")" && pwd)
prefix="$HOME/.local"
set_default=no
uninstall=no
for argument in "$@"; do
  case "$argument" in
    --set-default) set_default=yes ;;
    --uninstall) uninstall=yes ;;
    -*) echo "unknown option: $argument" >&2; exit 2 ;;
    *) prefix=$argument ;;
  esac
done

program="$prefix/lib/omavein"
launcher="$prefix/share/applications/omavein.desktop"
icon="$prefix/share/icons/hicolor/256x256/apps/omavein.png"
path_mark="# added by Omavein"

# The file that the shell of the user reads when a terminal opens.
shell_file() {
  case "${SHELL:-}" in
    */zsh) echo "${ZDOTDIR:-$HOME}/.zshrc" ;;
    */fish) echo "${XDG_CONFIG_HOME:-$HOME/.config}/fish/config.fish" ;;
    *) echo "$HOME/.bashrc" ;;
  esac
}

add_to_path() {
  case ":$PATH:" in *":$prefix/bin:"*) return ;; esac
  file=$(shell_file)
  if [ -f "$file" ] && grep -qF "$path_mark" "$file"; then return; fi
  mkdir -p "$(dirname "$file")"
  case "$file" in
    *.fish) line="fish_add_path \"$prefix/bin\"" ;;
    *) line="export PATH=\"$prefix/bin:\$PATH\"" ;;
  esac
  printf '\n%s %s\n' "$line" "$path_mark" >> "$file"
  echo "The PATH in $file now contains $prefix/bin. Open a new terminal to use it."
}

# The file can be a link to the dotfiles of the user. Thus the script writes through the link and does not replace it.
leave_path() {
  file=$(shell_file)
  if [ ! -f "$file" ] || ! grep -qF "$path_mark" "$file"; then return; fi
  rest=$(mktemp)
  grep -vF "$path_mark" "$file" > "$rest" || true
  cat "$rest" > "$file"
  rm -f "$rest"
}

tell_desktop() {
  if command -v update-desktop-database > /dev/null; then update-desktop-database "$prefix/share/applications" 2> /dev/null || true; fi
  if command -v gtk-update-icon-cache > /dev/null; then gtk-update-icon-cache -f "$prefix/share/icons/hicolor" > /dev/null 2>&1 || true; fi
}

if [ "$uninstall" = yes ]; then
  rm -f "$prefix/bin/omavein" "$prefix/bin/vein" "$launcher" "$icon"
  rm -rf "$program"
  leave_path
  tell_desktop
  echo "Omavein is not installed now. Your settings stay in ${XDG_CONFIG_HOME:-$HOME/.config}/omavein."
  exit 0
fi

mkdir -p "$program" "$prefix/bin"
# Write the new file next to the old one first. A program in operation cannot be overwritten, but it can be replaced.
install -m 755 "$here/omavein" "$program/omavein.new"
mv -f "$program/omavein.new" "$program/omavein"
if [ -d "$here/lib" ]; then install -Dm755 "$here/lib/libwgpu_native.so" "$program/lib/libwgpu_native.so"; fi
ln -sf "$program/omavein" "$prefix/bin/omavein"
ln -sf "$program/omavein" "$prefix/bin/vein"
install -Dm644 "$here/share/icons/hicolor/256x256/apps/omavein.png" "$icon"
install -Dm644 "$here/share/applications/omavein.desktop" "$launcher"
# The PATH of the launcher can be different from the PATH of a terminal.
sed -i "s|^Exec=omavein|Exec=\"$prefix/bin/omavein\"|" "$launcher"
# The names that the program had before 0.5.
rm -f "$prefix/share/applications/vein.desktop" "$prefix/share/icons/hicolor/256x256/apps/vein.png"
tell_desktop

if [ "$set_default" = yes ]; then
  xdg-mime default omavein.desktop inode/directory
  if command -v gio > /dev/null; then gio mime inode/directory omavein.desktop > /dev/null || true; fi
  echo "Omavein now opens the folders."
fi

missing=$(ldd "$program/omavein" | sed -n 's/ => not found//p' | tr -d '\t' | tr '\n' ' ')
if [ -n "$missing" ]; then echo "warning: install these libraries with your package manager: $missing" >&2; fi
for tool in wl-copy zenity xdg-open; do
  command -v "$tool" > /dev/null || echo "warning: cannot find $tool. Without it, it is possible that you cannot copy files, select pictures or open files." >&2
done

echo "Installed: $prefix/bin/omavein and $prefix/bin/vein."
add_to_path
