<div align="center">

<img src="docs/logo.png" alt="VeinExplorer logo" width="160">

# VeinExplorer

A blood-themed file explorer for Windows, Linux and macOS, written in [Blood](https://github.com/anomalyco/blood).

**Website:** [veinexplorer.bloodpkgs.org](http://veinexplorer.bloodpkgs.org/)

</div>

![A walk through VeinExplorer: details, icons, two panes, search, settings and the light theme](docs/tour.gif)
[![Listed on blood.so](https://blood.so/badges/davidsmorais--vein.svg)](https://blood.so/project/davidsmorais--vein/?utm_source=github&utm_medium=badge)

## ⚡ Fast with a lot of files

The same work in VeinExplorer and in Windows File Explorer, on the same computer. Each time is the average of three runs:

| Test | VeinExplorer | File Explorer | Difference |
|---|---:|---:|---:|
| Copy a folder of 20,011 files (153 MB) | **5.1 s** | 28.3 s | 5.6x faster |
| Send that folder to the Recycle Bin | **0.11 s** | 13.7 s | 123x faster |
| Delete that folder for good | **1.1 s** | 5.7 s | 5.1x faster |
| Find a file by its name in all of `C:` | **1.2 s** | 57.9 s | 47x faster |
| Open a folder of 1,000,000 files | **0.42 s** | 3.3 s | 7.7x faster |
| Copy 2,050 small files to a shared folder | **4.8 s** | 22.5 s | 4.7x faster |
| Extract a ZIP of 10,019 files | **16.8 s** | 49.8 s | 3.0x faster |
| Move 20,000 loose files within a drive | **19.9 s** | 37.0 s | 1.9x faster |
| Copy one file of 1 GB to a shared folder | **2.7 s** | 3.3 s | about the same |

**Copying 20,011 files:**

![Copying 20,011 files in both programs, side by side](docs/benchmark/copy.gif)

**Finding a file by its name in all of `C:`:**

![Searching the whole drive in both programs, side by side](docs/benchmark/find.gif)

The shared folder is on the same computer, so a real network will give other times. [All the recordings, every run and how it was measured](docs/benchmarks.md).

## 📦 Install

### Linux (Omarchy / Arch)

From the command line is the native way to open it:

On Linux it is called **Omavein**:

```sh
git clone https://github.com/davidsmorais/vein.git
cd vein
./tools/install.sh            # builds, then installs `omavein` to ~/.local/bin
omavein                       # opens the home folder (or your last session)
omavein ~/Downloads /tmp      # each folder opens in a tab; if a window is
                              # already open, they open there instead
omavein .                     # the current directory
omavein --help                # --version / -V works too (`vein` is kept as an alias)
```

To install without building, download `omavein-<version>-linux-x86_64.tar.gz`
from a [release](https://github.com/davidsmorais/vein/releases), and run the
installer inside. It works for your user alone, without sudo:

```sh
tar xzf omavein-*-linux-x86_64.tar.gz
./omavein-*-linux-x86_64/install.sh       # --set-default opens folders with it
./omavein-*-linux-x86_64/install.sh --uninstall
```

It puts the program in `~/.local`, adds it to the launcher, and adds
`~/.local/bin` to the `PATH` of bash, zsh or fish if it isn't there.

Releases also attach an AppImage, and the AUR package `vein-bin` installs the tarball. There
is also an Omarchy plugin — a bar droplet that opens your places in
Omavein — at [omarchy-plugin-omavein](https://github.com/davidsmorais/omarchy-plugin-omavein)
(`omarchy plugin add https://github.com/davidsmorais/omarchy-plugin-omavein`).

`install.sh` also installs a launcher entry (`Omavein` in your app
launcher, and "Open with" for folders). Add `--set-default` to make it the
default file explorer for folders (`xdg-mime` + `gio mime`); without sudo
it builds wgpu-native into a user namespace and points the binary at
`~/.local/wgpu-native` instead. It needs Blood 0.0.30, Clang 16+, and — because
Blood's Linux UI renderer needs it in a system include path — wgpu-native
v29, which the script downloads and installs into `/usr/local` with sudo
(an AUR `wgpu-native` in `/usr` works just as well). Runtime helpers are
the usual Omarchy ones: `wl-clipboard`, `zenity`, `xdg-utils`
(`--install-deps` installs them with pacman). It draws with
Vulkan, so the graphics card needs its Vulkan driver; without one,
`vulkan-swrast` draws with the processor.

![Omavein on CachyOS with Plasma](docs/linux.png)

Settings and the session live in `~/.config/omavein/session.json`
(`$XDG_CONFIG_HOME/vein` if set). Deleting sends files to the freedesktop
Trash (`~/.local/share/Trash`). Two Windows behaviours have no Linux
equivalent yet: dragging files out to / dropping files in from other
programs (Blood's Linux UI host exposes no drag-and-drop), and the
taskbar jump list.

### Windows

On Windows 10 or 11 (64-bit), download one of these from the [releases](https://github.com/davidsmorais/vein/releases):

- `VeinExplorer-<version>-setup.exe` installs it for your user, without an administrator. It adds the Start menu entry and the `vein` command, and it is uninstalled from the Windows settings. Your own settings stay.
- `VeinExplorer.exe` runs on its own, so you can move it anywhere and pin it to the taskbar.

They are not code-signed, so Windows may warn you the first time.

Without the installer, for the `vein` command in PowerShell or cmd, open **Settings > Integration** and choose **Make default**: that adds VeinExplorer to your user `PATH` as `vein` (a small `vein.cmd` in `%LOCALAPPDATA%\VeinExplorer\bin` that starts the real program). Open a new terminal afterwards, then `vein .` opens the folder the terminal is in, and `vein subfolder` works too.

### macOS

On a Mac with Apple silicon and macOS 14 or newer, download `VeinExplorer-<version>-macos-arm64.pkg` from the [releases](https://github.com/davidsmorais/vein/releases) and open it. It puts VeinExplorer in Applications and adds the `vein` command to new terminals. It isn't signed by an Apple developer, so macOS stops it the first time: open **System Settings > Privacy & Security** and choose **Open Anyway**.

To uninstall it, delete the app and `/etc/paths.d/VeinExplorer`.

To build it instead, you need the Xcode command line tools (`xcode-select --install`) and Blood 0.0.30:

```sh
git clone https://github.com/davidsmorais/vein.git
cd vein
blood pkg fetch
blood build --release -o build/vein
./tools/build-app.sh build/vein build    # wraps it into build/VeinExplorer.app
open build/VeinExplorer.app
./tools/build-pkg.sh build/vein build    # or the installer
```

It starts with the **System** theme, which looks like the rest of the Mac: its colours, light or dark as you have it, its accent colour and the real icons of folders and drives. **Settings > Appearance** has the blood-themed ones too.

![VeinExplorer on a Mac with the System theme](docs/macos.png)

The keys are the ones of Finder where it has them, such as ⌘↑ for up, ⌘⌫ for the Trash and ⌘I for Get Info. The menus at the top of the screen have them all, and open the settings (⌘,).

FTP drives can be read but not written, because that is all macOS does with them. These do not work on macOS yet: SSH drives, opening the Trash like a folder (undo does bring back what you deleted), being the default for folders and file dialogs, and installing updates by itself.

### Build it yourself on Windows

It takes a couple of minutes.

1. Install the tools Blood needs to build on Windows 10 or 11 (64-bit):
   - [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with **Desktop development with C++**. That includes the Windows SDK.
   - [LLVM](https://github.com/llvm/llvm-project/releases) 16 or newer, for `clang` and `lld-link`.
2. Install Blood 0.0.30 from its [releases page](https://github.com/anomalyco/blood/releases). Open a new terminal and check it:

   ```powershell
   blood --version
   ```

3. Get the code and build it, with [PowerShell 7](https://github.com/PowerShell/PowerShell/releases):

   ```powershell
   git clone https://github.com/davidsmorais/vein.git
   cd vein
   blood pkg fetch
   ./tools/build.ps1
   ```

4. Run it, with a folder to open if you like:

   ```powershell
   .\build\VeinExplorer.exe C:\Users
   ```

## ✨ Features

### 🖼️ Image previews

Rest the pointer on an image to see it larger, never stretched. How large depends on the monitor the window is on. Works with PNG, JPEG, GIF, WebP, BMP, TIFF, TGA and SVG.

![A preview of a photo over the file list](docs/preview.png)

### 🔍 Search

Press Ctrl+F or use the box in the top right corner. The current folder filters as you type, then matches from every folder below it stream in.

![Search results from several folders](docs/search.png)

### 🗜️ Compressed folders

Double-click a zip, 7z, rar, tarball, iso or similar file and browse inside it like a folder, nested compressed folders included. Extract from there — everything, or just what you selected — here beside the archive or into a folder you choose. Right-clicking a compressed folder outside one offers the same: extract it into a folder of its own name, or pick the destination. Archives are read-only inside VeinExplorer, and an extraction stops rather than replace a file that is already there.

Listing and extracting run through an archive tool found on the system: `bsdtar` or `tar` (libarchive — Windows ships `tar` itself) or 7-Zip. Encrypted archives cannot be opened.

### 🩸 An icon for every kind of file

On Windows and macOS, files carry the icon of the program that opens them. Files without one, and every file on Linux, are droplets with their own colour and symbol for images, video, audio, documents, code, archives and more. **Settings > Appearance** can make them all droplets. Folders drip.

![The icon view](docs/icons.png)

### 🪜 Columns

Press Ctrl+4 to see the folders on the way side by side, and next to them what the selected folder holds. Walk with the arrow keys or click in any column.

### 🪟 Tabs and two panes

Open as many tabs as you like, or put two folders side by side and drag between them.

![Two folders side by side](docs/panes.png)

### 💧 Bookmarks

Click the droplet next to the path bar to bookmark the folder you are in. Every folder in the list has one too when you point at it. Bookmarks sit at the top of the sidebar. If you prefer a star, change the mark in **Settings > Appearance**.

### 🏷️ Colour tags

Right-click files or folders and choose **Tags** to mark them with one or more colours. The dots show beside the name, and each colour in use has a page in the sidebar with everything that carries it. Tags follow what you rename or move in VeinExplorer. They are kept in its own settings, so other programs don't see them.

### 🔌 Devices and network drives

The sidebar and the Home page separate internal, external and network drives, and the list refreshes when one comes or goes. Right-click a drive and choose **Change icon** to give it another one.

Press **+** beside **Devices** to connect a shared folder (SMB), or an SSH, WebDAV or FTP server. Only the kinds this computer can use are listed:

| | Windows | Linux | macOS |
|---|---|---|---|
| Shared folder (SMB) | Always | `gio` with gvfs and its `smb` part | Always |
| SSH | [rclone](https://rclone.org/downloads/) and [WinFsp](https://winfsp.dev/rel/) | `gio` with gvfs | Not yet |
| WebDAV, over https | The same | The same | Always |
| FTP | The same | The same | Read only |

- The window keeps the connections you made, to open them again with one click. It can keep their passwords too, in the safe store of the system: the Credential Manager of Windows, the Keychain of macOS or the keyring of Linux. Otherwise the password is asked for each time and not kept.
- The first time you connect to an SSH server, VeinExplorer shows its key and asks whether you trust it. If the key changes later, it refuses to connect. On Linux, connect once with `ssh` first so that the system knows the key.
- On Windows, SSH, WebDAV and FTP drives last until you disconnect them or restart the computer.
- Plain FTP sends the password and the files unencrypted. Use it only on networks you trust.

### 🎨 Themes and background

The gear opens settings. Pick Dark, Darker or Light. On Linux, **Omarchy** follows your current Omarchy theme live, and on macOS **System** follows the look of the Mac. Keep the dithered drawing, choose your own picture or turn the background off. See [Settings](#%EF%B8%8F-settings) for the rest.

- **Drawing:** a drop of blood, a beating heart or the circulatory system. Switch the animation on to see it move. It rests while the window is not focused.
- **Your pictures:** the ones you choose are kept to pick again. If one was moved or deleted, VeinExplorer says so and goes back to the drawing.
- **Accent colour:** Blood, six other presets, or whatever the system is using (Windows and macOS). The **RGB** button mixes any other. Keep up to three of your own as favourites, or put one in the place of a preset.
- **Background and icon colour:** both follow the accent (**Auto**) until you pick another.
- **Window opacity** (Windows and macOS)**:** fades the whole window, text included.
- **Background opacity** (Windows only)**:** blurs what is behind the window through the backgrounds and leaves the text solid. Windows shows a solid colour while the window is not focused, or when transparency effects are off.
- **Sidebar width:** drag its right edge, and double-click the edge to reset it.

![The settings panel](docs/settings.png)

| Darker | Light | Your own picture |
|---|---|---|
| ![Darker theme](docs/darker.png) | ![Light theme](docs/light.png) | ![A custom background](docs/background.png) |

### ⚙️ Settings

Ctrl+, opens them. Every page marks what you changed and can go back to how it was, and the box at the top finds a setting by its name.

- **Browsing, Tabs and windows, Sidebar and Home:** hidden files, folder sizes, what a new tab shows, which parts the Home page has, and a hidden sidebar that comes out when the pointer rests at the edge of the window.
- **File operations:** jobs on the same drive wait for each other, and jobs on different drives run at once. **Verify after copying** reads every copy again and compares it with the original. You can also be asked before something goes to the bin or changes its extension, and choose what dragging does.
- **Search** and **Right-click menu:** how deep a search looks, and which entries the menu has.
- **Integration:** the default file manager, and other programs that take over a job from VeinExplorer:
  - **Preview program for Quick Look:** the space bar starts it with the selected file, as in `program.exe {file}`. For a program that listens on a pipe, write `pipe:\\.\pipe\name message {file} || program.exe`; the program after the bars starts when nobody listens.
  - **External copy program:** gets every copy and move, as in `program.exe {op} {sources} {dest}`.

### 🌐 English and Spanish

**Settings > General** has the language of the window.

### ⬆️ Updates

VeinExplorer looks for a newer [release](https://github.com/davidsmorais/vein/releases) when it opens. On Windows it downloads it, checks it against the release's checksum and offers to restart; turn **Update automatically** off under **Settings > About** to be asked first. Omavein says when one is out and leaves installing to your package manager. The first run of a new version shows what changed.

### 🖱️ Drag and drop

Drag files out to a browser, a chat or any other program, and drop files in from them. Inside the window, files move within a drive and copy between drives. Hold Shift to move or Ctrl to copy.

If VeinExplorer fills the screen, start dragging and press Alt+Tab to reach the other window.

### 📌 Taskbar menu

Right-click VeinExplorer on the taskbar to jump to a bookmark or a folder you opened lately, or to open a new window. Folders open as a tab in the window you already have.

If the folders are missing, turn on recent items in Windows under **Settings > Personalization > Start**. Windows uses that switch for every app's taskbar menu.

### 🧩 The Windows menu, inside this one

Right-click and point at **Show more options** for what other programs add to Windows' own menu: your editor, Git Bash, archive tools, Send to and the rest, with their icons. Pin the ones you use to have them in the first menu. Shift+right-click opens the classic Windows menu itself.

### 🏠 Your default file app

On Linux, `./tools/install.sh --set-default` does this for folders. On Windows, the **Make default** button under **Settings > Integration** does it all at once: folders, Win+E, file dialogs and the `vein` command in a terminal (see above). The switches under it pick one part at a time:

- **Open folders in Vein:** folders, drives and "Show in folder" in browsers open here. Control Panel and other places without a path still open in Explorer.
- **Use for file dialogs:** programs that open or save a file, or ask for a folder, get a small VeinExplorer window. A browser's upload and Save as are examples.

In that small window you can also:

- Type or paste a path, or several names in quotes.
- Paste a link to an image. It is downloaded and used as the file.
- Press Ctrl+V to use a copied image, or **Screenshot** to drag a box around part of the screen.

Downloaded images and screenshots go to `%TEMP%\VeinExplorer\uploads` and are removed after two days. The **Windows dialog** button switches to the usual dialog.

Programs run as administrator, programs that add their own controls to the dialog and some very old ones keep the Windows dialog. "Show in folder" opens the folder but does not select the file.

The button and the switches change the registry for your user only (`HKCU\Software\Classes`). The button also puts `%LOCALAPPDATA%\VeinExplorer\bin` on your user `PATH` (`HKCU\Environment`), drops a `vein.cmd` there that starts VeinExplorer wherever it lives, and registers `vein.exe` under App Paths so the Run box finds it too; **Remove** takes all of that back off. Turning a switch off brings back whatever was set before, so do that before you delete VeinExplorer. Already-open terminals keep the `PATH` they started with — open a new one to use `vein`.

### And the rest

- Select with Ctrl, Shift or by dragging a box
- Copy, cut and paste, also to and from Windows Explorer
- Undo for moves, copies, renames and new folders
- Folders refresh by themselves when something changes
- Tabs, bookmarks and settings come back next time
- With several windows open, the tabs of the first one are the ones that come back

Deleting uses the Recycle Bin. Where there is none, as on network drives, it asks before deleting for good. Ctrl+Z brings back what you deleted, and Ctrl+Y does it again.

## ⌨️ Keys

| Key | Does |
|---|---|
| Ctrl+T, Ctrl+W, Ctrl+Tab | New tab, close tab, next tab |
| Ctrl+F | Search |
| Ctrl+L | Type a path |
| Ctrl+B | Bookmark this folder, or remove the bookmark |
| Ctrl+D, F6 | Two panes, switch pane |
| Ctrl+1 to Ctrl+4 | Details, icons, large icons, columns |
| Ctrl+G | List or icons |
| Ctrl+H, Alt+P | Show hidden files, show details |
| Ctrl+Shift+F | Search the whole computer |
| Ctrl+, | Settings |
| Ctrl+C, Ctrl+X, Ctrl+V | Copy, cut, paste |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+Shift+N, F2 | New folder, rename |
| Del, Shift+Del | Recycle Bin, delete permanently (asks first) |
| Alt+Left, Alt+Right, Backspace | Back, forward, up |
| Ctrl+Shift+C, Alt+Enter | Copy as path, properties |

## 🛠️ For developers

| Folder | Holds |
|---|---|
| `src/files/` | Entries, kinds of file, names, paths, sorting and reading folders |
| `src/archives/` | Browsing and extracting compressed folders |
| `src/operations/` | Copy, move, delete, rename and undo |
| `src/workers/` | What runs off the window's thread: listing, search, pictures, file jobs, updates |
| `src/images/` | Decoding previews |
| `src/state/` | The state of the window, its commands and messages, and the saved session |
| `src/layout/` | Geometry shared by drawing and hit testing |
| `src/actions/` | What every click, key and drag does |
| `src/handoff/` | Giving a file or a copy to another program of your choice |
| `src/shell_menu/` | The entries Windows and other programs add to the menu |
| `src/view/` | Drawing: `toolbar/`, `panes/`, `overlays/`, `dialogs/` and the shared pieces in `kit.blood` |
| `src/sidebar/` | The sidebar, with a folder for each section |
| `src/devices/` | Kinds of drive, their icons and their menu |
| `src/network/` | The form that connects a network drive, its addresses and errors |
| `src/tags/` | Colour tags: their state, menu and dots |
| `src/home/` | The Home page |
| `src/inspector/` | The panel with details of what is selected |
| `src/settings/` | The settings panel, with a folder for each page |
| `src/theme/` | Themes, colours, `icons/` and the `backdrop/` |
| `src/picker/` | The small window for Open and Save dialogs |
| `src/native/` | The native calls, answered by small C helpers |
| `win/core/` | What the Windows helpers share, and the single instance |
| `win/files/` | Listing, drives, copying, deleting and the Recycle Bin |
| `win/desktop/` | Title bar, clipboard, drag and drop, jump list, other programs |
| `win/network/` | Connecting and disconnecting network drives, and asking for their passwords |
| `win/setup/` | Being the default explorer, and updates |
| `posix/` | The helpers that Linux and macOS share |
| `linux/` | The helpers only Linux needs |
| `mac/core/` | What the macOS helpers share, and the calls macOS has no answer for yet |
| `mac/files/` | Drives, watching, copying, folder sizes and the Trash |
| `mac/desktop/` | Title bar, menus, colours, clipboard, drag and drop, icons, other programs |
| `mac/network/` | Connecting shared folders |
| `mac/setup/` | Updates |
| `src/app/`, `src/main.blood` | Starting up, the main loop and shutting down |
| `win/dialog/` | The picker window's helpers, and the DLL other programs load in place of the Open and Save dialogs |
| `packaging/` | What the installers and packages of each system are made of |
| `tests/` | Tests |

```powershell
blood test
./tools/build.ps1
```

`blood run vein.bench.main -- FOLDER... PICTURE...` times what opening them takes, stage by stage.

`blood build` works too, but leaves out the Open and Save dialogs.

### Releasing

Add the version's entry to `CHANGELOG.md`, set `version` in `package.blood` and `VERSION` in `src/app/cli.blood`, add the same entry to `src/settings/changelog/releases.blood` and its Spanish to `spanish_news.blood` beside it, commit, tag that commit with `v` and the version (`v1.2.0`, or `v1.2.0-alpha.1` for a pre-release) and push both. Then run this with [PowerShell 7](https://github.com/PowerShell/PowerShell/releases) and the [GitHub CLI](https://cli.github.com) signed in:

```powershell
./tools/deploy.ps1
```

GitHub Actions builds `VeinExplorer.exe`, its installer and the macOS package from the tag and attaches them to that tag's [release](https://github.com/davidsmorais/vein/releases), with their checksums and the changelog. The installer is made by `tools/build-setup.ps1` with [Inno Setup 6](https://jrsoftware.org/isinfo.php). In a fork, pushing the tag is enough, and it can be on any branch. Use `-Tag` to pick another tag and `-DryRun` to check without publishing. Running it again replaces the files. A version with a `-` is published as a pre-release, and stays out of the AUR.

The same deploy also starts the Arch Linux workflow, which builds the Linux binary and AppImage (`Omavein-<version>-x86_64.AppImage`, `omavein-<version>-linux-x86_64.tar.gz`), attaches them to the same release, and — when the `AUR_SSH_PRIVATE_KEY` secret is set — updates the `vein-bin` package on the AUR. On Linux use the equivalent `./tools/deploy.sh [--tag TAG] [--dry-run]`; to publish `vein-bin` from your machine instead, register an SSH key on your AUR account and run `./tools/aur-publish.sh`.

Settings live in `%APPDATA%\VeinExplorer\session.json` on Windows, `~/.config/omavein/session.json` on Linux and `~/Library/Application Support/VeinExplorer/session.json` on macOS.
