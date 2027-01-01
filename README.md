<div align="center">

<img src="docs/logo.png" alt="VeinExplorer logo" width="160">

# VeinExplorer

VeinExplorer is a file explorer with a blood theme for Windows, Linux and macOS. The program is written in [Blood](https://github.com/anomalyco/blood).

**Website:** [veinexplorer.bloodpkgs.org](http://veinexplorer.bloodpkgs.org/)

</div>

![A demonstration of VeinExplorer: details, icons, two panes, search, settings and the light theme](docs/tour.gif)
[![Listed on blood.so](https://blood.so/badges/davidsmorais--vein.svg)](https://blood.so/project/davidsmorais--vein/?utm_source=github&utm_medium=badge)

## ⚡ Fast with many files

VeinExplorer and Windows File Explorer did the same tests on the same computer. Each time is the average of three tests:

| Test | VeinExplorer | File Explorer | Difference |
|---|---:|---:|---:|
| Copy a folder of 20,011 files (153 MB) | **5.1 s** | 28.3 s | 5.6x faster |
| Move that folder to the Recycle Bin | **0.11 s** | 13.7 s | 123x faster |
| Delete that folder permanently | **1.1 s** | 5.7 s | 5.1x faster |
| Find a file by its name on the full `C:` drive | **1.2 s** | 57.9 s | 47x faster |
| Open a folder of 1,000,000 files | **0.42 s** | 3.3 s | 7.7x faster |
| Copy 2,050 small files to a shared folder | **4.8 s** | 22.5 s | 4.7x faster |
| Extract a ZIP of 10,019 files | **16.8 s** | 49.8 s | 3.0x faster |
| Move 20,000 files on the same drive | **19.9 s** | 37.0 s | 1.9x faster |
| Copy one file of 1 GB to a shared folder | **2.7 s** | 3.3 s | almost the same |

**Copy of 20,011 files:**

![A copy of 20,011 files in the two programs, side by side](docs/benchmark/copy.gif)

**Search for a file by its name on the full `C:` drive:**

![A search of the full drive in the two programs, side by side](docs/benchmark/find.gif)

The shared folder is on the same computer. Thus, a real network gives different times. For all the recordings, all the results and the test method, refer to [the benchmark document](docs/benchmarks.md).

## 📦 Install

### Linux (Omarchy / Arch)

On Linux, the name of the program is **Omavein**. To build and install it from a terminal:

```sh
git clone https://github.com/davidsmorais/vein.git
cd vein
./tools/install.sh            # builds and installs `omavein` in ~/.local/bin
omavein                       # opens the home folder or the last session
omavein ~/Downloads /tmp      # opens each folder in a tab. If a window is
                              # open, that window opens the folders
omavein .                     # opens the current directory
omavein --help                # --version and -V also work (`vein` is an alias)
```

To install the program without a build:

1. Download `omavein-<version>-linux-x86_64.tar.gz` from a [release](https://github.com/davidsmorais/vein/releases).
2. Run the installer that is in the file. It installs the program only for your user. `sudo` is not necessary.

```sh
tar xzf omavein-*-linux-x86_64.tar.gz
./omavein-*-linux-x86_64/install.sh       # --set-default opens folders with Omavein
./omavein-*-linux-x86_64/install.sh --uninstall
```

The installer does these steps:

- It puts the program in `~/.local`.
- It adds the program to the application launcher.
- It adds `~/.local/bin` to the `PATH` of bash, zsh or fish, if the `PATH` does not contain that folder.

Each release also contains an AppImage. The AUR package `vein-bin` installs the tar file. There is also a plugin for Omarchy, [omarchy-plugin-omavein](https://github.com/davidsmorais/omarchy-plugin-omavein). The plugin adds a blood drop to the bar. Click the drop to open your folders in Omavein. To install the plugin, use `omarchy plugin add https://github.com/davidsmorais/omarchy-plugin-omavein`.

The script `tools/install.sh` also adds `Omavein` to the application launcher and to the "Open with" menu of folders. Use these options and tools:

- **`--set-default`:** Omavein becomes the default file explorer for folders (`xdg-mime` and `gio mime`).
- **`--install-deps`:** the script installs the necessary tools with pacman. The tools are `wl-clipboard`, `zenity` and `xdg-utils`.
- **Build tools:** Blood 0.0.30 and Clang 16 or newer are necessary.
- **wgpu-native v29:** the Linux renderer of Blood finds this library in a system folder. The script downloads the library and installs it in `/usr/local` with sudo. The AUR package `wgpu-native` in `/usr` also works.
- **Without sudo:** the script builds in a user namespace, and the program uses the library in `~/.local/wgpu-native`.
- **Vulkan:** the program draws with Vulkan. Install the Vulkan driver of your graphics card. If there is no driver, install `vulkan-swrast`, which draws with the processor.

![Omavein on CachyOS with Plasma](docs/linux.png)

Omavein keeps the settings and the session in `~/.config/omavein/session.json`. If you set `$XDG_CONFIG_HOME`, it uses `$XDG_CONFIG_HOME/omavein`. Deleted files go to the freedesktop Trash (`~/.local/share/Trash`).

Two functions of the Windows version are not available on Linux:

- You cannot drag files to or from other programs, because the Linux UI host of Blood does not supply this function.
- There is no taskbar menu.

### Windows

Windows 10 or 11 (64-bit) is necessary. Download one of these files from the [releases](https://github.com/davidsmorais/vein/releases):

- **`VeinExplorer-<version>-setup.exe`** installs the program for your user. An administrator is not necessary. The installer adds the Start menu entry and the `vein` command. To uninstall the program, use the Windows settings. The uninstaller does not delete your settings.
- **`VeinExplorer.exe`** operates without an installation. You can move the file to any folder and pin it to the taskbar.

These files do not have a code signature. Thus, Windows can show a warning or block them. Read [Security warnings](#security-warnings-on-windows-and-macos).

If you do not use the installer, you can add the `vein` command from the program:

1. Open **Settings > Integration**.
2. Click **Make default**. VeinExplorer adds `%LOCALAPPDATA%\VeinExplorer\bin` to your user `PATH`. That folder contains a small `vein.cmd` file that starts the program.
3. Open a new terminal in PowerShell or cmd.
4. Type `vein .` to open the current folder of the terminal. You can also type `vein subfolder`.

### macOS

A Mac with Apple silicon and macOS 14 or newer is necessary.

1. Download `VeinExplorer-<version>-macos-arm64.pkg` from the [releases](https://github.com/davidsmorais/vein/releases).
2. Open the file. The installer puts VeinExplorer in Applications and adds the `vein` command to new terminals.
3. The package does not have an Apple developer signature. Thus, macOS stops it the first time. Open **System Settings > Privacy & Security** and click **Open Anyway**. Read [Security warnings](#security-warnings-on-windows-and-macos).

To uninstall the program, delete the app and the file `/etc/paths.d/VeinExplorer`.

To build the program, the Xcode command line tools (`xcode-select --install`) and Blood 0.0.30 are necessary:

```sh
git clone https://github.com/davidsmorais/vein.git
cd vein
blood pkg fetch
blood build --release -o build/vein
./tools/build-app.sh build/vein build    # makes build/VeinExplorer.app
open build/VeinExplorer.app
./tools/build-pkg.sh build/vein build    # makes the installer
```

The default theme is **System**. This theme uses the colors, the accent color and the folder icons of the Mac. It changes between light and dark with the system. To use the blood themes, go to **Settings > Appearance**.

![VeinExplorer on a Mac with the System theme](docs/macos.png)

The keyboard shortcuts are the same as in Finder. For example, ⌘↑ goes up one folder, ⌘⌫ moves files to the Trash and ⌘I shows Get Info. The menus at the top of the screen show all the shortcuts. To open the settings, press ⌘,.

You can read FTP drives, but you cannot write to them, because macOS only reads them. These functions are not available on macOS:

- SSH drives.
- The Trash as a folder. You can use undo to restore deleted files.
- VeinExplorer as the default program for folders and file dialogs.
- The automatic installation of updates.

### Security warnings on Windows and macOS

Windows, macOS or an antivirus program can show a warning about VeinExplorer, or block it. The files do not have a code signature, and Apple did not verify them. The project is also new, and few people use its files. Thus, the system does not know who made them.

- **Windows:** SmartScreen can show "Windows protected your PC". Microsoft Defender can also identify a file as malware. For example, it identified the setup program of version 0.5.0-alpha.4 as `Trojan:Win32/Bearfoos.A!ml`. The letters `ml` refer to machine learning. We think that this result is incorrect, but Microsoft did not confirm it.
- **macOS:** the system stops the package, because it cannot verify the developer.

You do not have to trust the files. If you are not sure, do not open them, and do not set your antivirus to off. You can do these checks:

1. **Read the code.** All the source code of VeinExplorer is in this repository. GitHub Actions builds the files of each release, and you can read [the steps](.github/workflows/release.yml).
2. **Compare the checksum.** Each release has the checksums of its files. If the values are different, delete the file.

   ```powershell
   Get-FileHash .\VeinExplorer.exe                     # Windows: compare with SHA256SUMS.txt
   ```

   ```sh
   shasum -a 256 VeinExplorer-*.pkg                    # macOS: compare with SHA256SUMS-macos.txt
   ```

3. **Build the program.** Use the steps for [Windows](#build-the-program-on-windows) or [macOS](#macos). Your program also has no signature, thus an antivirus program can also show a warning about it.

If your antivirus program blocks a file, [open an issue](https://github.com/davidsmorais/vein/issues) with the version, the name of the file and the name of the threat.

### Build the program on Windows

1. Install the tools that Blood uses on Windows 10 or 11 (64-bit):
   - [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with **Desktop development with C++**. This option includes the Windows SDK.
   - [LLVM](https://github.com/llvm/llvm-project/releases) 16 or newer, for `clang` and `lld-link`.
2. Install Blood 0.0.30 from its [releases page](https://github.com/anomalyco/blood/releases).
3. Open a new terminal and make sure that Blood works:

   ```powershell
   blood --version
   ```

4. Download the code and build it with [PowerShell 7](https://github.com/PowerShell/PowerShell/releases):

   ```powershell
   git clone https://github.com/davidsmorais/vein.git
   cd vein
   blood pkg fetch
   ./tools/build.ps1
   ```

5. Start the program. You can add the path of a folder:

   ```powershell
   .\build\VeinExplorer.exe C:\Users
   ```

## ✨ Features

### 🖼️ Image previews

Put the pointer on an image to see a larger preview. The preview keeps the proportions of the image, and its size agrees with the size of the monitor. VeinExplorer shows PNG, JPEG, GIF, WebP, BMP, TIFF, TGA and SVG images.

![A preview of a photo over the file list](docs/preview.png)

### 🔍 Search

Press Ctrl+F or click the box in the top right corner. When you type, VeinExplorer filters the current folder. Then it adds the results from all the subfolders.

![Search results from several folders](docs/search.png)

### 🗜️ Compressed folders

Double-click a zip, 7z, rar, tar, iso or equivalent file to open it as a folder. You can also open a compressed folder that is in a different compressed folder.

- **Extract from the inside:** extract all the files or only the selected files. You can extract them adjacent to the archive or to a folder that you select.
- **Extract from the outside:** right-click a compressed folder. You can extract it to a folder with the same name or select the destination.
- **Limits:** you cannot change an archive in VeinExplorer. The extraction does not replace files. If a file with the same name exists, the extraction stops. You cannot open encrypted archives.

To read and extract archives, VeinExplorer uses a tool of the system: `bsdtar`, `tar` or 7-Zip. Windows includes `tar`.

### 🩸 Icons for all types of files

On Windows and macOS, files show the icon of the program that opens them. Files without a program, and all files on Linux, show a blood drop. Each type of file has its color and its symbol: images, video, audio, documents, code, archives and others. To use blood drops for all files, go to **Settings > Appearance**.

![The icon view](docs/icons.png)

### 🪜 Columns

Press Ctrl+4 to show the parent folders side by side. The last column shows the contents of the selected folder. Use the arrow keys or click an item in a column.

### 🪟 Tabs and two panes

You can open many tabs. You can also show two folders side by side and drag files between them.

![Two folders side by side](docs/panes.png)

### 💧 Bookmarks

To add a bookmark to the current folder, click the blood drop adjacent to the path box. To add a bookmark to a folder in the list, put the pointer on the folder and click its blood drop. The bookmarks are at the top of the sidebar. To use a star as the symbol, go to **Settings > Appearance**.

### 🏷️ Color tags

Right-click files or folders and select **Tags** to add one or more colors. The list shows the colors adjacent to the name. The sidebar has a page for each color that you use, with all the items of that color.

If you move or change the name of an item in VeinExplorer, the item keeps its tags. VeinExplorer keeps the tags in its settings. Thus, other programs do not show them.

### 🔌 Devices and network drives

The sidebar and the Home page show the internal, external and network drives in different groups. The list refreshes when you connect or disconnect a drive. To change the icon of a drive, right-click it and select **Change icon**.

Click **+** adjacent to **Devices** to connect a shared folder (SMB), or an SSH, WebDAV or FTP server. The window shows only the types that your computer can use:

| | Windows | Linux | macOS |
|---|---|---|---|
| Shared folder (SMB) | Always | `gio` with gvfs and its `smb` package | Always |
| SSH | [rclone](https://rclone.org/downloads/) and [WinFsp](https://winfsp.dev/rel/) | `gio` with gvfs | Not available |
| WebDAV, through https | rclone and WinFsp | `gio` with gvfs | Always |
| FTP | rclone and WinFsp | `gio` with gvfs | Read only |

- **Previous connections:** the window keeps a list of your connections. Click a connection to open it again.
- **Passwords:** VeinExplorer can save your passwords in the secure storage of the system. This is the Credential Manager of Windows, the Keychain of macOS or the keyring of Linux. If you do not save a password, VeinExplorer asks for it each time.
- **SSH keys:** at the first connection to an SSH server, VeinExplorer shows the key of the server and asks if you trust it. If the key changes later, VeinExplorer refuses the connection. On Linux, connect one time with `ssh` first, so that the system knows the key.
- **Duration:** on Windows, the SSH, WebDAV and FTP drives stay until you disconnect them or restart the computer.

> [!WARNING]
> Use FTP only on networks that you trust. FTP sends the password and the files without encryption.

### 🎨 Themes and background

Click the gear to open the settings. Select the Dark, Darker or Light theme. On Linux, the **Omarchy** theme agrees with your current Omarchy theme. On macOS, the **System** theme agrees with the appearance of the Mac. For the other settings, refer to [Settings](#%EF%B8%8F-settings).

- **Drawing:** the background can show a blood drop, a heart or the circulatory system. You can also set an animation. The animation stops when the window is not active.
- **Your images:** the background can show your image, or no image. VeinExplorer keeps a list of the images that you selected. If an image does not exist, VeinExplorer shows a message and uses the drawing.
- **Accent color:** select Blood, one of six other colors, or the color of the system (Windows and macOS). Click the **RGB** button to make a different color. You can keep a maximum of three favorite colors, or replace one of the initial colors.
- **Background color and icon color:** these colors agree with the accent color (**Auto**) until you select a different color.
- **Window opacity** (Windows and macOS)**:** changes the opacity of the full window, which includes the text.
- **Background opacity** (Windows only)**:** blurs the area behind the window. The text stays solid. Windows shows a solid color when the window is not active, or when the transparency effects are off.
- **Sidebar width:** drag the right edge of the sidebar. Double-click the edge to reset the width.

![The settings panel](docs/settings.png)

| Darker | Light | Your image |
|---|---|---|
| ![Darker theme](docs/darker.png) | ![Light theme](docs/light.png) | ![A custom background](docs/background.png) |

### ⚙️ Settings

Press Ctrl+, to open the settings. Each page shows a mark adjacent to the settings that you changed, and has a button to reset the page. Use the box at the top to find a setting by its name.

- **Folder view, Tabs and windows, Sidebar and Home:** set the hidden files, the folder sizes, the contents of a new tab and the parts of the Home page. A hidden sidebar can open when the pointer is at the edge of the window. On Windows and macOS, the window can always open maximized.
- **File operations:** jobs on the same drive wait for the previous job. Jobs on different drives operate at the same time. **Compare after a copy** reads each copy again and compares it with the initial file. VeinExplorer can also ask you before it moves files to the Recycle Bin or changes an extension. You can set the operation that a drag does.
- **Search** and **Right-click menu:** set the depth of the search and the entries of the menu.
- **Integration:** set the default file manager and the programs that do a task for VeinExplorer:
  - **Preview program for Quick Look:** the space bar opens the selected file in this program. For example, `program.exe {file}`. If the program reads a pipe, type `pipe:\\.\pipe\name message {file} || program.exe`. If no program reads the pipe, VeinExplorer starts the program that is after the two bars.
  - **External copy program:** this program copies and moves the files. For example, `program.exe {op} {sources} {dest}`.

### 🌐 English, Spanish and Russian

To change the language of the window, go to **Settings > General** and select it in **Language**. The writing rules of ASD-STE100 (Simplified Technical English) are the guide for the English texts. Equivalent rules for technical Spanish and technical Russian are the guide for the other texts. [Areat33](https://github.com/Areat33) wrote the first Russian translation. The texts do not have a certification.

### 📥 Import from the system

On Windows and macOS, VeinExplorer can bring your configuration from Windows Explorer or Finder. The first start shows a window that offers this. To do it later, click **Import...** in **Settings > General**.

| System | Folders for the bookmarks | Color tags | Settings |
|---|---|---|---|
| Windows | The pinned folders of Quick access | Windows has no color tags | Hidden files, recent folders on Home, the question before a move to the Recycle Bin, and the current folder in the tree |
| macOS | The folders in the sidebar of Finder | The seven colors of Finder | Hidden files, the warning before an extension changes, and the view |

- The window shows only the items that VeinExplorer does not have. You select the parts to bring.
- VeinExplorer only reads the system. It changes nothing in Windows, in macOS or in your files.
- The import adds folders and tags, and removes none. The selected settings replace the settings of VeinExplorer.
- VeinExplorer cannot bring a Finder tag that has no color. The window shows the number of these files.
- The import makes a copy. If you change a tag in Finder later, do the import again.

### ⬆️ Updates

When VeinExplorer starts, it finds the newest [release](https://github.com/davidsmorais/vein/releases).

- **Windows:** VeinExplorer downloads the release, compares its checksum and asks you to restart. To approve each installation, set **Update automatically** to off in **Settings > About and updates**.
- **Linux:** Omavein tells you that a new version is available. Install it with your package manager.

When you start a new version for the first time, a window shows the changes.

### 🖱️ Drag and drop

You can drag files to a browser, a chat or other programs. You can also drag files from other programs to VeinExplorer. In the window, a drag moves files on the same drive and copies files to a different drive. Hold Shift to move, or Ctrl to copy.

If VeinExplorer fills the screen, start the drag and press Alt+Tab to go to the other window.

### 📌 Taskbar menu

Right-click VeinExplorer on the taskbar to open a bookmark, a recent folder or a new window. Folders open as tabs in the window that is open.

If the menu does not show the folders, set the recent items to on in **Settings > Personalization > Start** of Windows. Windows uses this setting for the taskbar menu of all programs.

### 🧩 The Windows menu in VeinExplorer

Right-click an item and point to **Show more options**. This submenu shows the entries that other programs add to the Windows menu, with their icons. Examples are your editor, Git Bash, archive tools and Send to. Pin an entry to show it in the first menu. To open the classic Windows menu, press Shift and right-click.

### 🏠 Your default file explorer

On Linux, use `./tools/install.sh --set-default` to open folders with Omavein.

On Windows, click **Make default** in **Settings > Integration**. This button sets the folders, Win+E, the file dialogs and the `vein` command together. You can also use these settings one at a time:

- **Open folders in Vein:** VeinExplorer opens folders, drives and the "Show in folder" command of browsers. "Show in folder" opens the folder, but it does not select the file. Windows Explorer continues to open Control Panel and other locations without a path.
- **Use for file dialogs:** a small VeinExplorer window opens when a program opens a file, saves a file or asks for a folder. Examples are the upload and the Save as dialogs of a browser.

In the small window you can also do these tasks:

- Type or paste a path, or more than one name between quotation marks.
- Paste a link to an image. VeinExplorer downloads the image and uses it as the file.
- Press Ctrl+V to use a copied image.
- Click **Screenshot** and drag a rectangle to capture a part of the screen.
- Click **Windows dialog** to change to the usual dialog.

VeinExplorer puts downloaded images and screenshots in `%TEMP%\VeinExplorer\uploads`. It deletes them after two days.

Some programs continue to use the Windows dialog. These are programs that an administrator started, programs that add controls to the dialog, and some old programs.

The button and the settings change the registry only for your user (`HKCU\Software\Classes`). The button also does these steps:

- It adds `%LOCALAPPDATA%\VeinExplorer\bin` to your user `PATH` (`HKCU\Environment`).
- It puts a `vein.cmd` file in that folder. The file starts VeinExplorer.
- It adds `vein.exe` to App Paths, so that the Run box finds the program.

Click **Remove** to undo all these steps. A terminal that is open keeps its initial `PATH`. To use `vein`, open a new terminal.

> [!IMPORTANT]
> Before you delete VeinExplorer, set these settings to off. Windows then uses the previous configuration.

### Other functions

- Select files with Ctrl, with Shift or with a rectangle.
- Copy, cut and paste files, also to and from Windows Explorer.
- Undo moves, copies, name changes and new folders.
- See changes in a folder immediately, because the folders refresh automatically.
- Open the tabs, the bookmarks and the settings of the last session. If there is more than one window, VeinExplorer keeps the tabs of the first window.
- Open the window with its last size and position. On Linux, VeinExplorer keeps only the size.

Deleted files go to the Recycle Bin. If a drive has no Recycle Bin, such as a network drive, VeinExplorer asks you before it deletes the files permanently. Press Ctrl+Z to restore deleted files. Press Ctrl+Y to delete them again.

## ⌨️ Keys

| Key | Function |
|---|---|
| Ctrl+T, Ctrl+W, Ctrl+Tab | Open a new tab, close the tab, go to the next tab |
| Ctrl+F | Search |
| Ctrl+L | Type a path |
| Ctrl+B | Add or remove the bookmark of this folder |
| Ctrl+D, F6 | Show two panes, go to the other pane |
| Ctrl+1 to Ctrl+4 | Show details, icons, large icons or columns |
| Ctrl+G | Change between the list and the icons |
| Ctrl+H, Alt+P | Show hidden files, show the details panel |
| Ctrl+Shift+F | Search the full computer |
| Ctrl+, | Open the settings |
| Ctrl+C, Ctrl+X, Ctrl+V | Copy, cut, paste |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+Shift+N, F2 | Make a new folder, change the name |
| Del, Shift+Del | Move to the Recycle Bin, delete permanently (VeinExplorer asks first) |
| Alt+Left, Alt+Right, Backspace | Go back, go forward, go up |
| Ctrl+Shift+C, Alt+Enter | Copy the path, show the properties |

## 🛠️ For developers

| Folder | Contents |
|---|---|
| `src/files/` | Entries, types of file, names, paths, sort order and the code that reads folders |
| `src/archives/` | The code that opens and extracts compressed folders |
| `src/operations/` | Copy, move, delete, change of name and undo |
| `src/workers/` | Tasks that do not run on the window thread: lists, search, images, file jobs and updates |
| `src/images/` | The code that decodes the previews |
| `src/state/` | The state of the window, its commands and messages, and the saved session |
| `src/layout/` | The geometry that the drawing code and the pointer code share |
| `src/actions/` | The functions of each click, key and drag |
| `src/handoff/` | The code that sends a file or a copy job to a different program |
| `src/shell_menu/` | The menu entries of Windows and other programs |
| `src/view/` | The drawing code: `toolbar/`, `panes/`, `overlays/`, `dialogs/` and the shared parts in `kit.blood` |
| `src/sidebar/` | The sidebar, with a folder for each section |
| `src/devices/` | The types of drive, their icons and their menu |
| `src/network/` | The form that connects a network drive, its addresses and its errors |
| `src/tags/` | Color tags: their state, menu and symbols |
| `src/system_import/` | The import from Windows Explorer and Finder |
| `src/home/` | The Home page |
| `src/inspector/` | The details panel |
| `src/settings/` | The settings panel, with a folder for each page |
| `src/theme/` | Themes, colors, `icons/` and the `backdrop/` |
| `src/picker/` | The small window of the Open and Save dialogs |
| `src/native/` | The native calls, which small C functions answer |
| `win/core/` | The code that the Windows files share, and the single instance |
| `win/files/` | Lists, drives, copy, deletion and the Recycle Bin |
| `win/desktop/` | Title bar, window size and position, clipboard, drag and drop, jump list and other programs |
| `win/network/` | The connection of network drives and the password dialog |
| `win/setup/` | The default file explorer, the updates and the configuration of Windows Explorer |
| `posix/` | The code that Linux and macOS share |
| `linux/` | The code for Linux only |
| `mac/core/` | The code that the macOS files share, and the functions that are not available on macOS |
| `mac/files/` | Drives, folder changes, copy, folder sizes and the Trash |
| `mac/desktop/` | Title bar, menus, colors, clipboard, drag and drop, icons and other programs |
| `mac/network/` | The connection of shared folders |
| `mac/setup/` | Updates and the configuration of Finder |
| `src/app/`, `src/main.blood` | The start, the main loop and the end of the program |
| `win/dialog/` | The code of the small window, and the DLL that other programs load for the Open and Save dialogs |
| `packaging/` | The files for the installers and packages of each system |
| `tests/` | Tests |

```powershell
blood test
./tools/build.ps1
```

To measure the time of each step that opens folders and images, use `blood run vein.bench.main -- FOLDER... PICTURE...`.

`blood build` also works, but the program then does not contain the Open and Save dialogs.

### Make a release

1. Add the entry of the version to `CHANGELOG.md`.
2. Set `version` in `package.blood` and `VERSION` in `src/app/cli.blood`.
3. Add the same entry to `src/settings/changelog/releases.blood`. Add its Spanish text to `spanish_news.blood` and its Russian text to `russian_news.blood`, in the same folder.
4. Commit the changes.
5. Add a tag to the commit. The tag is `v` and the version. For example, `v1.2.0`, or `v1.2.0-alpha.1` for a pre-release.
6. Push the commit and the tag.
7. Run this script with [PowerShell 7](https://github.com/PowerShell/PowerShell/releases). Sign in to the [GitHub CLI](https://cli.github.com) first:

```powershell
./tools/deploy.ps1
```

GitHub Actions builds `VeinExplorer.exe`, its installer and the macOS package from the tag. Then it adds them to the [release](https://github.com/davidsmorais/vein/releases) of that tag, with their checksums and the changelog. The script `tools/build-setup.ps1` makes the installer with [Inno Setup 6](https://jrsoftware.org/isinfo.php).

- **Forks:** push the tag to start the release. The tag can be on any branch.
- **Options:** use `-Tag` to select a different tag. Use `-DryRun` to do the checks without a release.
- **Second run:** if you run the script again, it replaces the files.
- **Pre-releases:** a version that contains `-` becomes a pre-release. The AUR does not get pre-releases.

The same script also starts the Arch Linux workflow. This workflow does these steps:

- It builds the Linux program and the AppImage (`omavein-<version>-linux-x86_64.tar.gz` and `Omavein-<version>-x86_64.AppImage`).
- It adds them to the same release.
- It updates the `vein-bin` package in the AUR, if the `AUR_SSH_PRIVATE_KEY` secret exists.

On Linux, use `./tools/deploy.sh [--tag TAG] [--dry-run]`. To publish `vein-bin` from your computer, add an SSH key to your AUR account and run `./tools/aur-publish.sh`.

VeinExplorer keeps its settings in these files:

- **Windows:** `%APPDATA%\VeinExplorer\session.json`
- **Linux:** `~/.config/omavein/session.json`
- **macOS:** `~/Library/Application Support/VeinExplorer/session.json`
