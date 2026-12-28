<div align="center">

<img src="docs/logo.png" alt="VeinExplorer logo" width="160">

# VeinExplorer

A blood-themed file explorer for Windows, written in [Blood](https://github.com/anomalyco/blood).

</div>

![VeinExplorer showing a folder, with the dithered blood drop behind the list](docs/main.png)

## 📦 Install

Download `VeinExplorer.exe` from the [latest release](https://github.com/davidsmorais/vein/releases/latest) and run it, on Windows 10 or 11 (64-bit). It runs on its own, so you can move it anywhere and pin it to the taskbar. It is not code-signed, so Windows may warn you the first time.

### Build it yourself

It takes a couple of minutes.

1. Install the tools Blood needs to build on Windows 10 or 11 (64-bit):
   - [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with **Desktop development with C++**. That includes the Windows SDK.
   - [LLVM](https://github.com/llvm/llvm-project/releases) 16 or newer, for `clang` and `lld-link`.
2. Install Blood 0.0.25 from its [releases page](https://github.com/anomalyco/blood/releases). Open a new terminal and check it:

   ```powershell
   blood --version
   ```

3. Get the code and build it:

   ```powershell
   git clone https://github.com/davidsmorais/vein.git
   cd vein
   blood pkg fetch
   mkdir build
   blood build -o build/VeinExplorer.exe
   ```

4. Run it, with a folder to open if you like:

   ```powershell
   .\build\VeinExplorer.exe C:\Users
   ```

## ✨ Features

### 🖼️ Image previews

Rest the pointer on an image to see it at up to 500 x 500, never stretched. Works with PNG, JPEG, GIF, WebP, BMP and SVG.

![A 500 by 500 preview of a photo over the file list](docs/preview.png)

### 🔍 Search

Press Ctrl+F or use the box in the top right corner. The current folder filters as you type, then matches from every folder below it stream in.

![Search results from several folders](docs/search.png)

### 🩸 An icon for every kind of file

Folders drip. Files are droplets, with their own colour and symbol for images, video, audio, documents, code, archives and more.

![The icon view](docs/icons.png)

### 🪟 Tabs and two panes

Open as many tabs as you like, or put two folders side by side and drag between them.

![Two folders side by side](docs/panes.png)

### 💧 Bookmarks

Click the droplet next to the path bar to bookmark the folder you are in. Every folder in the list has one too when you point at it. Bookmarks sit at the top of the sidebar.

### 🎨 Themes and background

The gear opens settings. Pick Dark, Darker or Light, and keep the dithered drop, choose your own picture or turn the background off.

![The settings panel](docs/settings.png)

| Darker | Light | Your own picture |
|---|---|---|
| ![Darker theme](docs/darker.png) | ![Light theme](docs/light.png) | ![A custom background](docs/background.png) |

### 🖱️ Drag and drop

Drag files out to a browser, a chat or any other program, and drop files in from them. Inside the window, files move within a drive and copy between drives. Hold Shift to move or Ctrl to copy.

If VeinExplorer fills the screen, start dragging and press Alt+Tab to reach the other window.

### 📌 Taskbar menu

Right-click VeinExplorer on the taskbar to jump to a bookmark or a folder you opened lately, or to open a new window. Folders open as a tab in the window you already have.

If the folders are missing, turn on recent items in Windows under **Settings > Personalization > Start**. Windows uses that switch for every app's taskbar menu.

### And the rest

- Select with Ctrl, Shift or by dragging a box
- Copy, cut and paste, also to and from Windows Explorer
- Undo for moves, copies, renames and new folders
- Folders refresh by themselves when something changes
- Tabs, bookmarks and settings come back next time
- With several windows open, the tabs of the first one are the ones that come back

Deleting uses the Recycle Bin. Ctrl+Z does not bring deleted files back, so restore those from the bin.

## ⌨️ Keys

| Key | Does |
|---|---|
| Ctrl+T, Ctrl+W, Ctrl+Tab | New tab, close tab, next tab |
| Ctrl+F | Search |
| Ctrl+L | Type a path |
| Ctrl+B | Bookmark this folder, or remove the bookmark |
| Ctrl+D, F6 | Two panes, switch pane |
| Ctrl+G | List or icons |
| Ctrl+H | Show hidden files |
| Ctrl+, | Settings |
| Ctrl+C, Ctrl+X, Ctrl+V | Copy, cut, paste |
| Ctrl+Z | Undo |
| Ctrl+Shift+N, F2 | New folder, rename |
| Del, Shift+Del | Recycle Bin, delete permanently (asks first) |
| Alt+Left, Alt+Right, Backspace | Back, forward, up |
| Ctrl+Shift+C, Alt+Enter | Copy as path, properties |

## 🛠️ For developers

| File | Holds |
|---|---|
| `model.blood` | Entries, sorting, path helpers |
| `icons.blood`, `theme.blood` | Droplet icons, colours, the dithered drop |
| `ops.blood` | Copy, move, delete, undo |
| `worker.blood` | Background listing, search and image decoding |
| `state.blood` | Window state and geometry |
| `update.blood` | What every click, key and drag does |
| `view.blood` | Drawing |
| `native.blood`, `win/vein_win.c` | Windows calls, through a small C helper |

```powershell
blood test
```

### Releasing

Add the version's entry to `CHANGELOG.md`, set `version` in `package.blood`, commit, tag that commit with the version and push both. Then run this with [PowerShell 7](https://github.com/PowerShell/PowerShell/releases) and the [GitHub CLI](https://cli.github.com) signed in:

```powershell
./tools/deploy.ps1
```

GitHub Actions builds `VeinExplorer.exe` from the tag and attaches it to that tag's [release](https://github.com/davidsmorais/vein/releases), with its checksum and the changelog. Use `-Tag` to pick another tag and `-DryRun` to check without publishing. Running it again replaces the files.

Settings live in `%APPDATA%\VeinExplorer\session.json`.
