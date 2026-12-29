# Jarkins — Skin Mods

One folder per skin pack. The build stages each folder as a package, generates one activation
plugin per folder, and the launcher lists their switches under **Jarkins → Skin Mods**, with one
subsection (drop-down) per fighter — `Jarkins / Skin Mods / 11 Julia`, `/ 04 King`, and so on.
The group is the manifest's `group`, and the number in front of the name is the fighter's place in
the game's roster: the launcher sorts its groups as text, so without it the sections would come out
in alphabetical order instead. `addons/jarkins/tools/install_packs.py` holds the roster order in
`ROSTER` (the 23 natives by fighter id, then the 18 TTT1 guests in the catalogue's own order) and
writes the number itself — a pack for a fighter that has no section yet gets one, in its place.

A pack is a character skin pack in the Expanded's own format: `mapping.bin` (the costume tiles it
replaces) and the fighter's atlas, e.g. `julia.rgba`. Choosing its L1 gallery card points the
fighter's costume slot at that pack and loads it — the same slot loader the stock outfit mods use
(`skin_load_pack` → `gl_renderer_reload_character_texture_pack`) — so several packs of one fighter
can be installed at once and the gallery decides which one a fight wears. The stock costumes keep
their bindings: a stock card paints nothing but its own costume, and choosing one puts back the
pack the slot held before this add-on touched it.

```
addons/jarkins/mods/jarkins.skin.mods/
  README.md                this file (a file here is ignored, only folders are staged)
  <pack>/                  one skin pack; the folder name is the package id
    0.1.0/manifest.toml       the launcher entry
    data/skin.txt             which gallery card picks it, and which slot it fills
    data/mapping.bin          the costume tiles it replaces
    data/<fighter>.rgba       the atlas: nina, xiaoyu, anna, kuma, eddy, julia, heihachi
```

The build copies the folder to `mods/packages/<pack>/`, its `data/` to `mods/skins/<pack>/`
(where the loader reads it, and where the Android APK carries it), and generates
`jarkins_skin_<n>()` → `jarkins_skins_activate("<pack>")`, registered as the plugin `<pack>`. So
the switch's manifest `[[plugin]] id` must be exactly the folder name.

## The folder name is the package id

Each subfolder is staged to `mods/packages/<pack>/` unchanged, and the Expanded's scan requires
the manifest to agree with that path: the folder name must be the manifest's `id`, and the version
folder its `version`. A mismatch fails the scan for **every** package in the launcher, not just
that one. Use `jarkins.skin.<pack>` names, e.g. `jarkins.skin.julia-pink-black-p2`.

## The manifest

```toml
format_version = 5
id = "jarkins.skin.<pack>"          # must equal the folder name
version = "0.1.0"                   # must equal the version folder
name = "Skin name shown in the Mods page"
author = "Jarkins"
resolver = "declarative"
save_compatibility = "shared"

[[target]]
game_id = "SLUS-00402"

[[feature]]
id = "skin"
name = "Skin name"
description = "What it changes, on which fighter and costume. Restart after toggling."
group = "Jarkins / Skin Mods / <NN> <Fighter>"   # the fighter's own drop-down, in roster order
default_enabled = true          # skin packs ship on; switch off under Jarkins > Skin Mods

[[plugin]]
feature = "skin"
id = "jarkins.skin.<pack>"          # the folder name addon.cmake generates the plugin for
```

## data/skin.txt

```
card PINK & BLACK   # the L1 gallery card's title, as the gallery shows it
slot 5              # the costume slot the pack fills (5 = Julia)
```

`card` must equal the catalog entry's `NAME` exactly, or the card selects nothing. `slot` is the
`T3_SKIN_*` index: 0 Nina, 1 Xiaoyu, 2 Anna, 3 Kuma/Panda, 4 Eddy/Tiger, 5 Julia, 6 Heihachi.
`character <id>` may be written instead (5, 7, 18, 11, 8, 10, 13) and is mapped to that slot.

`model <n>` is optional and names the cabinet key whose TTT1 model the pack's tiles were cut
from: 0 square/P1, 1 cross/P2, 2 triangle/P3, 3 circle/P4, 4 Start/P5. It is how a pack rides a
costume no gallery card can name - Julia's circle costume is `model 3`, her triangle one
`model 2`. The engine gives the fight that key and hands it the costume that builds the model
(`pack_card_costume`, `src/tekken3_native_moves.c`), so the pack's records match the page the
fighter is drawn from.

