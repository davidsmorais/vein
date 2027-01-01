# Changelog

All notable changes to VeinExplorer are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.5.0-alpha.3] - 2026-12-31

### Added

- Installers. On Windows, a setup program that needs no administrator, adds the `vein` command to the PATH and can be uninstalled. On macOS, a package that does the same. On Linux, an `install.sh` inside the download, so that nothing has to be built.
- VeinExplorer runs on macOS 14 and newer, on Apple silicon: tabs, two panes, previews, the Trash with undo, drag and drop, shared folders (SMB), WebDAV, FTP to read, and the keys of Finder. SSH drives and the Trash as a folder are not there yet.
- On macOS, a System theme with the colours, accent and icons of the Mac, light or dark, and menus at the top of the screen for every command.
- The network window has a tab for each kind of drive, remembers the connections you made and can keep their passwords in the safe store of the system.
- Settings have twelve pages, a box that finds a setting, marks for what you changed and a button that puts a page back as it was.
- Mix any accent, background or icon colour with red, green and blue. Keep up to three favourites or change the presets. Pink is a preset.
- Verify after copying reads every copy again and compares it with the original.
- Ask before moving to the bin, and a warning when a new name changes the extension.
- A hidden sidebar can come out when the pointer rests at the edge, and the folder tree can follow the folder on show.
- Choose what a new tab opens, what the Home page shows, what dragging does, how deep a search looks and which entries the right-click menu has.
- The space bar can start a preview program of your choice, and another program can take over copies and moves.
- On Windows, Win+E has a switch of its own in Settings > Integration.

### Changed

- Jobs on the same drive wait for each other, and jobs on different drives run at once.
- VeinExplorer builds with Blood 0.0.30.

### Fixed

- The space bar opens the preview of the selected file again.
- Copying, cutting, pasting and moving thousands of files picked one by one no longer freezes the window. With 20,000 files, Ctrl+C held it for 11 seconds and pasting for 4 more, and the job itself never seemed to start.
- Moving many files within a drive advances the progress bar. It stayed at zero until the end.
- On Linux, undo brings back what was sent to the Trash. Before, Ctrl+Z undid the change before it instead.

## [0.5.0-alpha.2] - 2026-12-31

### Added

- Pictures in TIFF and TGA show in previews and can be the background.
- On Windows, files show the icon of the program that opens them. Settings > Appearance goes back to the droplets.
- Colour tags for files and folders, from the right-click menu. Each colour in use has its own page in the sidebar.
- A star instead of the droplet to mark bookmarks, in Settings > Appearance.
- The background can be a beating heart or the circulatory system besides the drop, and all three can be animated.
- Background pictures you chose before are kept to pick again.
- Drives are split into internal, external and network, each with its own icon. Right-click one to change it.
- Connect network drives with the + beside Devices: shared folders (SMB), SSH and FTP. On Windows, SSH and FTP need rclone and WinFsp; on Linux, all of them need gvfs.

### Changed

- The mouse wheel glides instead of jumping.
- The preview of a picture is as large as the monitor allows.
- VeinExplorer builds with Blood 0.0.29.

### Fixed

- On Windows, the list of drives refreshes when one is connected or goes away.
- A background picture that was moved or deleted gives a clear message instead of an empty background.
- Deleting from a drive without a Recycle Bin asks before deleting for good. Before, the files were gone and the message said they were in the bin.

## [0.5.0-alpha.1] - 2026-12-31

### Added

- Menus have icons and submenus: View, Sort by and New, which also creates files. New entries open a terminal or Windows Explorer in the folder, and copy its path.
- On Windows, Show more options brings the entries other programs add to the Windows menu, with their icons and submenus. Pin the ones you use to the first menu, or press Shift while right-clicking for the classic Windows menu.
- Toolbar buttons for New, Paste, Sort and View, a Large icons view, and a button that hides the sidebar.
- The sidebar has quick access as tiles, a folder tree inside each drive, the Recycle Bin, and tabs down the side if you want them there. Its sections fold.
- A shelf in the sidebar: collect files from several folders, then copy or move them all to one.
- On Windows, the Recycle Bin opens like a folder, to restore files or delete them for good.
- On Windows, folders show how much they hold, worked out in the background, and lists sort by it. Settings > Files turns it off.
- A panel with details of what is selected: a picture or the first lines, size, dates and place (Alt+P).
- A Home page with quick access, the drives with their free space, and the folders opened lately. New tabs start there, and Up leads there from the top of a drive.
- The arrows in the path box open the folders beside each step, and its house leads to the Home page.
- A columns view: the folders on the way side by side, and what the selected one holds (Ctrl+4). The arrow keys go from column to column.
- Search the whole computer from the Home page (Ctrl+Shift+F). On Windows the names are kept in memory for a while, so the next searches are immediate.
- Redo with Ctrl+Y. On Windows, undo also brings back what was sent to the Recycle Bin.
- The window in Spanish. Settings > Appearance has the language.

### Changed

- On Windows, the toolbar is also the title bar, which leaves more room for files. Drag the window by any empty part of it.
- Copying many files and sending folders to the Recycle Bin are faster on Windows.
- The first folder shows sooner when the window opens, and opening a file no longer holds up the window.

### Fixed

- A drive that is asleep or gone no longer leaves the sidebar empty and folders loading for ever. One slow folder also no longer holds up the ones you open after it.
- Updates understand tags that start with `v`, and alpha and beta versions. Versions up to 0.4.1 don't, so from those the next one has to be downloaded by hand.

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

[Unreleased]: https://github.com/davidsmorais/vein/compare/v0.5.0-alpha.3...HEAD
[0.5.0-alpha.3]: https://github.com/davidsmorais/vein/compare/v0.5.0-alpha.2...v0.5.0-alpha.3
[0.5.0-alpha.2]: https://github.com/davidsmorais/vein/compare/v0.5.0-alpha.1...v0.5.0-alpha.2
[0.5.0-alpha.1]: https://github.com/davidsmorais/vein/compare/0.4.1...v0.5.0-alpha.1
[0.4.1]: https://github.com/davidsmorais/vein/compare/0.4.0...0.4.1
[0.4.0]: https://github.com/davidsmorais/vein/compare/0.3.0...0.4.0
[0.3.0]: https://github.com/davidsmorais/vein/compare/0.2.1...0.3.0
[0.2.1]: https://github.com/davidsmorais/vein/compare/0.2.0...0.2.1
[0.2.0]: https://github.com/davidsmorais/vein/compare/0.1.1...0.2.0
[0.1.1]: https://github.com/davidsmorais/vein/compare/0.1.0...0.1.1
[0.1.0]: https://github.com/davidsmorais/vein/tree/0.1.0
