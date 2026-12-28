# Omavein — Omarchy plugin

Open your places in [Omavein](https://github.com/davidsmorais/vein), the
blood-themed file explorer for Omarchy, straight from the bar. This plugin
is a thin launcher (a bar widget plus a places panel); the explorer itself
is the separate native `omavein` binary.

## Install

1. Install the binary first — one of:

   ```sh
   yay -S vein-bin          # AUR binary package
   # or build from source:
   git clone https://github.com/davidsmorais/vein.git && cd vein && ./tools/install.sh
   # or download the AppImage from the GitHub release and put it on PATH as `omavein`
   ```

   Check it works: `omavein --version`

2. Install the plugin:

   ```sh
   omarchy plugin add https://github.com/davidsmorais/omarchy-plugin-omavein
   omarchy plugin enable io.github.davidsmorais.omavein
   ```

   A droplet (🩸) appears in the bar. Click it to open the places panel,
   then pick a folder — Omavein opens it (as a tab, if it's already running).

## Removal

```sh
omarchy plugin disable io.github.davidsmorais.omavein
omarchy plugin remove io.github.davidsmorais.omavein
```

To remove the binary too: `sudo pacman -R vein-bin` (AUR install), or delete
`~/.local/bin/omavein` and the `vein` alias (source install). Omavein's
settings live in `~/.config/omavein/` and can be deleted with it.

## Dependencies

- `omavein` binary on PATH (see above; AUR `vein-bin` pulls the rest)
- Omarchy shell (Quickshell) — the plugin's bar widget and panel

## Development

The plugin source is mirrored from the `vein` repository at
`packaging/omarchy-plugin/`. To hack locally, symlink this folder into
`~/.config/omarchy/plugins/io.github.davidsmorais.omavein`, validate with
`omarchy plugin validate <folder>`, and reload the shell.