## What a card does, and the limits

- **Pack cards stand on their own.** `pack-cards.txt` writes `skin -1` for a pack card, so it is
  listed in the gallery on its own and never makes the fighter's stock extra-skin card appear. That
  stock card keeps the game's own rule: it is listed only while its slot really holds its pack. The
  add-on loads the chosen pack into the fighter's slot and paints it for the player whose card is
  one of ours (  `tekken3_outfits_force_skin`, per player), so nothing here marks a slot available.
  The card's HUD label reads `EXTRA COSTUME`: the `|1` seventh field of its catalog row
  (`pack-cards.txt`) marks it as a card of a mod's own, since it carries no stock skin index.
- **One atlas per slot.** Choosing another pack of the same fighter replaces the loaded atlas;
  that is the game's own rule, and it is what keeps packs from overwriting each other — nothing is
  loaded until its card is chosen. Two players can wear the same fighter with different cards, but
  only player 1's pack loads if the two cards are different packs of that fighter (the log says so).
- **A stock card restores the slot.** The folder a slot held before the add-on switched it is
  remembered on the first switch and put back when a stock card is chosen.
- **A switched-off skin pack lists no cards.** While a fighter's stock skin pack is off, their L1
  gallery lists nothing at all - neither the pack's card nor the stock costumes' own - so a disabled
  mod leaves no card behind. Switching it on brings its cards (and the stock ones) back.
- **The gallery must be open.** The L1 gallery itself appears while at least one skin slot holds a
  pack (a stock skin mod switched on is enough; the build ships seven).
- **Fighters without a slot** — Jin (9), King (3) and the imported guests (23+) — have no
  `T3_SKIN_*` slot in this build, so their cards stay cards only (`skin -1`).
- **Guests list their own cards.** A guest's L1 gallery shows the cards written with its character
  id (23 + its line in the roster). Every guest shares the stock "guest" portrait, so the TTT1
  roster reports the cursor's real character to the gallery (`tekken3_outfits_set_character`); the
  catalog accepts ids up to 63 for that.
- **A guest card installs its own costume.** A guest's costume is one set of model files in
  `mods/ttt1`, so two packs of one costume cannot both sit there. Every pack ships, and a card
  accepted in the L1 gallery installs its own (`mods/jarkins-data/guest-cards.txt`, written by
  `install_packs.py`) at the selector, before the fight loads its model. A pack switched off in the
  launcher installs nothing. Pressing a costume bind without opening the gallery chooses no card:
  the fighter keeps the files the launch put there, so punch/kick/Start show the stock costume
  rather than whatever card the menu would list first. Every launch puts those files back
  (`mods/jarkins-stock`, staged from the import, and for a costume the import does not have - a
  guest's P2/P3 - its own pack, the last of the costume's switched-on packs); picking the fighter
  again with no card does the same for a costume a card had replaced that session. Installing a
  card, or putting the launch files back, moves the guest's identity, so the model and its textures
  are read again at once: two cards of one costume each show their own.
- **Restart after toggling** a pack: the activation plugins run at launch.

## Adding a pack

1. Make `jarkins.skin.<pack>/` with the manifest above, `data/skin.txt` naming its card and slot,
   and the pack's `mapping.bin` + `<fighter>.rgba`. The manifest's `group` ends in the fighter's
   name and its roster number: that is the drop-down it is listed under, and a fighter without one
   yet simply gets a new one, in roster position. `addons/jarkins/tools/install_packs.py` writes it
   from the card's character id; its `ROSTER` and `FIGHTER_BY_ID` tables are where a new
   character's name goes.
2. Build with **Update & play** (the folder list is a CMake glob, so it must re-configure), then
   it is already on: the packs ship with `default_enabled = true`, and **Mods → Jarkins →
   Skin Mods** is where one is switched (and the entry written to `mods/state.toml`).
3. Its card goes in `addons/jarkins/mods/jarkins-gallery/pack-cards.txt` with the same title and
   `skin <slot>`; the art goes in `cards/`. The preview sheet (`addons/jarkins/skin-previews.html`)
   picks the pack up on the next build once its card picture is saved in `cards/`.
4. Read the log: `jarkins skins: <pack>: card "..." on slot 5 (Julia)` at launch, then
   `jarkins skins: slot 5 <- <pack> (card "...")` when the card is chosen, and the renderer's own
   `Julia skin: N guarded costume tiles enabled`.
