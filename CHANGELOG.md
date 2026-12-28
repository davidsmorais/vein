# Changelog

All notable changes to VeinExplorer are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.1.1] - 2026-12-28

### Added

- Linux (Omarchy/Arch) port, called Omavein: `omavein` opens from the command line (`omavein ~/Downloads`, `omavein .` for here, several folders welcome), hands folders to the running window, is installed with a launcher entry by `tools/install.sh`, and can become the default file explorer with `--set-default`.
- Omarchy theme sync: the Omarchy theme in settings follows `~/.local/state/omarchy/current/theme/colors.toml`, live when the theme changes.
- Freedesktop Trash on Linux, XDG user folders and Devices in the sidebar, inotify folder watching, `wl-copy` file clipboard, and a zenity background-image picker.

## [0.1.0] - 2026-12-28

### Added

- Blood-themed file explorer for Windows.
- Tabs and two panes for browsing folders side by side.
- Search.
- Image previews on hover.
- Multi-select and undo.
- Bookmarks.
- Taskbar menu lists bookmarks, recently opened folders and a New window entry. Opening a folder from the menu adds a tab to the window that is already open.
- Three themes and a background image.
- Drag files to and from other programs.
- Ready-made `VeinExplorer.exe` download, with its SHA-256 checksum.

[Unreleased]: https://github.com/davidsmorais/vein/compare/0.1.1...HEAD
[0.1.1]: https://github.com/davidsmorais/vein/compare/0.1.0...0.1.1
[0.1.0]: https://github.com/davidsmorais/vein/tree/0.1.0
