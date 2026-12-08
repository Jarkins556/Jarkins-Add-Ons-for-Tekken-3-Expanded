# Jarkins — add-ons for Tekken 3 Expanded

An add-on pack for **Tekken 3 Expanded**: costume packs for the stock fighters and the guest
characters, and a training overlay for Practice and real matches, all on the Expanded's own
select screen.

It installs the way every Expanded add-on does — one folder in `addons\`, one setup window —
and it sits beside TMST (or any other add-on) without touching it.

| Mod | What it does |
| --- | --- |
| **Jarkins Lab** | **Input Display** — the last few inputs, along the bottom of Practice, in the move list's notation. **Damage Readouts** — the combo counter, its damage and the exact health left, in real matches. **Fun Toggles** — 1-hit K.O., damage multiplier, health multiplier and turbo, each off until you turn it on. |
| **Skin Mods** | One switch per costume pack. A pack repaints a stock fighter's costume, or supplies a guest character's own costume, and carries its card for the select screen's costume gallery (hold `L1` there), where it lists as an EXTRA COSTUME. A guest's pack also answers to its own key on that screen. |

The training tools still to come — dummy settings, combo trials, frame data, replays — are not
in the download yet.

## Requirements

- **Tekken 3 Expanded 1.6.0 or newer** (add-on hook API 1) — [download the latest release](https://github.com/omarma/tekken3-expanded/releases/latest) — set up once already: its own `Setup Tekken 3.cmd` run to the end, so `.setup\` exists and the game has started at least once.
- **Works alongside TMST's add-ons without requiring them.** Install TMST, both, or neither: nothing in this pack needs it, and neither folder touches the other. A mod that ever does need one will say so here, on that mod, once it is added.
- **No game data is included** — no disc image, no BIOS, no artwork, and no costume atlas or model. A pack's own files are written back from your own copy of the game when the add-on is set up. You bring your own Tekken 3 disc through the Expanded.

## Install

1. Download this repository (**Code → Download ZIP**) or take the release.
2. Drag the `jarkins` folder into the Expanded's own `addons` folder, so it lands at `<Tekken 3 Expanded>\addons\jarkins`. Not inside another add-on's folder, not in the game's root. Don't rename it.
3. Open `addons\jarkins` and run **`Setup Jarkins.cmd`** → **Install & play**. First build takes a few minutes; your mod switches and game data stay. Then **Play** opens the launcher.
4. Launcher → **Mods** → **Jarkins** → tick what you want, then restart the game (the mods read their switches at launch).

The setup window also sets up two things in the Expanded, once each, and only when they are
missing:

- one line in `game.toml` — `mod_function_entry_funcs = ["0x8003D6B0"]` under `[recompiler]`, the HUD routine the damage readouts draw at (the game generates again once, a minute or two);
- **the game's own source** — the patch of `src\tekken3_native_moves.c` (the key that picked each fighter, and the model rules the skin packs need) and the `src\` files the guest costume keys are read in, carried in `core-src\`. Both are written only over a copy the add-on knows: the stock one, or the one it already wrote. Anything else — an older or a newer Expanded, a file it does not know — is reported in the window and left untouched.

## Update / uninstall

- **Update:** delete `addons\jarkins`, drag the new folder in, run **Update & play**. The Mods page keeps your switches (`mods\state.toml`).
- **Uninstall:** close the game, delete `addons\jarkins`, run **Update & play**. The game is back to what it was and your other add-ons' switches stay. The `game.toml` line and the changes in the game's source stay too and do nothing without the add-on; delete the line for a byte-identical `game.toml`.

## What is in the folder

| File | What it is |
| --- | --- |
| `README.txt` | the player guide, the full one — install, uninstall, troubleshooting |
| `Setup Jarkins.cmd` | what you double-click after dragging the folder in |
| `setup\jarkins_install.py` | the installer window it opens |
| `addon.cmake` | read by the Expanded's build: links the C sources, stages the packages |
| `src\` | the C sources — overlay, input display, damage readouts, skin and guest packs |
| `core-src\` | the game's own sources the add-on's hooks live in, and the two `src\` shapes it may write them over |
| `mods\` | the package manifests the Mods page lists (`jarkins.lab`, `jarkins.skin.mods`, the guest packs, the gallery cards) |
| `data\` | the bindings the add-on reads: which pack a guest's gallery card installs, and which key picks which costume |

Reporting a problem: `addons\jarkins\workspace\setup.log` and, for the Expanded's own build, `.setup\setup.log` say why something was left out — attach them.

Tekken 3 and all its characters are trademarks of Bandai Namco Entertainment Inc. This is a fan-made, non-commercial add-on, not affiliated with or endorsed by them. No game data is included or distributed by it.
