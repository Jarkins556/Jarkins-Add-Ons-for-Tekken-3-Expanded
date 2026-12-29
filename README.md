# Jarkins — add-ons for Tekken 3 Expanded

An add-on pack for **Tekken 3 Expanded**: costume packs for the stock fighters and the guest
characters, and tools for Practice and real matches, all on the Expanded's own select screen.

It installs with one `git clone` into `addons\jarkins`, or from the release zip: one folder in
`addons\`, one setup window, read by the Expanded's own build. It sits beside TMST (or any
other add-on) without touching it.

Current release: **alpha 0.4.2** — [download it and read the notes](https://github.com/Jarkins556/Jarkins-Add-Ons-for-Tekken-3-Expanded/releases).

| Mod | Feature | What it does |
| --- | --- | --- |
| **Jarkins Lab** | Input Display | Your last few inputs, along the bottom of Practice, in the move list's notation. |
| | Damage Readouts | The combo counter, its damage and the exact health left, in real matches, drawn in the game's own HUD lettering. |
| | HUD Colours | Paint the fight's own HUD in any of 30 colours, one setting at a time or all at once. |
| | Fun Toggles | 1-hit K.O., damage multiplier, health multiplier and turbo. Each one stays off until you turn it on. |
| **Skin Mods** | Stock outfits | 23 packs that repaint a normal fighter's costume. One switch per pack. |
| | Guest outfits | 16 packs that give a guest character a costume of its own. One switch per pack. |
| | Costume gallery | Hold `L1` on the select screen to see every pack's card. Each add-on card lists as an EXTRA COSTUME, so the game's own costumes stay as they are. A guest's card also answers to that guest's key on the same screen. |
| | Skin previews | `skin-previews.html` in the add-on folder shows every pack's gallery card and costume name on one page. It lists the approved packs in the download, and every build refreshes it. |
| **Selector Costume Names** | Costume names | On TMST's Skin Selector panel, every row shows its costume name instead of `EXTRA 1`, `T3 1` and so on: the stock and Jarkins outfits by name, and the T3, TTT and LEGACY outfits from the add-on's own list. Needs TMST's Skin Selector. |

More mods are planned — dummy settings, combo trials, frame data, replays and others. They are
not in the download yet.

## What changed in 0.4.2

- **Skin previews are now in the download.** `skin-previews.html` in the add-on folder shows every pack's L1 gallery card with its costume name under it, grouped by fighter. Open it in any web browser. It lists only the approved packs the download carries, and every build refreshes it from the gallery cards in the folder.
- **Setup now finishes a copy that a failed 0.4.0 setup left half-patched (issue #7).** On Tekken 3 Expanded 1.7.0, Jarkins 0.4.0 wrote two guest hooks into the game's own `src\` but not the 1.7.0 source they call, so the build stopped with "call to undeclared function 'tekken3_ttt1_guest_files_changed'". Setup now writes this release's `core-src\` over that leftover, so the build goes through. You do not need to extract Tekken 3 Expanded again.
- **Setup adds the guest costume hook only where the game's source can take it.** It changes the catalog only when the source declares and defines the hook the new code calls. If an older release already wrote that hook into a source without it, setup takes it back out. Any other game source is left as it is, and the add-on still links.
- **Everything from 0.4.1 is still here:** Tekken 3 Expanded 1.7.0 support, Selector Costume Names, the skin and guest art fixes (the corrected fold, the nine Yoshimitsu P4 outfits, BONE DEMON, GOO ANGEL, UNKNOWN and HUMAN), the four new guest names and the game-file backups.

**Known problems with TMST 1.2.5** (they are on TMST's side, not in this add-on): the full list is in the [0.4.0 release notes](https://github.com/Jarkins556/Jarkins-Add-Ons-for-Tekken-3-Expanded/releases/tag/v0.4.0). Jarkins 0.4.2 works with TMST 1.2.5's Skin Selector.

## Requirements

- **Tekken 3 Expanded 1.7.0 or newer** — [download the latest release](https://github.com/omarma/tekken3-expanded/releases/latest) — already set up once: its own `Setup Tekken 3.cmd` run to the end, so `.setup\` exists and the game has started at least once.
- **TMST is optional.** Install TMST, both, or neither: nothing else here needs it, and neither folder touches the other. Selector Costume Names needs TMST's Skin Selector package (`tmst.ui.skin-selector`) switched on.
- **No game data is included** — no disc image, no BIOS, no artwork, and no costume atlas or model. A pack's own files are written back from your own copy of the game when the add-on is set up.

## Install

This repository's root **is** the add-on folder, so a clone into `addons\jarkins` is already an install — no copying, no unzipping.

1. Open a terminal in the Expanded's own folder and clone this repository into `addons\jarkins`:
   ```
   git clone https://github.com/Jarkins556/Jarkins-Add-Ons-for-Tekken-3-Expanded.git addons/jarkins
   ```
   No git? Take the release zip instead and drag the `jarkins` folder out of it into `addons\`. Then `git pull` is how you update.
2. Open `addons\jarkins` and run **`Setup Jarkins.cmd`** → **Install & play**. The first build takes a few minutes; your mod switches and game data stay. Then **Play** opens the launcher.
3. Launcher → **Mods** → **Jarkins** → tick what you want, then restart the game (the mods read their switches at launch).

The folder must be named `jarkins` and must sit at `<Tekken 3 Expanded>\addons\jarkins` — not inside another add-on's folder, not in the game's root. A clone without the target folder takes the repository's name, so always name it.

The setup window also changes two things in the Expanded, once each, and only when it
recognises what it finds:

- one line in `game.toml` — `mod_function_entry_funcs = ["0x8003D6B0"]` under `[recompiler]`, the HUD routine the damage readouts draw at (the game generates again once, a minute or two);
- the game's own source: `src\tekken3_native_moves.c` takes the add-on's patch, and the 1.7.0 `src\` files the hooks live in are written from `core-src\`. Both go only onto a copy the add-on knows — the stock one, the half-patched copy a failed 0.4.0 setup left, or the one it already wrote. A file it does not know is reported in the window and left alone.

Before it changes a game file, the setup saves a copy in `addons\jarkins\workspace\game-backup`. A failed build puts the files back itself; `setup\jarkins_install.py --restore` does the same later.

## Update / uninstall

- **Update (git install):** `git -C addons\jarkins pull`, then run **`Setup Jarkins.cmd`** → **Update & play**. The Mods page keeps your switches (`mods\state.toml`).
- **Update (zip install):** delete `addons\jarkins`, drag the new folder in, run **Update & play**. The Mods page keeps your switches (`mods\state.toml`).
- **Uninstall:** close the game, delete `addons\jarkins`, run **Update & play**. The game is back to what it was and your other add-ons' switches stay. The `game.toml` line and the changes in the game's source stay too and do nothing without the add-on; delete the line for a byte-identical `game.toml`.

## What is in the folder

| File | What it is |
| --- | --- |
| `README.txt` | the player guide: install, uninstall, troubleshooting |
| `Setup Jarkins.cmd` | what you double-click after dragging the folder in |
| `setup\jarkins_install.py` | the installer window it opens |
| `addon.cmake` | read by the Expanded's build: links the C sources, stages the packages |
| `src\` | the C sources — overlay, input display, damage readouts, HUD colours, skin and guest packs, selector costume names |
| `core-src\` | the game's own 1.7.0 sources the add-on's hooks live in, and the two `src\` shapes it may write them over |
| `mods\` | the packages the Mods page lists: `jarkins.lab`, `jarkins.selector-names`, the skin packs, the guest packs, the gallery cards |
| `data\` | the bindings the add-on reads: which pack a guest's gallery card installs, which key picks which costume, and the T3, TTT and LEGACY names for TMST's Skin Selector |

When something goes wrong, `addons\jarkins\workspace\setup.log` and `.setup\setup.log` in the Expanded say why — attach them to a report.

Tekken 3 and all its characters are trademarks of Bandai Namco Entertainment Inc. This is a fan-made, non-commercial add-on, not affiliated with or endorsed by it. No game data is included or distributed by it.
