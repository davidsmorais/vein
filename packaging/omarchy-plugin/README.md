# Omavein plugin for Omarchy

This plugin opens your folders in [Omavein](https://github.com/davidsmorais/vein) from the bar.
Omavein is a file explorer with a blood theme for Omarchy. The plugin is a bar widget with a list
of folders. It does not contain the file explorer. Install the `omavein` program separately.

## Install

1. Install the program. Use one of these methods:

   ```sh
   yay -S vein-bin          # installs the AUR package
   # builds the program from the source code:
   git clone https://github.com/davidsmorais/vein.git && cd vein && ./tools/install.sh
   # or download the AppImage from the GitHub release and put it on the PATH as `omavein`
   ```

2. Make sure that the program works: `omavein --version`

3. Install the plugin:

   ```sh
   omarchy plugin add https://github.com/davidsmorais/omarchy-plugin-omavein
   omarchy plugin enable io.github.davidsmorais.omavein
   ```

The bar shows a blood drop (🩸). Click the drop to open the list, and then select a folder. Omavein
opens the folder. If Omavein is open, the folder opens in a new tab.

## Uninstall

```sh
omarchy plugin disable io.github.davidsmorais.omavein
omarchy plugin remove io.github.davidsmorais.omavein
```

To uninstall the program also, use one of these methods:

- **AUR package:** use `sudo pacman -R vein-bin`.
- **Build from the source code:** delete `~/.local/bin/omavein` and the `vein` alias.

Omavein keeps its settings in `~/.config/omavein/`. You can delete this folder.

## Dependencies

- The `omavein` program on the PATH. The AUR package `vein-bin` installs the other dependencies.
- The Omarchy shell (Quickshell), for the bar widget and the panel of the plugin.

## Development

The source code of the plugin is a copy of `packaging/omarchy-plugin/` in the `vein` repository. To
change the plugin on your computer:

1. Make a symbolic link from this folder to `~/.config/omarchy/plugins/io.github.davidsmorais.omavein`.
2. Examine the plugin with `omarchy plugin validate <folder>`.
3. Load the shell again.
