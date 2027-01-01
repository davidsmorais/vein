# Changelog

This file shows the important changes of VeinExplorer.

The format comes from [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
The version numbers obey [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- VeinExplorer can bring your configuration from Windows Explorer or Finder. The first start offers this, and **Settings > General** has a button for it. On Windows, it brings the pinned folders and the settings. On macOS, it also brings the color tags. It does not change the system.

## [0.5.0-alpha.4] - 2027-01-01

### Added

- The window can be in Russian. The first translation is from [Areat33](https://github.com/Areat33), in [#7](https://github.com/davidsmorais/vein/pull/7). The Windows setup program is also in Russian.
- GitHub Actions tests and builds the Windows program for each push and each pull request. This is also from Areat33.
- On Windows and macOS, the window can always open maximized. To set this, go to Settings > Tabs and windows.

### Changed

- The window opens with the size and the position of the last session. If it was maximized, it opens maximized. On Linux, VeinExplorer keeps only the size.
- In the settings, a selector shows the languages. Before, each language had a button.
- The English texts use the writing rules of Simplified Technical English (ASD-STE100) as a guide. The Spanish texts use equivalent rules. This includes the window, the messages, the documents and the comments in the code.

## [0.5.0-alpha.3] - 2026-12-31

### Added

- There are installers for the three systems. On Windows, the setup program does not ask for an administrator, adds the `vein` command to the PATH and has an uninstaller. On macOS, a package installs the program and the command. On Linux, the download contains an `install.sh`, and a build is not necessary.
- VeinExplorer operates on macOS 14 and newer, on Apple silicon. It has tabs, two panes, previews, the Trash with undo, and drag and drop. It connects to shared folders (SMB), WebDAV servers and FTP servers (read only). The keyboard shortcuts are the same as in Finder. SSH drives and the Trash as a folder are not available.
- On macOS, the System theme uses the colors, the accent color and the icons of the Mac, light or dark. The menus at the top of the screen contain all the commands.
- The network window has a tab for each type of drive. It keeps the list of your connections, and it can save their passwords in the secure storage of the system.
- The settings have twelve pages and a search box. Marks show the settings that you changed, and a button resets each page.
- You can make the accent, background and icon colors from red, green and blue. You can keep a maximum of three favorite colors and change the initial colors. Pink is one of the initial colors.
- VeinExplorer can read each copy again and compare it with the initial file.
- VeinExplorer can ask you before it moves files to the bin. It can also show a warning when a new name changes the extension.
- A hidden sidebar can open when the pointer is at the edge of the window. The folder tree can show the current folder.
- New settings control the contents of a new tab, the parts of the Home page and the operation of a drag. They also control the depth of a search and the entries of the right-click menu.
- The space bar can start a preview program that you select. A different program can copy and move the files.
- On Windows, Win+E has its own setting in Settings > Integration.

### Changed

- Jobs on the same drive wait for the previous job. Jobs on different drives operate at the same time.
- VeinExplorer uses Blood 0.0.30.

### Fixed

- The space bar opens the preview of the selected file.
- The window continues to operate when you copy, cut, paste or move thousands of selected files. Before, with 20,000 files, Ctrl+C stopped the window for 11 seconds and a paste stopped it for 4 seconds. Then the job did not start.
- The progress bar moves when you move many files on the same drive. Before, it stayed at zero until the end.
- On Linux, undo restores the files that you moved to the Trash. Before, Ctrl+Z did an undo of the previous change.

## [0.5.0-alpha.2] - 2026-12-31

### Added

- VeinExplorer shows previews of TIFF and TGA images. These images can also be the background.
- On Windows, files show the icon of the program that opens them. To use the blood drops, go to Settings > Appearance.
- You can add color tags to files and folders from the right-click menu. Each color that you use has a page in the sidebar.
- A star can replace the blood drop as the symbol of the bookmarks. Go to Settings > Appearance.
- The background can show a blood drop, a heart or the circulatory system. The three drawings can have an animation.
- VeinExplorer keeps a list of the background images that you selected.
- The sidebar shows internal, external and network drives in different groups. Each drive has its own icon. Right-click a drive to change the icon.
- You can connect network drives with the + adjacent to Devices: shared folders (SMB), SSH and FTP. On Windows, SSH and FTP use rclone and WinFsp. On Linux, all the types use gvfs.

### Changed

- The lists move smoothly when you turn the mouse wheel.
- The size of an image preview agrees with the size of the monitor.
- VeinExplorer uses Blood 0.0.29.

### Fixed

- On Windows, the list of drives refreshes when you connect or disconnect a drive.
- If a background image does not exist, VeinExplorer shows a clear message. Before, the background was empty.
- VeinExplorer asks you before it deletes files permanently from a drive that has no Recycle Bin. Before, it deleted the files and the message said that they were in the bin.

## [0.5.0-alpha.1] - 2026-12-31

### Added

- The menus have icons and submenus: View, Sort by and New. The New menu also makes files. New entries open a terminal or Windows Explorer in the folder, and copy the path of the folder.
- On Windows, Show more options shows the entries that other programs add to the Windows menu, with their icons and submenus. You can pin entries to the first menu. Press Shift and right-click to open the classic Windows menu.
- The toolbar has buttons for New, Paste, Sort and View. There is a Large icons view and a button that hides the sidebar.
- The sidebar has quick access tiles, a folder tree for each drive, the Recycle Bin and optional vertical tabs. You can collapse its sections.
- The sidebar has a shelf. Put files from different folders on the shelf, and then copy or move them together to one folder.
- On Windows, the Recycle Bin opens as a folder. You can restore files or delete them permanently.
- On Windows, the lists show the size of the folders and sort by it. VeinExplorer calculates the sizes in the background. To stop this, go to Settings > Files.
- A details panel shows data about the selected items: an image or the first lines, the size, the dates and the location (Alt+P).
- A Home page shows the quick access folders, the drives with their free space and the recent folders. New tabs open this page. Up also opens this page from the top of a drive.
- The arrows in the path box open the folders at each level. The house symbol opens the Home page.
- A columns view shows the parent folders side by side and the contents of the selected folder (Ctrl+4). Use the arrow keys to go from column to column.
- You can search the full computer from the Home page (Ctrl+Shift+F). On Windows, VeinExplorer keeps the names in memory for a short time. Thus, the subsequent searches are immediate.
- Ctrl+Y does a redo. On Windows, undo also restores the files that you moved to the Recycle Bin.
- The window can be in Spanish. To change the language, go to Settings > Appearance.

### Changed

- On Windows, the toolbar is also the title bar. Thus, there is more space for files. To move the window, drag an empty area of the toolbar.
- On Windows, it is faster to copy many files and to move folders to the Recycle Bin.
- The first folder shows earlier when the window opens. When you open a file, the window continues to operate.

### Fixed

- If a drive does not answer, the sidebar shows the other drives and the folders continue to load. A slow folder does not stop the folders that you open after it.
- The updates accept tags that start with `v`, and alpha and beta versions. Version 0.4.1 and older versions do not accept them. From those versions, download the next version manually.

## [0.4.1] - 2026-12-29

### Added

- On Windows, Settings > Files has a "Make default" button. VeinExplorer becomes the default file manager for folders and for the file dialogs, if the build contains them. The button also adds the `vein` command to the user `PATH`. Thus, `vein .` works in PowerShell and cmd.

### Fixed

- On Windows, `vein --help` shows the help for Windows, not the help for Omarchy.

## [0.4.0] - 2026-12-29

### Added

- VeinExplorer opens compressed folders as folders: zip, 7z, rar, tar, iso and equivalent files. It also opens a compressed folder that is in a different compressed folder.
- Right-click a compressed folder to extract it to a folder with the same name or to a destination that you select. In a compressed folder, you can extract all the files or only the selected files.
- You cannot change the contents of an archive. The extraction does not replace files. If a file with the same name exists, the extraction stops.
- To read and extract archives, VeinExplorer uses an installed tool: `bsdtar`, `tar` or 7-Zip. Windows includes `tar`.

## [0.3.0] - 2026-12-28

### Added

- The settings have an About page, with the version and a link to GitHub.
- VeinExplorer finds updates when it starts. On Windows, it installs the update and asks you to restart. To stop the automatic installation, use "Update automatically". On Linux, Omavein tells you that there is a new version, and your package manager installs it.
- The settings have a Changelog page. A window shows the changes when you start a new version for the first time.

## [0.2.1] - 2026-12-28

### Added

- On Windows, a small VeinExplorer window also opens when a program saves a file. The same setting controls it. The new name of the setting is "Use for file dialogs".

## [0.2.0] - 2026-12-28

### Added

- You can select the accent color from six colors. On Windows, you can also use the accent color of the system.
- You can set the background color and the icon color. Without a selection, they agree with the accent color.
- On Windows, you can set the opacity of the window and of the background.
- You can change the width of the sidebar.
- The settings have three tabs: Appearance, Background and Files.
- The blood drop drawing can have an animation.
- The toolbar tooltips show the keyboard shortcuts.
- On Windows, VeinExplorer can be the default program for folders. It can open folders, drives, Win+E and the "Show in folder" command of browsers.
- On Windows, VeinExplorer can replace the Open dialogs. A small VeinExplorer window opens when a program asks for a file or a folder. The window accepts paths, image links, copied images and screenshots.

### Changed

- The Modified column shows `Today`, `Yesterday` or a short date.

### Fixed

- On Windows, VeinExplorer loads and saves the settings, the tabs and the bookmarks. Version 0.1.1 did not do this, and it started in an incorrect folder.
- On Windows, paths show backslashes and drives show their letter. VeinExplorer finds the names that Windows does not accept before it changes a name.

## [0.1.1] - 2026-12-28

### Added

- Omavein is the version for Linux (Omarchy/Arch). The command `omavein` opens one or more folders from a terminal. For example, `omavein ~/Downloads`, or `omavein .` for the current folder. If a window is open, that window opens the folders.
- The script `tools/install.sh` installs Omavein and adds it to the application launcher. With `--set-default`, Omavein becomes the default file explorer.
- The Omarchy theme reads `~/.local/state/omarchy/current/theme/colors.toml`. The theme changes immediately when the system theme changes.
- On Linux, Omavein uses the freedesktop Trash and the XDG user folders, and the sidebar shows the devices. It uses inotify to refresh folders, `wl-copy` for the file clipboard and zenity to select a background image.

## [0.1.0] - 2026-12-28

### Added

- VeinExplorer is a file explorer for Windows with a blood theme.
- Tabs and two panes show folders side by side.
- You can search for files.
- A preview shows when the pointer is on an image.
- You can select many files and undo operations.
- You can add bookmarks.
- The taskbar menu shows the bookmarks, the recent folders and a New window entry. If a window is open, the folder opens in a new tab of that window.
- There are three themes and a background image.
- You can drag files to and from other programs.
- You can download `VeinExplorer.exe` with its SHA-256 checksum.

[Unreleased]: https://github.com/davidsmorais/vein/compare/v0.5.0-alpha.4...HEAD
[0.5.0-alpha.4]: https://github.com/davidsmorais/vein/compare/v0.5.0-alpha.3...v0.5.0-alpha.4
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
