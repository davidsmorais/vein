# Changelog

All notable changes to VeinExplorer are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.4.1] - 2026-12-29

### Added

- "Make default" button in Settings > Files, on Windows: VeinExplorer becomes the default file manager in one go — folders, file dialogs when built in, and the `vein` command on the user `PATH`, so `vein .` works in PowerShell and cmd.

### Fixed

- On Windows, `vein --help` gives Windows usage instead of the Omarchy text.

## [0.4.0] - 2026-12-29

### Added

- Compressed folders: zip, 7z, rar, tarballs, iso images and the like open and browse like ordinary folders, nested ones included. Right-click one to extract it to a folder of its own name, or choose where it goes. Inside, extract everything or just the selection, here or to a folder you pick. Nothing inside an archive can be changed, and an extraction stops rather than replace a file that is already there. Listing and extracting use an installed archive tool: `bsdtar`/`tar` (libarchive; `tar` ships with Windows) or 7-Zip.

## [0.3.0] - 2026-12-28

### Added

- About page in settings, with the version and a link to GitHub.
- Updates: VeinExplorer looks for a newer version when it opens. On Windows it installs it and offers to restart; "Update automatically" turns that off. Omavein says when one is out and leaves installing to your package manager.
- Changelog page in settings, and a What's new window the first time a new version runs.

## [0.2.1] - 2026-12-28

### Added

- Save dialogs, on Windows: programs that save a file get a small VeinExplorer window too. It is part of the same switch, now called Use for file dialogs.

## [0.2.0] - 2026-12-28

### Added

- Accent colour: six presets, or the Windows accent on Windows.
- Background and icon colours, which follow the accent unless set.
- Window opacity and background opacity, on Windows.
- Resizable sidebar.
- Settings are split into Appearance, Background and Files tabs.
- The dithered blood drop can be animated.
- Toolbar tooltips with keyboard shortcuts.
- Default for folders, on Windows: folders, drives, Win+E and "Show in folder" in browsers can open in VeinExplorer.
- Use for Open dialogs, on Windows: other programs can get a small VeinExplorer window when they ask for a file or folder. It takes typed paths, image links, copied images and screenshots.

### Changed

- The Modified column reads `Today`, `Yesterday` or a short date.

### Fixed

- On Windows, 0.1.1 did not load or save settings, tabs and bookmarks, and started in the wrong folder.
- On Windows, paths are shown with backslashes again, names Windows refuses are caught before renaming, and drives show their letter.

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

[Unreleased]: https://github.com/davidsmorais/vein/compare/0.4.0...HEAD
[0.4.0]: https://github.com/davidsmorais/vein/compare/0.3.0...0.4.0
[0.3.0]: https://github.com/davidsmorais/vein/compare/0.2.1...0.3.0
[0.2.1]: https://github.com/davidsmorais/vein/compare/0.2.0...0.2.1
[0.2.0]: https://github.com/davidsmorais/vein/compare/0.1.1...0.2.0
[0.1.1]: https://github.com/davidsmorais/vein/compare/0.1.0...0.1.1
[0.1.0]: https://github.com/davidsmorais/vein/tree/0.1.0
