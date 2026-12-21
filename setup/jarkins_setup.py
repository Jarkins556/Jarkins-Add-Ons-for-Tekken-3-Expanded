"""Jarkins' setup step, run before every build the Expanded makes with the add-on.

Two things it makes sure of, neither of them in this download:

  * The game's own files carry the add-on's hooks, as the window sets them up:
    the core source hooks (src/tekken3_ttt1_*.c, src/tekken3_native_moves.c,
    game.toml's HUD routine entry), the extended gallery and skin-pack runtime
    files, and the guest card and guest costume hooks (prepare_game below). The
    HUD routine's entry matters most: the health numbers, the combo counters and
    the plate colours all hang off it. The runtime only emits that call for the
    addresses [recompiler] mod_function_entry_funcs names, and a build alone
    never regenerates a game made before the line was added.
  * Every pack's files are written: a skin pack's atlas and mapping, a guest
    pack's TTT1 model and textures, are kept as patches under
    tools/data/pack-patches/ keyed to the player's own discs, and
    tools/pack_patches.py writes them back byte for byte. Until that has run a
    pack is a switch in the Mods page with nothing to load.

The add-on's window (setup/jarkins_install.py) has always done both before its
own build; a player who updates with the Expanded's Update & play never opens it.

This is that step for the Expanded's add-on hook. It runs from this folder, with
the Expanded's Python and toolchain (addons/README.md, "The setup step"):

    <the Expanded's python> -u setup/jarkins_setup.py --no-build

It asks nothing (no window, no input), writes only what is missing or differs,
and exits 0. Without a disc to key the patches with it exits 1, and the Expanded
leaves the add-on out of that build rather than building switches that do
nothing. The game's own steps only warn: the rest of the add-on is worth
building without them.
"""
from __future__ import annotations

import sys
from pathlib import Path

ADDON = Path(__file__).resolve().parents[1]        # <expanded>/addons/jarkins
ROOT = ADDON.parents[1]                            # <expanded>
TOOLS = ADDON / 'tools'


def prepare_game() -> None:
    """The game's own steps, through the window's own code.

    Both are no-ops on a copy that already has them, so a copy installed with
    Update & play ends up as one set up in the window. A copy that lacks them
    gets the add-on's source hooks (compiled by the build that follows) and the
    HUD line in game.toml plus a regenerated game - a minute or two. A failure is reported
    rather than returned: the pack files and the rest of the add-on stand alone.
    """
    sys.path.insert(0, str(ROOT / 'launcher'))
    sys.path.insert(0, str(ADDON / 'setup'))
    try:
        import setup_backend
        import jarkins_install
    except Exception as error:                     # noqa: BLE001 - its message is the reason
        print(f'Jarkins: the game is built without its Jarkins hooks and the '
              f'damage readouts ({error})', file=sys.stderr)
        return
    for step in (jarkins_install.ensure_core_sources,
                 jarkins_install.ensure_runtime, jarkins_install.ensure_gallery_guard,
                 jarkins_install.ensure_r1_bind,
                 jarkins_install.ensure_guest_cards,
                 jarkins_install.ensure_guest_costumes):
        try:
            print(step(ROOT), flush=True)
        except Exception as error:             # noqa: BLE001 - one step's loss
            print(f'Jarkins: {error}', file=sys.stderr)
    try:
        jarkins_install.ensure_hud_hook(ROOT, setup_backend)
    except Exception as error:                     # noqa: BLE001
        print(f'Jarkins: the health numbers and combo counters will be missing '
              f'({error})', file=sys.stderr)


def main() -> int:
    # The packs first: they are the step that can fail fatally, and it is local
    # work - where the hook may regenerate the game for a minute or two, which
    # would be wasted on a build this add-on is left out of.
    sys.path.insert(0, str(TOOLS))
    try:
        import pack_patches
    except ImportError as error:                   # a copy missing its tools/
        print(f'Jarkins: tools/pack_patches.py cannot be loaded ({error})',
              file=sys.stderr)
        return 1
    try:
        written = pack_patches.apply()
    except SystemExit as error:                    # pack_patches' own, readable reason
        print(f'Jarkins: the packs could not be written: {error}', file=sys.stderr)
        print('Jarkins: they are keyed to your own discs - run Setup Jarkins.cmd once '
              '(or the Expanded\'s own setup, which records the disc), then Update '
              '& play again.', file=sys.stderr)
        return 1
    if not written:
        print('Jarkins: no pack was written; the switches would load nothing',
              file=sys.stderr)
        return 1
    print(f'Jarkins: {len(written)} pack(s) written from their patches, '
          'keyed to this machine\'s discs')
    prepare_game()
    return 0


if __name__ == '__main__':
    # --no-build is what the Expanded passes: the game's build is the Expanded's
    # own, this step only makes what that build stages.
    sys.exit(main())
