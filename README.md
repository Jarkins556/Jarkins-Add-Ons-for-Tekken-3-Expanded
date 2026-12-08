# Jarkins — add-ons for Tekken 3 Expanded

**Alpha 0.2.0.** An add-on pack for **Tekken 3 Expanded**: a training overlay for Practice and real matches, on the Expanded's own select screen. The 6 Costume Slots Mod this alpha shipped is **dropped** (2026-12-04): there is no R3 key and no sixth costume any more, and the name plate is the game's own again.

It installs the way every Expanded add-on does — one folder in `addons\`, one setup window — and it sits beside TMST (or any other add-on) without touching it.

| Mod | What it does |
| --- | --- |
| ~~**6 Costume Slots Mod**~~ | **Dropped (2026-12-04).** It coloured each name plate by the key that picked the fighter, and put Xiaoyu's sixth costume (P8) on R3; both are out of the game's source now and no package ships them. `src\jarkins_plates.c` is kept, unbuilt, as the reference for the name plates of a later HUD mod. |
| **Jarkins Lab** | **Input Display** — the last few inputs, in Practice. **Damage Readouts** — combo counter, damage, exact health. |

Everything else on the roadmap (dummy settings, combo trials, frame data, replays, the remaining toggle mods) is not in this alpha.

## Requirements

- **Tekken 3 Expanded 1.5.0 or newer** (add-on hook API 1) — [download the latest release](https://github.com/omarma/tekken3-expanded/releases/latest) — set up once already: its own `Setup Tekken 3.cmd` run to the end, so `.setup\` exists and the game has started at least once.
- **Works alongside TMST's add-ons without requiring them.** Install TMST, both, or neither: nothing in this pack needs it, and neither folder touches the other. A mod that ever does need one will say so here, on that mod, once it is added.
- **No game data is included** — no disc image, no BIOS, no artwork. You bring your own Tekken 3 disc through the Expanded.

## Install

1. Download this repository (**Code → Download ZIP**) or take the release.
2. Drag the `jarkins` folder into the Expanded's own `addons` folder, so it lands at `<Tekken 3 Expanded>\addons\jarkins`. Not inside another add-on's folder, not in the game's root. Don't rename it.
3. Open `addons\jarkins` and run **`Setup Jarkins.cmd`** → **Install & play**. First build takes a few minutes; your mod switches and game data stay. Then **Play** opens the launcher.
4. Launcher → **Mods** → **Jarkins** → tick what you want, then restart the game (the mods read their switches at launch).

The setup window also sets up two things in the Expanded, once, only when they are missing:

- one line in `game.toml` — `mod_function_entry_funcs = ["0x8003D6B0"]` under `[recompiler]`, the HUD routine the plates and the damage readouts draw at (the game generates again once, a minute or two);
- **the add-on's patch of the game's own `src\tekken3_native_moves.c`** — the key that picked each fighter and the model rules the skin packs need. Only Expanded 1.6.0's stock file is patched, everything else in it (the release's own fixes included) is left as it was, and anything else — an older Expanded, a file it does not know — is reported in the window and left untouched.

## Update / uninstall

- **Update:** delete `addons\jarkins`, drag the new folder in, run **Update & play**. The Mods page keeps your switches (`mods\state.toml`).
- **Uninstall:** close the game, delete `addons\jarkins`, run **Update & play**. The game is back to what it was and your other add-ons' switches stay. The `game.toml` line and the patch in the game's source stay too and do nothing without the add-on; delete the line for a byte-identical `game.toml`.

## What is in the folder

| File | What it is |
| --- | --- |
| `README.txt` | the player guide, the full one — install, uninstall, troubleshooting |
| `Setup Jarkins.cmd` | what you double-click after dragging the folder in |
| `setup\jarkins_install.py` | the installer window it opens |
| `addon.cmake` | read by the Expanded's build: links the C sources, stages the packages |
| `src\` | the C sources — overlay, input display, damage readouts, skin and guest packs |
| `mods\` | the package manifests the Mods page lists (`jarkins.lab`, `jarkins.banner`, `jarkins.jukebox`, the skin and guest packs) |

Reporting a problem: `addons\jarkins\workspace\setup.log` and, for the Expanded's own build, `.setup\setup.log` say why something was left out — attach them.

Tekken 3 and all its characters are trademarks of Bandai Namco Entertainment Inc. This is a fan-made, non-commercial add-on, not affiliated with or endorsed by them. No game data is included or distributed by it.
