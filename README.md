# Jarkins — add-ons for Tekken 3 Expanded

An add-on pack for **Tekken 3 Expanded**: costume packs for the stock fighters and the guest
characters, and tools for Practice and real matches, all on the Expanded's own select screen.

It installs with one `git clone` into `addons\jarkins`, or from the release zip: one folder in
`addons\`, one setup window, read by the Expanded's own build. It sits beside TMST (or any
other add-on) without touching it.

Current release: **alpha 0.4.1** — [download it and read the notes](https://github.com/Jarkins556/Jarkins-Add-Ons-for-Tekken-3-Expanded/releases).

| Mod | Feature | What it does |
| --- | --- | --- |
| **Jarkins Lab** | Input Display | Your last few inputs, along the bottom of Practice, in the move list's notation. |
| | Damage Readouts | The combo counter, its damage and the exact health left, in real matches, drawn in the game's own HUD lettering. |
| | HUD Colours | Paint the fight's own HUD in any of 30 colours, one setting at a time or all at once. |
| | Fun Toggles | 1-hit K.O., damage multiplier, health multiplier and turbo. Each one stays off until you turn it on. |
| **Skin Mods** | Stock outfits | 23 packs that repaint a normal fighter's costume. One switch per pack. |
| | Guest outfits | 16 packs that give a guest character a costume of its own. One switch per pack. |
| | Costume gallery | Hold `L1` on the select screen to see every pack's card. Each add-on card lists as an EXTRA COSTUME, so the game's own costumes stay as they are. A guest's card also answers to that guest's key on the same screen. |
| **Selector Costume Names** | Costume names | On TMST's Skin Selector panel, every row shows its costume name instead of `EXTRA 1`, `T3 1` and so on: the stock and Jarkins outfits by name, and the T3, TTT and LEGACY outfits from the add-on's own list. Needs TMST's Skin Selector. |

More mods are planned — dummy settings, combo trials, frame data, replays and others. They are
not in the download yet.

## What changed in 0.4.1

- **Tekken 3 Expanded 1.7.0 or newer is now needed.** Update Tekken 3 Expanded first: the add-on uses the 1.7.0 files of the game's source, and its setup window patches the 1.7.0 source. An older Expanded is refused in one sentence.
- **Selector Costume Names is new.** On TMST's Skin Selector panel, every row shows its costume name instead of `EXTRA 1`, `T3 1`, `TTT 1` or `LEGACY 1`. EXTRA rows show the outfit's gallery name (CHERRY BLOSSOM, SUNBURST CHAMPION ...); T3, TTT and LEGACY rows show their names from the add-on's own list (CLASSIC FLAME, JADE KUNG FU ...). A trailing P tag is cut from a card title ("HUMAN P3" reads HUMAN), "&" reads AND, and characters the panel's font has no glyph for are left out with no gap (0 is drawn as O). It is on by default under Jarkins / Skin Mods. It needs TMST's Skin Selector package (`tmst.ui.skin-selector`) switched on, and works with TMST 1.2.5's Skin Selector. Restart the game after toggling.
- **Input Display keeps every new input.** It now records a press of an attack button, or a change to another held direction. A direction with no button shows as the arrow alone. Releasing a button or a direction adds nothing. The strip's width follows the inputs it shows.
- **Input Display and Damage Readouts no longer vanish together on a busy screen.** Their shared overlay now fits its pictures into small free blocks of texture memory and stacks short pieces inside one block.
- **Skin fixes:**
  - **All 23 stock outfits were cut again with the corrected fold.** Player 2's pieces that the game shelves clear of the HUD rows now sit where the game reads them; before, those pieces kept the stock costume's art.
  - **Nine Yoshimitsu P4 outfits now use the smaller, corrected set of pieces:** AMETHYST REGENT, CRIMSON JUDGE, GLACIER PALADIN, HIEROPHANT GREEN, IMPERIAL DRAGON, IVORY CRUSADER, MIDNIGHT TEMPLAR, ROYAL PALADIN and SUNBURST CHAMPION.
  - **BONE DEMON: fixed a spot on its scar that had the wrong colour.** It has a new model, texture and gallery card.
  - **GOO ANGEL and UNKNOWN** have new painted textures and gallery cards.
  - **HUMAN (Devil P3)** has a new model and texture.
- **Four guest outfits have new names** on their cards, keys and manifests: UNKNOWN P3 is now UNKNOWN, HUMAN P3 is HUMAN, ROGER GREY is GREY KANGAROO, and RAINBOW P2 is RAINBOW.
- **Setup keeps your game files safe.** Before it changes a game file it saves a copy in `workspace\game-backup`. If a build fails, the window puts the files back; `setup\jarkins_install.py --restore` does the same later. The window now uses the Python that Expanded 1.7.0 carries.

**Known problems with TMST 1.2.5** (they are on TMST's side, not in this add-on): the full list is in the [0.4.0 release notes](https://github.com/Jarkins556/Jarkins-Add-Ons-for-Tekken-3-Expanded/releases/tag/v0.4.0). Jarkins 0.4.1 works with TMST 1.2.5's Skin Selector.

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
- the game's own source: `src\tekken3_native_moves.c` takes the add-on's patch, and the 1.7.0 `src\` files the hooks live in are written from `core-src\`. Both go only onto a copy the add-on knows — the stock one, or the one it already wrote. A file it does not know is reported in the window and left alone.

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
