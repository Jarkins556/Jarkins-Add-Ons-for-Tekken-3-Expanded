"""The Jarkins add-on's installer: its window, the build and the game.

Setup Jarkins.cmd opens this (setup/jarkins_install.py) with the Expanded's own
Python, the way Setup TMST.cmd opens setup/tmst_gui.py. There is nothing to make
from the player's discs: addon.cmake has the Expanded's build link the add-on's
C sources into the game and stage its packages beside it. So installing it is
building the game with it in place - the Expanded's own update (Update & play,
launcher/setup_backend.py --update), with the add-on already in addons/jarkins -
run here in a window of its own, with its progress, then the game.

That update prepares every add-on before it builds; here it runs with the other
add-ons' own setup steps switched off (UPDATE_RUNNER). This window builds
Jarkins: it does not set TMST - or anyone else - up again.

Before the build it makes sure of the one thing the mods need from the game
itself: the HUD routine's entry hook (ensure_hud_hook). The plate colours and
the damage readouts both register on 0x8003D6B0, and the runtime only calls it
for the addresses game.toml's [recompiler] mod_function_entry_funcs names. An
Expanded set up before this add-on existed has no such line and never remakes
its generated game on a build, so the line is added once and the game generated
again. Both steps do nothing when they are already done.

    pythonw setup/jarkins_install.py

What the build prints goes to addons/jarkins/workspace/setup.log; the Expanded's
.setup/setup.log keeps the same run, step by step.
"""
from __future__ import annotations
import ctypes, hashlib, json, os, queue, re, signal, subprocess, sys, threading
from pathlib import Path

ADDON = Path(__file__).resolve().parents[1]
ROOT = ADDON.parents[1]                     # <Tekken 3 Expanded>/addons/jarkins/setup
LOG = ADDON / 'workspace' / 'setup.log'
WINDOWS = os.name == 'nt'
MAC = sys.platform == 'darwin'
PLAY = 'Tekken 3 Expanded.exe' if WINDOWS else 'Tekken 3 Expanded.app' if MAC else 'Tekken 3 Expanded.sh'
EXE = ROOT / 'build-release' / ('Tekken_3_Expanded.exe' if WINDOWS else 'Tekken_3_Expanded')
FONT = 'Segoe UI' if WINDOWS else 'Helvetica Neue' if MAC else 'DejaVu Sans'
INSTALLS = 'Jarkins Lab (Input Display, Damage Readouts)'
# The Expanded's update prepares every add-on in addons/ before it builds
# (launcher/setup_backend.py, prepare_addons): each one's own TEKKEN3_ADDON_SETUP
# step runs, and another add-on's can take minutes - TMST's re-reads its Tekken 2
# music from the disc. This window was opened to build Jarkins, not to set anyone
# else up, so the update runs with every other add-on's setup step switched off:
# they are still built, sources and packages, and still recorded in ready.json;
# only their prepare steps are skipped. An add-on is set up by its own window
# (Setup TMST.cmd) or by the Expanded's Update & play.
UPDATE_RUNNER = r'''
import sys
from pathlib import Path
root, mine = Path(sys.argv[1]), sys.argv[2]
sys.path.insert(0, str(root / 'launcher'))
import setup_backend as backend
step = backend.addon_setup
backend.addon_setup = lambda folder: step(folder) if folder.name == mine else None
backend.TEXT = True                     # --text: the plain lines this window reads
sys.path.insert(0, str(root / 'addons' / mine / 'setup'))
try:
    import jarkins_install as page
    page.ensure_hud_hook(root, backend)
    print(page.ensure_core_sources(root), flush=True)
    print(page.ensure_runtime(root), flush=True)
    print(page.ensure_r1_bind(root), flush=True)
    print(page.ensure_guest_costumes(root), flush=True)
    print(page.ensure_guest_cards(root), flush=True)
    print(page.ensure_pack_files(), flush=True)
    backend.update_install()
except Exception as error:
    import traceback
    backend.log_line(traceback.format_exc())
    try:
        page.restore_game_backups(root)
        print('Jarkins: the game files it changed were put back as they were before.', flush=True)
    except OSError:
        pass
    backend.emit('error', message=str(error) if isinstance(error, backend.SetupError)
                 else 'Setup stopped unexpectedly. See ' + str(backend.STATE / 'setup.log') + '.')
    sys.exit(1)
'''


HUD_HOOK = '0x8003D6B0'                     # the game's HUD routine: the health bars and plates


def hud_hook_in_toml(path: Path) -> bool:
    """game.toml's [recompiler] mod_function_entry_funcs lists the HUD routine."""
    try:
        text = path.read_text(encoding='utf-8', errors='replace')
    except OSError:
        return False
    for line in text.splitlines():
        head = line.split('#', 1)[0]
        if head.lstrip().startswith('mod_function_entry_funcs') and HUD_HOOK.lower() in head.lower():
            return True
    return False


def write_hud_hook(path: Path) -> bool:
    """Put the HUD routine in [recompiler] mod_function_entry_funcs, adding the key
    or the list entry as needed. True only when the file had to change: the line,
    the comments and the line endings around it are left as they are."""
    try:
        text = path.read_text(encoding='utf-8')
    except OSError:
        return False
    if hud_hook_in_toml(path):
        return False
    eol = '\r\n' if '\r\n' in text else '\n'
    lines = text.split(eol)
    start = next((i for i, line in enumerate(lines) if line.strip() == '[recompiler]'), None)
    if start is None:
        return False
    end = next((i for i in range(start + 1, len(lines)) if lines[i].lstrip().startswith('[')), len(lines))
    key = next((i for i in range(start + 1, end)
                if lines[i].split('#', 1)[0].lstrip().startswith('mod_function_entry_funcs')), None)
    if key is None:
        lines[end:end] = ['# The add-on\'s readouts and plate colours need the HUD routine\'s entry:',
                          '# it is how they know the game is drawing a fight\'s HUD.',
                          f'mod_function_entry_funcs = ["{HUD_HOOK}"]']
    else:
        head, sep, comment = lines[key].partition('#')
        if ']' not in head:
            return False
        lines[key] = head.replace(']', f', "{HUD_HOOK}"]', 1) + (sep + comment if sep else '')
    path.write_text(eol.join(lines), encoding='utf-8')
    return True


def hud_hook_present(root: Path) -> bool:
    """The generated game calls the HUD routine's entry hook. A build alone never
    remakes the generated game (the Expanded caches it on its release), so the
    generated C is the only honest answer to whether the hook is in the game."""
    for path in (root / 'generated').glob('*.c'):
        try:
            if f'psx_mod_function_entry(cpu, {HUD_HOOK}u)' in path.read_text(encoding='utf-8', errors='replace'):
                return True
        except OSError:
            pass
    return False


def ensure_hud_hook(root: Path, backend) -> None:
    """The plate colours and the damage readouts both register a function-entry
    plugin on the game's HUD routine, and the runtime only calls it where
    game.toml's [recompiler] mod_function_entry_funcs names the address. An
    Expanded set up before this add-on existed has no such line, and its game is
    never generated again by a build, so the line is added once and the game
    generated again - the way the Expanded's own setup does it. Nothing happens
    when the line and the hook are already there."""
    toml = root / 'game.toml'
    if not toml.is_file():
        return
    print('Checking the HUD hook  The readouts and the plate colours need the game to call it.', flush=True)
    try:
        if not hud_hook_in_toml(toml):
            backup_game_file(root, 'game.toml')
            if write_hud_hook(toml):
                print('Added the HUD hook to game.toml  The game is generated again with it.', flush=True)
    except OSError as error:
        raise RuntimeError(f'game.toml could not be written ({error})') from error
    if hud_hook_present(root):
        return
    saved = backend.load_json(backend.STATE / 'last-inputs.json')
    disc = saved.get('disc')
    if not disc or not Path(disc).is_file():
        raise RuntimeError('the HUD hook is not in this game and its disc image is not recorded: '
                           'run the Expanded\'s "Setup Tekken 3.cmd" once, then open this again')
    try:
        disc = backend.single_bin(backend.cue_for(Path(disc)))
    except Exception as error:   # noqa: BLE001 - its message is the useful one
        raise RuntimeError(f'the recorded disc image could not be read ({error})') from error
    env = dict(os.environ, PYTHONUTF8='1', PYTHONNOUSERSITE='1')
    toolchain = backend.tools()
    if toolchain:
        env['PATH'] = str(toolchain / 'bin') + os.pathsep + env.get('PATH', '')
        env['PSXRECOMP_TOOLCHAIN_DIR'] = str(toolchain)
    print('Generating the game with the hook  This takes a minute or two.', flush=True)
    code = subprocess.run([sys.executable, str(root / 'psxrecomp/psxrecomp_cli.py'), 'generate',
                           '--project-root', str(root), '--config', str(toml),
                           '--disc', str(disc), '--no-toolchain-download'],
                          cwd=str(root), env=env).returncode
    if code or not hud_hook_present(root):
        raise RuntimeError('the game could not be generated with the HUD hook: see the setup log')
    print('The game calls the HUD hook now  The readouts and plate colours can work.', flush=True)


# --- the add-on's patch of the Expanded's character select ---------------------
#
# Of the four mods this one is the only one whose work is partly the game's own:
# which button picked a fighter, and the model he then comes out in, are recorded
# in the Expanded's src/tekken3_native_moves.c, and the costume the key chose is
# what the fight draws. That file has no spare costume key: square, triangle,
# cross, circle and Start are its five bindings, and R1 is the third costume
# (THIRD_COSTUME_KEYS), which its selectors, Team Battle's grid and Tournament
# Mode's re-pick of the player's fighter all rely on.
#
# So this pack adds no key of its own: the five bindings, R1's third costume,
# triangle's RP model and the Start-with-Select exit stay exactly as the
# Expanded writes them, so anything built on the stock select - TMST's
# Tournament Mode included - sees the stock behaviour. What the patch does add is
# the record of the key that picked each fighter (tekken3_native_pick_key), the
# model rules the skin packs need (start_model, pack_card_costume) and the press
# the outfit gallery must not take for its own (tekken3_outfits_pick_key).
#
# Expanded 1.6.0 rewrote this file - headers split out, raw addresses replaced by
# its named constants, the DR content reworked, the French comments translated -
# and 1.7.0 keeps that layout. This add-on's patch is written against it:
# PATCH_EDITS is generated
# from a stock 1.7.0 file and from the patched file this build is played with, so
# applying it to a stock file reproduces that file byte for byte.
#
# There is no ladder of lanes any more, and nothing to lift. 0.3.0's patch had a
# sixth costume on R3 behind the 6 Costume Slots package, fixed over six
# installers; that package is gone, and so is every line of it, so no file can be
# in one of those states. And an add-on patch older than this one sits on a 1.5.x
# Expanded, which this add-on refuses to build on at all (addon.cmake's
# jarkins_need_api): the only useful thing to do with such a file is to name the
# real problem. A file carrying one is recognised (R1_OLDER) and left untouched.
CORE_SOURCE = 'src/tekken3_native_moves.c'
# A stock file this patch was written against: R1's third costume and the five
# bindings, as 1.7.0 has them.
R1_STOCK = ('enum { THIRD_COSTUME_KEYS=PAD_R1 };', 'pick==PAD_CIRCLE?3:4)')
# 1.6.0's own names for two of the select words the patch reads. Only 1.6.0 has
# them, which is how a stock file of an older Expanded is told apart from one
# this patch fits.
R1_EXPANDED = ('TEKKEN3_FIGHTER_IDS', 'TEKKEN3_FIGHTER_COSTUMES')
# The patch itself, in: one marker of each piece it adds.
R1_PATCHED = ('tekken3_native_pick_key', 'start_model(', 'pack_card_costume(',
              'jarkins_skins_pack_model', 'tekken3_outfits_pick_key')
# What only an older install of this add-on carries: the sixth costume on R3
# (0.3.0 and its five fixes), or 0.2.0's R1 patch.
R1_OLDER = ('jarkins_sixth_slot_enabled', 'PAD_R3?5:4', 'pick==PAD_R1?5:4',
            'named_under', 'tekken3_outfits_selecting', 'select_screen',
            'tekken3_native_moves_injecting')

# The patch this add-on writes now: no R3, no sixth costume. Generated from the
# stock 1.7.0 file and from the patched one this build is played with, so
# applying the set to a stock file reproduces that file byte for byte.
PATCH_EDITS = (
    (
        r""" * third): the TTT1 model of a native tells square from triangle and cross
 * from circle (tools/data/ttt1_native_models.json). */
static signed char pick_key[2][NATIVES];
/* F32 E6: cpu_variant[slot][fighter], the model the CPU COSTUME row drew for that native, plus
 * one (0: none yet), kept for the fight (a Team Battle team's member for the match). */
static unsigned char cpu_variant[2][NATIVES];
""",
        r""" * third): the TTT1 model of a native tells square from triangle and cross
 * from circle (tools/data/ttt1_native_models.json). */
static signed char pick_key[2][NATIVES];
/* The skin packs' own state (addons/jarkins/src/jarkins_skins.c): 1 when the gallery
 * card this player chose for that fighter is one of the packs. Absent when the add-on
 * is not in the build. */
extern int jarkins_skins_pack_card(int player,int character) __attribute__((weak));
/* F32 E6: cpu_variant[slot][fighter], the model the CPU COSTUME row drew for that native, plus
 * one (0: none yet), kept for the fight (a Team Battle team's member for the match). */
static unsigned char cpu_variant[2][NATIVES];
""",
    ),
    (
        r"""    return key_variant(pick_key[slot][id],psx_mod_read_half(TEKKEN3_FIGHTER_COSTUMES+slot*2));
}
static int challenged_variant(unsigned slot,unsigned id);
int tekken3_native_model_variant(unsigned slot,unsigned id,unsigned costume) {
    int k=slot<2 && id<NATIVES?pick_key[slot][id]:-1;
""",
        r"""    return key_variant(pick_key[slot][id],psx_mod_read_half(TEKKEN3_FIGHTER_COSTUMES+slot*2));
}
static int challenged_variant(unsigned slot,unsigned id);
/* The button that picked this native (0 square, 1 cross, 2 triangle, 3 circle, 4 Start),
 * -1 when the game drew it instead (CPU, a guest, a challenge). The name-plate families read
 * this: the plate's colour follows the binding that chose the fighter, not the costume, and
 * triangle and circle share the square's and the cross's costumes. */
int tekken3_native_pick_key(unsigned slot,unsigned id) {
    return slot<2 && id<NATIVES?pick_key[slot][id]:-1;
}
/* A native with no P5 file (King) has no TTT1 model for its Start costume, whose stock
 * model a skin pack of his does not describe either: the pack loads and paints nothing.
 * When the card he chose is one of the packs (addons/jarkins), he draws his P3 model in
 * every costume instead - the TTT1 model of the same costume, which the pack's tiles do
 * describe. Every other card, and the CPU, keeps the model its costume names. */
extern int jarkins_skins_pack_model(int player,int character) __attribute__((weak));
static int start_model(int slot,unsigned id,int v) {
    if(id>=NATIVES || tekken3_ttt1_native_variant_file(id,4) ||
       !tekken3_ttt1_native_variant_file(id,2))return v;
    /* A pack that names a key (skin.txt's `model`) describes that model, so its
     * card keeps the variant the key gives: Julia's circle pack is P4, not the P3
     * this King rule would hand her. */
    if(jarkins_skins_pack_model && jarkins_skins_pack_model(slot,(int)id)>=0)return v;
    return jarkins_skins_pack_card && jarkins_skins_pack_card(slot,(int)id)?2:v;
}
int tekken3_native_model_variant(unsigned slot,unsigned id,unsigned costume) {
    int k=slot<2 && id<NATIVES?pick_key[slot][id]:-1;
""",
    ),
    (
        r"""int tekken3_native_model_variant(unsigned slot,unsigned id,unsigned costume) {
    int k=slot<2 && id<NATIVES?pick_key[slot][id]:-1;
    if(k<0) {                                    /* F32 E6: the CPU's TTT draw */
        int t=t3_costume_variant(slot,id,costume);   /* B183: or Tekken 3's costume */
""",
        r"""int tekken3_native_model_variant(unsigned slot,unsigned id,unsigned costume) {
    int k=slot<2 && id<NATIVES?pick_key[slot][id]:-1;
    /* The game resets the loading choice's costume word to 0 as it builds the
     * fight, and that word names the TTT1 model's variant: cross and circle both
     * came out as square's (variant 0) though the select screen had them right.
     * The key that picked the fighter names the costume the selector gave it, the
     * packs' own rule (pack_card_costume): cross and circle 1, Start 2. */
    /* A pack that names a model key (skin.txt's `model`) describes that key's costume
     * whatever word the game holds, so the word can stay the one the pressed button
     * gave (the name plate is drawn from it). */
    int pack_key=jarkins_skins_pack_model && slot<2 && id<NATIVES && jarkins_skins_pack_model((int)slot,(int)id)>=0;
    if((pack_key || (costume&3)==0) && k>=0 && k<=4)costume=(unsigned)((k==1 || k==3)?1:(k>=4?2:0));
    /* Triangle is P3 of its own only where the game's costume word would have
     * handed it Start's model - the share that made Eddy come out twice (his
     * costume 2 is Tiger, P5, the model Start already has). Every other triangle
     * result is the stock one, so this function answers as 1.5.1 does for anyone
     * but this pack's own picks. */
    if(k==2 && key_variant(2,costume)==4)return 2;
    if(k<0) {                                    /* F32 E6: the CPU's TTT draw */
        int t=t3_costume_variant(slot,id,costume);   /* B183: or Tekken 3's costume */
""",
    ),
    (
        r"""    if(k<0) {                                    /* F32 E6: the CPU's TTT draw */
        int t=t3_costume_variant(slot,id,costume);   /* B183: or Tekken 3's costume */
        if(t>=0)return t;
        int d=cpu_drawn_variant(slot,id,costume);
        if(d<0)d=challenged_variant(slot,id);    /* B171 */
""",
        r"""    if(k<0) {                                    /* F32 E6: the CPU's TTT draw */
        int t=t3_costume_variant(slot,id,costume);   /* B183: or Tekken 3's costume */
        if(t>=0)return start_model(slot,id,t);
        int d=cpu_drawn_variant(slot,id,costume);
        if(d<0)d=challenged_variant(slot,id);    /* B171 */
""",
    ),
    (
        r"""        int d=cpu_drawn_variant(slot,id,costume);
        if(d<0)d=challenged_variant(slot,id);    /* B171 */
        if(d>=0)return d;
        if(slot<2 && id<NATIVES && random_variant[slot][id] && variant_fits(id,random_variant[slot][id]-1u,costume))return random_variant[slot][id]-1;   /* F37 */
    }
    int v=key_variant(k,costume);
""",
        r"""        int d=cpu_drawn_variant(slot,id,costume);
        if(d<0)d=challenged_variant(slot,id);    /* B171 */
        if(d>=0)return start_model(slot,id,d);
        if(slot<2 && id<NATIVES && random_variant[slot][id] && variant_fits(id,random_variant[slot][id]-1u,costume))return random_variant[slot][id]-1;   /* F37 */
    }
    int v=key_variant(k,costume);
""",
    ),
    (
        r"""    }
    int v=key_variant(k,costume);
    costume&=3;
    if(k<0 || k==4 || costume>=2 || (unsigned)(k==1 || k==3)==costume)return v;
    /* The clash moved this side to the other costume: its key's model only
     * if it still names the fighter the game shows (Kuma's circle against
     * Kuma's cross: Panda's model, but Kuma's costume and name). */
""",
        r"""    }
    int v=key_variant(k,costume);
    costume&=3;
    if(k<0 || k==4 || costume>=2 || (unsigned)(k==1 || k==3)==costume)return start_model(slot,id,v);
    /* The clash moved this side to the other costume: its key's model only
     * if it still names the fighter the game shows (Kuma's circle against
     * Kuma's cross: Panda's model, but Kuma's costume and name). */
""",
    ),
    (
        r"""     * if it still names the fighter the game shows (Kuma's circle against
     * Kuma's cross: Panda's model, but Kuma's costume and name). */
    int o=known_variant(slot^1,id);
    return o<0 || o==k || !variant_fits(id,(unsigned)k,costume)?v:k;
}
/* B188 (GH#242): Anna on her TTT1 models picks as at the cabinet, which has nothing on Start:
 * square red 36, cross blue 37, triangle the zebra 106, circle 111. Her third costume (Tekken 3's
""",
        r"""     * if it still names the fighter the game shows (Kuma's circle against
     * Kuma's cross: Panda's model, but Kuma's costume and name). */
    int o=known_variant(slot^1,id);
    return o<0 || o==k || !variant_fits(id,(unsigned)k,costume)?start_model(slot,id,v):k;
}
/* B188 (GH#242): Anna on her TTT1 models picks as at the cabinet, which has nothing on Start:
 * square red 36, cross blue 37, triangle the zebra 106, circle 111. Her third costume (Tekken 3's
""",
    ),
    (
        r"""        LOG_AS(INFO, "Native models", "Anna's third costume given back");
    }
}
uint16_t tekken3_native_moves_input(int player,uint16_t buttons) {
    static uint16_t previous[2]={0xffff,0xffff},raw_previous[2]={0xffff,0xffff};
    TEKKEN3_KEEP_HERE("native_moves.card.previous",previous);
    TEKKEN3_KEEP_HERE("native_moves.card.raw_previous",raw_previous);
""",
        r"""        LOG_AS(INFO, "Native models", "Anna's third costume given back");
    }
}
/* Whether the word handed to the game is one this card injected (the outfit
 * gallery reads it: an injected press takes no card of the player's). */
int tekken3_native_moves_injecting(int player) {
    return player>=0 && player<2 && inject[driven_by((unsigned)player)]>0;
}
uint16_t tekken3_native_moves_input(int player,uint16_t buttons) {
    static uint16_t previous[2]={0xffff,0xffff},raw_previous[2]={0xffff,0xffff};
    TEKKEN3_KEEP_HERE("native_moves.card.previous",previous);
    TEKKEN3_KEEP_HERE("native_moves.card.raw_previous",raw_previous);
""",
    ),
    (
        r"""    record_key(p,buttons,raw_edges);
    buttons=turn_keys(p,buttons,raw_edges);
    uint16_t edges=previous[p]&(uint16_t)~buttons;previous[p]=buttons;
    if(bench()>=0 || !active() || !selector_open()){close_cards();hold[p]=0;return buttons;}
    unsigned slot=driven_by(p);
    if(inject[slot]>0) {                           /* the pick, as pressed */
        inject[slot]--;
""",
        r"""    record_key(p,buttons,raw_edges);
    buttons=turn_keys(p,buttons,raw_edges);
    uint16_t edges=previous[p]&(uint16_t)~buttons;previous[p]=buttons;
    /* The press handed to the game is served before the cards' gate: that gate asks
     * selector_open() - the stock grids - and would cancel the press on any other
     * select, which is where this build's select is. */
    unsigned slot=driven_by(p);
    if(inject[slot]>0) {                           /* the pick, as pressed */
        inject[slot]--;
""",
    ),
    (
        r"""        inject[slot]--;
        return (uint16_t)~injecting[slot];
    }
    if(card[slot] && confirmed(slot)) {            /* the clock picked for it */
        unsigned id=cursor_character(slot);
        LOG_INFO("P%u picked by the clock, %s moves",slot+1,moves_name(id,wants(slot)));
""",
        r"""        inject[slot]--;
        return (uint16_t)~injecting[slot];
    }
    if(bench()>=0 || !active() || !selector_open()){close_cards();hold[p]=0;return buttons;}
    if(card[slot] && confirmed(slot)) {            /* the clock picked for it */
        unsigned id=cursor_character(slot);
        LOG_INFO("P%u picked by the clock, %s moves",slot+1,moves_name(id,wants(slot)));
""",
    ),
    (
        r"""        picks&=(uint16_t)~PAD_START;
    if(!confirmed(slot) && picks && !leaving && tekken3_native_moves_available(under)) {
        uint16_t pick=picks;
        card[slot]=(uint16_t)(pick&-pick);         /* one button: its costume */
        if(want[slot]>(int)natives[under].count)want[slot]=(int)natives[under].count;
        hold[p]=CARD_KEYS;
""",
        r"""        picks&=(uint16_t)~PAD_START;
    if(!confirmed(slot) && picks && !leaving && tekken3_native_moves_available(under)) {
        uint16_t pick=picks;
        /* A skin pack's card names this key (its mask): the press is that
         * costume's bind, not this card. It is taken here and the key goes
         * through to the game, which knows it as the costume it is. Without a
         * card bound to it the press opens this card as before. */
        if(tekken3_outfits_pick_key((int)p,(uint16_t)(pick&-pick)))return buttons|hold[p];
        card[slot]=(uint16_t)(pick&-pick);         /* one button: its costume */
        if(want[slot]>(int)natives[under].count)want[slot]=(int)natives[under].count;
        hold[p]=CARD_KEYS;
""",
    ),
    (
        r"""static void choose(unsigned p,unsigned id) {
    read_natives();                         /* before any card opened: the CPU's draw, a bench */
""",
        r"""/* A skin pack's card names a skin, not a costume, but the game still builds the
 * fighter's model from TEKKEN3_FIGHTER_COSTUMES. On a native with no TTT1 model for
 * that costume (King's Start, costume 2) the header it builds is empty (parts 0):
 * the actor then animates through pointers that were never filled, and the
 * emulator fails fast on the jump that follows (addr=0x100027AC). start_model()
 * already draws his P3 model for that card; the costume follows it here, so the
 * game builds the stock model that model is grafted onto. */
extern int jarkins_skins_card_known(int player,int character) __attribute__((weak));
/* The pick key a pack overwrote and the one it wrote, per slot and fighter, so a
 * card let go gives the game's own key back instead of leaving the pack's behind:
 * a leftover key disagrees with the costume the game built for the key pressed
 * now, and the fight comes out in the stock square costume. -2 = none held. */
static signed char pack_saved[2][NATIVES],pack_wrote[2][NATIVES];
static void pack_card_costume(unsigned p,unsigned id) {
    if(p>1 || id>=NATIVES)return;
    if(pack_saved[p][id]==-2)pack_wrote[p][id]=-2;
    /* The card is the gallery's even with its pack switched off (only the paint is off),
     * and the game builds the fight's model from the costume it names either way. */
    int card=(jarkins_skins_pack_card && jarkins_skins_pack_card(p,(int)id)) ||
             (jarkins_skins_card_known && jarkins_skins_card_known(p,(int)id));
    if(!card) {
        if(pack_saved[p][id]!=-2 && pick_key[p][id]==pack_wrote[p][id]) {
            pick_key[p][id]=pack_saved[p][id];pack_saved[p][id]=-2;
            fprintf(stderr,"Native models: P%u fighter %u, card let go: the pick key %d back\n",p+1,id,pick_key[p][id]);
        }
        return;
    }
    /* A pack whose tiles are one costume's other model (skin.txt's `model`, Jin's
     * BLUE & BLACK on circle's P4) draws that key's model: the game's costume word
     * alone would build the cross model, whose page its mapping.bin does not describe. */
    int key=jarkins_skins_pack_model?jarkins_skins_pack_model(p,(int)id):-1;
    if(key>=0 && key<=5 && pick_key[p][id]!=key) {
        if(pack_saved[p][id]==-2){pack_saved[p][id]=pick_key[p][id];pack_wrote[p][id]=(signed char)key;}
        pick_key[p][id]=(signed char)key;
        fprintf(stderr,"Native models: P%u pack card on fighter %u draws the key %d model\n",p+1,id,key);
    }
    /* The costume word is left as the button the player pressed gave it: the name
     * plate's colour is drawn from it (costume 0 punch red, 1 kick blue), so a pack
     * card that wrote it turned a kick costume's plate red. The model a card asks
     * for comes from the pack's own key instead (key above, and pack_key in
     * tekken3_native_model_variant), which needs no change to the word. */
}
static void choose(unsigned p,unsigned id) {
    read_natives();                         /* before any card opened: the CPU's draw, a bench */
""",
    ),
    (
        r"""static void choose(unsigned p,unsigned id) {
    read_natives();                         /* before any card opened: the CPU's draw, a bench */
    int alt=-1;
    if(bench()>=0)alt=bench()?bench_alternative(id):-1;
""",
        r"""static void choose(unsigned p,unsigned id) {
    pack_card_costume(p,id);
    read_natives();                         /* before any card opened: the CPU's draw, a bench */
    int alt=-1;
    if(bench()>=0)alt=bench()?bench_alternative(id):-1;
""",
    ),
    (
        r"""        for(unsigned p=0;p<2;p++){tekken3_native_moves_set(p,0,NULL,0,NULL);chosen_id[p]=-1;}
    if(screen!=TEKKEN3_SCREEN_LOADING)return;
    for(unsigned p=0;p<2;p++)choose(p,psx_mod_read_half(TEKKEN3_FIGHTER_IDS+p*2));
}

/* The MOVESET card, drawn by the game's GPU over the top of the portrait
""",
        r"""        for(unsigned p=0;p<2;p++){tekken3_native_moves_set(p,0,NULL,0,NULL);chosen_id[p]=-1;}
    if(screen!=TEKKEN3_SCREEN_LOADING)return;
    for(unsigned p=0;p<2;p++)choose(p,psx_mod_read_half(TEKKEN3_FIGHTER_IDS+p*2));
    /* The loading screen runs for many frames and the game reloads its choice
     * from here: the costume is put back every frame, so the model is built
     * with 0 even when a frame restores the card's own costume word. */
    for(unsigned p=0;p<2;p++)pack_card_costume(p,psx_mod_read_half(TEKKEN3_FIGHTER_IDS+p*2));
}

/* The MOVESET card, drawn by the game's GPU over the top of the portrait
""",
    ),
    (
        r"""    TEKKEN3_KEEP_BLOCK(native_moves,buffers[1]);
}
""",
        r"""    TEKKEN3_KEEP_BLOCK(native_moves,buffers[1]);
    /* The Jarkins add-on's pack-card bookkeeping (pack_card_costume). */
    TEKKEN3_KEEP(native_moves,pack_saved); TEKKEN3_KEEP(native_moves,pack_wrote);
}
""",
    ),
)
# The guest costume cards' L1 wiring, in the Expanded's own roster: the gallery is
# told which fighter each cursor is on, because every guest shares the stock
# "guest" portrait (21) and would otherwise list nothing. A roster that already sets
# it (this tree's own, or an Expanded that carries it) is left alone.
GUEST_SOURCE = 'src/tekken3_ttt1_roster.c'
GUEST_MARK = 'tekken3_outfits_set_character'
GUEST_EDITS = (
    (
        r"""#include "tekken3_ttt1_roster.h"
""",
        r"""#include "tekken3_ttt1_roster.h"
#include "tekken3_outfits.h"
""",
    ),
    (
        r"""    tekken3_roster_portraits_tick(state);
""",
        r"""    tekken3_roster_portraits_tick(state);
    gallery_character(state);
""",
    ),
    (
        r"""void tekken3_ttt1_roster_tick(void) {
""",
        r"""/* The L1 gallery is told which fighter each cursor is on: the byte it reads
 * (the held portrait, 0x80098106 + player) is 21 for every guest, the stock
 * "guest" portrait, so a guest's own cards could never be listed and L1 did
 * nothing. A guest or DR character under the cursor passes its own id.
 * Natives pass -1, which leaves the byte to name them as before. */
static void gallery_character(unsigned state) {
    for(int p=0;p<2;p++) {
        int character=-1;
        if(state==TEKKEN3_SCREEN_SELECTOR &&
           psx_mod_read_word(TEKKEN3_SELECTOR_OVERLAY)==TEKKEN3_SELECTOR_OVERLAY_CODE) {
            unsigned under=cursor_character(p);
            if(tekken3_guest_character(under)>=0 || tekken3_dr_character(under)>=0)
                character=(int)under;
        }
        tekken3_outfits_set_character(p,character);
    }
}
void tekken3_ttt1_roster_tick(void) {
""",
    ),
)

# The game files this add-on changes are copied here first, so a failed build or a
# removal can put them back (the Expanded's "free up disk space" deletes the Expanded's
# own workspace/, not the add-on's). restore_game_backups() puts them all back; the
# window runs it when its build fails, and `jarkins_install.py --restore` does the same.
BACKUP_DIR = ADDON / 'workspace' / 'game-backup'


def backup_game_file(root: Path, relative: str) -> None:
    """Keep the first copy of a game file before the add-on changes it."""
    target = BACKUP_DIR / relative
    if target.is_file():
        return
    try:
        data = (root / relative).read_bytes()
    except OSError:
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)


def restore_game_backups(root: Path) -> str:
    """Put every game file this add-on changed back as it was before."""
    if not BACKUP_DIR.is_dir():
        return 'Backups  there is no copy of the game files to put back.'
    restored = 0
    for backup in sorted(BACKUP_DIR.rglob('*')):
        if not backup.is_file():
            continue
        relative = backup.relative_to(BACKUP_DIR)
        target = root / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(backup.read_bytes())
        restored += 1
    return f'Backups  {restored} game file(s) put back as they were before the add-on changed them.'


def r1_state(text: str) -> str:
    """'patched' (this add-on's whole patch, on 1.7.0's source), 'stock' (a stock
    1.7.0 file this patch was written against), 'older' (a file carrying an older
    install of this add-on, or the stock source of an older Expanded: neither can
    be patched from here) or 'unknown' (not one this add-on knows)."""
    if all(marker in text for marker in R1_PATCHED + R1_EXPANDED) and 'PAD_R3' not in text:
        return 'patched'
    if all(marker in text for marker in R1_STOCK + R1_EXPANDED):
        return 'stock'
    if any(marker in text for marker in R1_OLDER):
        return 'older'
    if all(marker in text for marker in R1_STOCK):
        return 'older'                      # a stock file of an older Expanded
    return 'unknown'


def _edits(text: str, edits, name: str) -> str:
    """Every edit has to be there exactly once: a file this was not written
    against raises instead of being half-changed."""
    for old, new in edits:
        found = text.count(old)
        if found != 1:
            raise ValueError(f'{name}: an edit matches {found} times: {old.splitlines()[0].strip()[:60]}')
        text = text.replace(old, new, 1)
    return text


def r1_source(text: str) -> str:
    """A stock file with the add-on's whole patch in it."""
    return _edits(text, PATCH_EDITS, 'the add-on')


def ensure_r1_bind(root: Path) -> str:
    """The add-on's patch of <Expanded>/src/tekken3_native_moves.c: the key that
    picked each fighter and the model rules the skin packs need. Returns the line
    for the window and the log; the file is written only when it is a stock 1.7.0
    file every edit applies to, and its line endings are kept as they are."""
    path = root / CORE_SOURCE
    try:
        raw = path.read_bytes()
    except OSError:
        return 'Native moves  the game\'s own source is not in this folder: skipped.'
    eol = '\r\n' if b'\r\n' in raw else '\n'
    text = raw.decode('utf-8', 'replace').replace('\r\n', '\n')
    state = r1_state(text)
    if state == 'patched':
        return 'Native moves  the source already carries the add-on\'s patch: nothing to do.'
    if state == 'older':
        return ('Native moves  this Expanded is older than this add-on needs (its '
                + CORE_SOURCE + ' is not 1.7.0\'s): run "Setup Tekken 3.cmd" to update '
                'Tekken 3 Expanded, then open this again. The source is left as it is.')
    if state == 'unknown':
        return ('Native moves  this Expanded\'s ' + CORE_SOURCE + ' is not one this add-on knows: '
                'left alone.')
    try:
        patched = r1_source(text)
    except ValueError as error:
        return f'Native moves  not added ({error}): the source is left as it is.'
    backup_game_file(root, CORE_SOURCE)
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write(patched.replace('\n', eol))
    return 'Native moves  the add-on\'s patch written into the game\'s own source: the build compiles it in.'


def guest_state(text: str) -> str:
    """'patched' when the roster already names the gallery's character (this tree's own,
    or an Expanded that carries the wiring), 'stock' when every guest edit applies, else
    'unknown' - left alone rather than half-changed."""
    if GUEST_MARK in text:
        return 'patched'
    if all(text.count(old) == 1 for old, _ in GUEST_EDITS):
        return 'stock'
    return 'unknown'


def ensure_guest_cards(root: Path) -> str:
    """The guest costume packs' L1 cards: the roster names the guest under each cursor
    to the gallery (tekken3_outfits_set_character). Returns the line for the window and
    the log; the file is written only when every edit applies to it once."""
    path = root / GUEST_SOURCE
    try:
        raw = path.read_bytes()
    except OSError:
        return 'Guest cards  the game\'s own roster is not in this folder: skipped.'
    eol = '\r\n' if b'\r\n' in raw else '\n'
    text = raw.decode('utf-8', 'replace').replace('\r\n', '\n')
    state = guest_state(text)
    if state == 'patched':
        return 'Guest cards  the roster already names the guest under the cursor: nothing to do.'
    if state == 'unknown':
        return ('Guest cards  this Expanded\'s ' + GUEST_SOURCE + ' is not one this add-on '
                'knows: left alone.')
    try:
        patched = _edits(text, GUEST_EDITS, 'the guest cards')
    except ValueError as error:
        return f'Guest cards  not added ({error}): the roster is left as it is.'
    backup_game_file(root, GUEST_SOURCE)
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write(patched.replace('\n', eol))
    return 'Guest cards  the roster names each cursor\'s guest to the L1 gallery: the build compiles it in.'


# The runtime pieces the add-on builds on, which an older Expanded does not have: the
# ten-slot gallery API the roster's guest cards and the skin packs call (stock's seven
# slots plus Jin, King and Yoshimitsu), and the renderer's skin-pack readers. The add-on's
# own src/ and its patch of src/tekken3_native_moves.c call them, so an older tree does
# not compile past them. <addon>/runtime/ holds the four files, and they go in only over
# the one stock shape they were taken forward from - a tree that already carries them, or
# that is newer, is left alone. The setup step runs after the Expanded's update has
# extracted its own files again.
RUNTIME_DIR = 'runtime'
RUNTIME_FILES = (
    'psxrecomp/runtime/include/tekken3_outfits.h',
    'psxrecomp/runtime/src/tekken3_outfits.c',
    'psxrecomp/runtime/include/gpu_gl_renderer.h',
    'psxrecomp/runtime/src/gpu_gl_renderer.c',
)
# The ten-slot gallery these copies were taken forward from (1.7.0's stock seven plus
# Jin, King and Yoshimitsu). Anything else is not something they can be dropped into:
# the slots after Heihachi are what the add-on's packs index, and they have to sit in
# the enum the renderer's shader kinds use.
RUNTIME_HEADER = 'psxrecomp/runtime/include/tekken3_outfits.h'
# The stock copies of the four files (1.7.0 carries 1.6.5's). All four must match
# before any one is written: a tree that has changed one of them is left as it is.
RUNTIME_STOCK = {
    'psxrecomp/runtime/include/tekken3_outfits.h': '4440d17fafb9ad19ed074c0eaf58320992e421b62e440f2788015337e6a83c8c',
    'psxrecomp/runtime/src/tekken3_outfits.c': '9b0ea90feceac37cc5e74d85b7beee44a7991ea160e029b8dca9a143a717604e',
    'psxrecomp/runtime/include/gpu_gl_renderer.h': 'fffdd59f767950e15bea26492c015292d883adc6ccbb1e44906be51a42df6348',
    'psxrecomp/runtime/src/gpu_gl_renderer.c': 'a30e6b0efb3e4add2a6d7cfc3afeab886d7dfe3b611039188c29857435fdc5eb',
}

# The Expanded's own src/, as this release was built from. The add-on's hooks live
# in the game's core source - the guest costume keys are read in
# src/tekken3_ttt1_mod.c - so a copy of the add-on alone leaves an older src/ behind,
# and the keys only log the card they picked while the fight draws the launch files.
# Every .c/.h of the tree is in <addon>/core-src, and the setup writes the ones that
# differ into src/ before the build.
CORE_DIR = 'core-src'

# A skin card replaced a player's guest costume files in mods/ttt1: the catalog reads them
# again, the way a change of guest does (1.7.0 keeps select_guest() and bump() there).
# Its only caller is the add-on's own jarkins_skins.c, which declares it weak, so a
# game source without the hook still links.
COSTUME_SOURCE = 'src/tekken3_ttt1_catalog.c'
COSTUME_MARK = 'tekken3_guest_costume_files_changed'
# The hook the added function calls. Only the 1.7.0 game source this add-on ships
# carries it (declared in src/tekken3_ttt1_assets.h, defined in
# src/tekken3_ttt1_mod.c). Writing the catalog edit into a src/ without it is the
# compile error of issue #7 (call to undeclared function
# 'tekken3_ttt1_guest_files_changed'), so the edit is made only when the source
# holds both the declaration and the definition - and a hook an older release wrote
# into a catalog whose source has neither is taken back out.
COSTUME_HOOK = 'tekken3_ttt1_guest_files_changed'
COSTUME_DECL = ('src/tekken3_ttt1_assets.h', 'src/tekken3_ttt1_mod.c')
COSTUME_EDITS = (
    (
        r"""    for(unsigned i=0;i<3;i++){all[i]->generation=generation+1;all[i]->moves_generation=moves+1;}
}
/* source: the natives.txt column, "ttt1" (or NULL) for <Name>-TTT1-*, any""",
        r"""    for(unsigned i=0;i<3;i++){all[i]->generation=generation+1;all[i]->moves_generation=moves+1;}
}
/* A skin card replaced this player's guest costume files in mods/ttt1: the
 * roster reads them again, the same path a change of guest takes. */
void tekken3_guest_costume_files_changed(unsigned player) {
    if(player>1)return;
    tekken3_roster_select_guest();
    bump(player);
    tekken3_ttt1_guest_files_changed(player);
    LOG_INFO("P%u costume files changed, reading them again",player+1);
}
/* source: the natives.txt column, "ttt1" (or NULL) for <Name>-TTT1-*, any""",
    ),
)


# The outfit gallery's own accept: the button a card hands the game. The add-on's packs
# are picked there, and a pack card of a stock fighter must never reach the fight as
# Start - Start is that fighter's third costume, and a fighter whose third costume has no
# model (King) has his fight built on a model with no parts, so the emulator jumps
# through pointers that were never filled and the game freezes. The card data no longer
# binds one to Start, and this keeps a later card from doing it. The whole file is
# written over an older runtime (ensure_runtime); 1.7.0's stock gallery does not carry
# it, so the one change is written into it, once, the way the roster's hook is.
GALLERY_SOURCE = 'psxrecomp/runtime/src/tekken3_outfits.c'
GALLERY_MARK = 'static uint16_t card_button(const Tekken3OutfitEntry *e) {'
# The edits are held as they were written; a file reads them with LF line endings
# (_gallery_edits), so a copy of this source with CRLF is the same patch.
GALLERY_EDITS = (
    (
        r"""static int take_card(int p,uint16_t key) {""",
        r"""/* The button the game is given for an accepted card. A pack card of a stock fighter
 * never confirms with Start (or R3, which the game is handed as Start): Start is that
 * fighter's third costume, and on a fighter whose third costume has no model (King's
 * TTT1 files stop at P4) the fight is built on a model with no parts - the actor then
 * jumps through pointers that were never filled and the emulator freezes at address 0.
 * A pack card asks for its model by the pack (skin.txt's `model`, or start_model's own
 * rule), never by the button, so the card is confirmed with kick instead: a costume
 * every stock fighter has. A guest's card (23 and up) keeps its button - a guest
 * brings its own model, third costume included. */
static uint16_t card_button(const Tekken3OutfitEntry *e) {
 if(!e)return 0;
 if(e->extra && e->skin<0 && (e->confirm==0x0008 || e->confirm==0x0004) &&
    e->character>=0 && e->character<23)return 0x4000;
 return e->confirm;
}
static int take_card(int p,uint16_t key) {""",
    ),
    (
        r"""choice[p][c]=i;card_chosen[p]=1;committed[p]=-1;confirmation[p]=key;""",
        r"""choice[p][c]=i;card_chosen[p]=1;committed[p]=-1;confirmation[p]=card_button(e);""",
    ),
    (
        r"""card_chosen[player]=1;committed[player]=-1;confirmation[player]=key;""",
        r"""card_chosen[player]=1;committed[player]=-1;confirmation[player]=card_button(e);""",
    ),
    (
        r"""if(e){committed[p]=e->skin;confirmation[p]=e->confirm;pending[p]=24;locked[p]=1;card_chosen[p]=1;}}""",
        r"""if(e){committed[p]=e->skin;confirmation[p]=card_button(e);pending[p]=24;locked[p]=1;card_chosen[p]=1;}}""",
    ),
)


def _gallery_edits():
    """GALLERY_EDITS with LF line endings, the way the source file is read."""
    crlf = chr(13) + chr(10)
    return [(old.replace(crlf, chr(10)), new.replace(crlf, chr(10))) for old, new in GALLERY_EDITS]


def ensure_gallery_guard(root: Path) -> str:
    """The gallery's accept hands a stock fighter's pack card Kick, never Start.

    Returns the line for the window and the log; the file is written only when every
    edit applies to it once, and its line endings are kept as they are.
    """
    path = root / GALLERY_SOURCE
    crlf = chr(13) + chr(10)
    try:
        raw = path.read_bytes()
    except OSError:
        return "Gallery  the game's own gallery source is not in this folder: skipped."
    eol = crlf if crlf.encode() in raw else chr(10)
    text = raw.decode('utf-8', 'replace').replace(crlf, chr(10))
    if GALLERY_MARK in text:
        return 'Gallery  a pack card of a stock fighter is already kept off Start.'
    try:
        patched = _edits(text, _gallery_edits(), 'the gallery')
    except ValueError as error:
        return f'Gallery  not added ({error}): the gallery is left as it is.'
    backup_game_file(root, GALLERY_SOURCE)
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write(patched.replace(chr(10), eol))
    return ('Gallery  a pack card of a stock fighter can no longer confirm with Start: '
            'the build compiles it in.')

def ensure_runtime(root: Path) -> str:
    """The gallery, skin-pack and costume-hook pieces this add-on builds on, in the
    Expanded they were taken forward from (1.7.0 carries the same four). Returns the line for the window
    and the log. All four files are checked first; they are written whole only when
    all four are stock copies, so half a patch is never left behind."""
    targets = {relative: root / relative for relative in RUNTIME_FILES}
    digests = {}
    for relative, target in targets.items():
        try:
            digests[relative] = hashlib.sha256(target.read_bytes()).hexdigest()
        except OSError:
            return 'Runtime  the game\'s own gallery files are not in this folder: skipped.'
    sources = {relative: ADDON / RUNTIME_DIR / Path(relative).name for relative in RUNTIME_FILES}
    for source in sources.values():
        if not source.is_file():
            return f'Runtime  {source.name} is missing from this download: the build cannot link.'
    if not all(digests[relative] == RUNTIME_STOCK[relative] for relative in RUNTIME_FILES):
        try:
            header = targets[RUNTIME_HEADER].read_text(encoding='utf-8', errors='replace')
            renderer_h = targets[RUNTIME_FILES[2]].read_text(encoding='utf-8', errors='replace')
        except OSError:
            return 'Runtime  the game\'s own gallery header is not in this folder: skipped.'
        if 'tekken3_outfits_set_character' in header and 'gl_renderer_reload_character_texture_pack' in renderer_h:
            return 'Runtime  this Expanded already has the gallery and skin-pack pieces: nothing to do.'
        return ('Runtime  this Expanded\'s gallery and renderer files are not the stock copies '
                'these pieces fit: the files are left as they are. Run "Setup Tekken 3.cmd" to '
                'update Tekken 3 Expanded, or use the add-on built for this version.')
    for relative in RUNTIME_FILES:
        backup_game_file(root, relative)
        target = targets[relative]
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(sources[relative].read_bytes())
    return ('Runtime  the add-on\'s gallery and skin-pack pieces written ('
            + ', '.join(Path(name).name for name in RUNTIME_FILES)
            + '): the build compiles them in.')

def ensure_guest_costumes(root: Path) -> str:
    """The catalog's costume-files hook, which the skin cards call when they replace a
    guest's costume. Returns the line for the window and the log.

    The hook calls tekken3_ttt1_guest_files_changed, which only the 1.7.0 game source
    this add-on ships carries: the catalog is edited only when the source declares and
    defines it. A catalog that already carries the hook is left alone when the source
    has it; an older release's hook is taken back out when the source has not - without
    it the add-on still links (jarkins_skins.c declares it weak). Any other source is
    left as it is.
    """
    path = root / COSTUME_SOURCE
    try:
        raw = path.read_bytes()
    except OSError:
        return 'Guest costumes  the game\'s own catalog is not in this folder: skipped.'
    eol = '\r\n' if b'\r\n' in raw else '\n'
    text = raw.decode('utf-8', 'replace').replace('\r\n', '\n')
    declared = True
    for relative in COSTUME_DECL:
        try:
            source = (root / relative).read_text(encoding='utf-8', errors='replace')
        except OSError:
            source = ''
        if COSTUME_HOOK not in source:
            declared = False
            break
    if COSTUME_MARK in text:
        if declared:
            return 'Guest costumes  the catalog already reads them again: nothing to do.'
        try:
            reverted = _edits(text, [(new, old) for old, new in COSTUME_EDITS],
                              'the guest costumes')
        except ValueError as error:
            return ('Guest costumes  the catalog carries the ' + COSTUME_MARK + ' hook this '
                    'game source cannot call, and it could not be taken out (' + str(error)
                    + '): the catalog is left as it is. Use the add-on built for this Expanded.')
        backup_game_file(root, COSTUME_SOURCE)
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(reverted.replace('\n', eol))
        return ('Guest costumes  the catalog hook is taken back out: this game source has no '
                + COSTUME_HOOK + ' hook for it to call, so the build compiles without it.')
    if not declared:
        return ('Guest costumes  this Expanded\'s game source has no ' + COSTUME_HOOK
                + ' hook for the catalog to call: left as it is.')
    try:
        patched = _edits(text, COSTUME_EDITS, 'the guest costumes')
    except ValueError as error:
        return f'Guest costumes  not added ({error}): the catalog is left as it is.'
    backup_game_file(root, COSTUME_SOURCE)
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write(patched.replace('\n', eol))
    return ('Guest costumes  the catalog reads a guest\'s costume files again when a skin '
            'card replaces them: the build compiles it in.')


def core_digest(files: dict[str, bytes]) -> str:
    """One digest over a name -> bytes set, in sorted order (both sides use this)."""
    h = hashlib.sha256()
    for name in sorted(files):
        h.update(name.encode('utf-8') + b'\0' + files[name] + b'\0')
    return h.hexdigest()


def core_shape() -> dict[str, str]:
    """The src/ generations this download knows: 'release', 'base' and, when named,
    'stale'."""
    shape = {}
    try:
        text = (ADDON / CORE_DIR / 'shape.txt').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return shape
    for line in text.splitlines():
        if '=' in line and not line.startswith('#'):
            key, _, value = line.partition('=')
            shape[key.strip()] = value.strip()
    return shape


def ensure_core_sources(root: Path) -> str:
    """The Expanded's own src/, written only over the generation they came from.

    The add-on's hooks are in the game's core source (the guest costume keys in
    src/tekken3_ttt1_model_files.c and src/tekken3_ttt1_mod.c, the gallery wiring
    in src/tekken3_ttt1_roster.c and src/tekken3_ttt1_catalog.c), so an Expanded
    whose src/ predates them compiles the pick away. <addon>/core-src carries this
    release's src/ and shape.txt, the digests of this release, the base tree the
    hook files were taken forward from, and the stale half-patched tree a failed
    0.4.0 install on stock 1.7.0 left (its guest card and guest costume edits,
    issue #7).

    The step writes only when the install's src is one of those: the base (an
    Expanded this add-on has not written its hooks into yet) and the stale 0.4.0
    leftover are upgraded, this release is left alone. Any other shape - a newer
    Expanded, or one already carrying someone else's changes - is left as it is,
    the way the runtime step leaves a gallery header it was not taken from.
    """
    source_dir = ADDON / CORE_DIR
    target_dir = root / 'src'
    if not source_dir.is_dir():
        return 'Core sources  this download carries no core-src/: skipped.'
    if not target_dir.is_dir():
        return 'Core sources  this Expanded has no src/ folder: skipped.'
    shape = core_shape()
    if not shape.get('release') or not shape.get('base'):
        return 'Core sources  this download has no src digests: skipped.'
    shipped = {}
    for source in sorted(source_dir.iterdir()):
        if not source.is_file() or source.suffix.lower() not in ('.c', '.h'):
            continue
        shipped[source.name] = source.read_bytes()
    if not shipped:
        return 'Core sources  this download carries no sources: skipped.'
    installed, missing = {}, []
    for name in shipped:
        try:
            installed[name] = (target_dir / name).read_bytes()
        except OSError:
            missing.append(name)
    if missing:
        return ('Core sources  this Expanded\'s src/ is missing ' + ', '.join(missing[:4])
                + (' and more' if len(missing) > 4 else '')
                + ': it is not the tree these sources were taken from, left as it is.')
    current = core_digest(installed)
    if current == shape['release']:
        return f'Core sources  all {len(shipped)} files already match this release: nothing to do.'
    known = {shape['base']}
    if shape.get('stale'):
        known.add(shape['stale'])
    if current not in known:
        return ('Core sources  this Expanded\'s src/ is not the one these sources were '
                'taken from (a newer Expanded, or one with other changes): left as it is. '
                'Run "Setup Tekken 3.cmd" to update Tekken 3 Expanded, or use the add-on '
                'built for this version.')
    written = []
    for name, data in shipped.items():
        if installed[name] != data:
            backup_game_file(root, 'src/' + name)
            (target_dir / name).write_bytes(data)
            written.append(name)
    if not written:
        return f'Core sources  all {len(shipped)} files already match: nothing to do.'
    return ('Core sources  ' + str(len(written)) + ' file(s) written ('
            + ', '.join(written[:6]) + (', ...' if len(written) > 6 else '')
            + '): the build compiles them in.')


def ensure_pack_files() -> str:
    """The packs' own files, written from their patches.

    Neither kind of pack's data is in this download: a skin pack's atlases are
    the pack's art and, for every part it leaves alone, the game's own, and a
    guest pack's model and textures are TTT1's. Each pack ships as a patch
    (tools/data/pack-patches) keyed to the player's discs, and
    tools/pack_patches.py writes the files back from it, byte for byte, before
    the build stages the packs. On the author's machine - where the files are
    already there - the patches hold exactly those files, so nothing is written.
    """
    sys.path.insert(0, str(ADDON / 'tools'))
    try:
        import pack_patches
        pack_patches.apply()
    except SystemExit as error:
        raise RuntimeError(f'the packs could not be written ({error})') from error
    return 'Skin and guest packs  written from their patches, keyed to your own discs.'


def version() -> str:
    """addon.cmake's JARKINS_VERSION, for the window's title line."""
    try:
        text = (ADDON / 'addon.cmake').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return ''
    m = re.search(r'set\(\s*JARKINS_VERSION\s+"([^"]+)"', text)
    return m[1] if m else ''


def digest(path: Path) -> str:
    """The Expanded's own digest of a file (launcher/setup_backend.py's): what
    .setup/ready.json keeps for each add-on's addon.cmake."""
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def expanded_backend():
    """The Expanded's setup module (internal to it, docs/COMPAT.md): None if it cannot be loaded."""
    try:
        import setup_backend
        return setup_backend
    except Exception:   # noqa: BLE001 - its absence is the problem() case
        return None


def problem() -> str | None:
    """Why the add-on cannot be installed yet, or None."""
    if not (ADDON / 'addon.cmake').is_file():
        return ('This jarkins folder has lost its addon.cmake. Extract the download again, '
                'drag the folder into the Expanded again, then open this once more.')
    if not (ROOT / 'game.toml').is_file() or not (ROOT / 'launcher/setup_backend.py').is_file():
        place = os.path.join('<Tekken 3 Expanded>', 'addons', 'jarkins')
        return (f'This folder is not inside Tekken 3 Expanded. It belongs at {place} - a folder '
                'of its own, not inside another add-on\'s folder and not in mods\\. Drag the '
                'whole jarkins folder into the Expanded\'s own addons folder and open this again.')
    if not (ROOT / '.setup/ready.json').is_file() or not (ROOT / 'build-release/CMakeCache.txt').is_file():
        return (f'Tekken 3 Expanded has not been set up yet. Run "Setup Tekken 3.cmd" in {ROOT} '
                'first and let it finish (the game starts), close the game, then open this again.')
    return None


def build_state() -> tuple[str, str]:
    """What the window's button does, and the line under the status:
    ('play', why nothing needs building) when the game already has this copy of
    the add-on, else ('build', why it is built again)."""
    try:
        state = json.loads((ROOT / '.setup/ready.json').read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return 'build', 'The Expanded\'s setup state cannot be read: the game is built again.'
    left_out = state.get('addons_left_out') or []
    if ADDON.name in left_out:
        return 'build', ('The last build left this add-on out - .setup\\setup.log in the Expanded '
                         'folder says why. Install builds again.')
    listed = {}
    for entry in state.get('addons') or []:
        if isinstance(entry, list) and len(entry) == 2:
            listed[entry[0]] = entry[1]
    if listed.get(ADDON.name) != digest(ADDON / 'addon.cmake') or not EXE.is_file():
        return 'build', 'This copy of the add-on is not in the game yet: Install & play builds it in.'
    return 'play', 'The game already has this copy of the add-on: nothing needs building.'


def game_running() -> bool:
    """build-release's game is running: a running game cannot be built again."""
    try:
        if WINDOWS:
            # tasklist prints in the console's (OEM) code page, in the system's language.
            out = subprocess.run(['tasklist', '/fi', 'imagename eq ' + EXE.name, '/fo', 'csv', '/nh'],
                                 capture_output=True, text=True, encoding='oem', errors='replace',
                                 creationflags=subprocess.CREATE_NO_WINDOW).stdout or ''
            return EXE.name.lower() in out.lower()
        target = EXE.resolve()
        out = subprocess.run(['ps', '-A', '-o', 'comm='], capture_output=True, text=True,
                             errors='replace').stdout or ''
        for line in out.splitlines():
            line = line.strip()
            if line and (line == str(target) or (line.endswith('/' + EXE.name) and Path(line).resolve() == target)):
                return True
    except OSError:
        pass
    return False


def open_file(path: Path) -> None:
    if WINDOWS:
        os.startfile(str(path))
    else:
        subprocess.Popen(['open' if MAC else 'xdg-open', str(path)])


def popen_options() -> dict:
    """The build's process: no console window on Windows; elsewhere a session of
    its own, so that stop() reaches the compilers it starts."""
    if WINDOWS:
        return {'creationflags': subprocess.CREATE_NO_WINDOW}
    return {'start_new_session': True}


def stop(process: subprocess.Popen) -> None:
    if process.poll() is not None:
        return
    if not WINDOWS:
        try:
            os.killpg(process.pid, signal.SIGTERM)
            return
        except OSError:
            pass
    process.terminate()


class Job:
    """Windows owns the build's worker tree, so Cancel also stops the compilers:
    the Expanded's own ProcessJob when it has one."""
    def __init__(self):
        self.job = None
        if not WINDOWS:
            return
        try:
            from easy_launcher import ProcessJob
            self.job = ProcessJob()
        except Exception:   # noqa: BLE001 - without it Cancel stops the build's own process only
            self.job = None

    def assign(self, process) -> None:
        if self.job:
            try:
                self.job.assign(process)
            except OSError:
                pass

    def close(self) -> None:
        if self.job:
            self.job.close()
            self.job = None


def gui(test_hook=None) -> None:
    import tkinter as tk
    from tkinter import ttk

    class App:
        def __init__(self):
            self.window = tk.Tk()
            self.window.title('Tekken 3 Expanded — Jarkins add-on')
            self.window.configure(bg='#11131b')
            self.window.resizable(False, False)
            self.events = queue.Queue()
            self.process = None
            self.job = None
            self.busy = False
            self.epoch = 0
            self.error = ''
            s = ttk.Style(self.window)
            s.theme_use('clam')
            s.configure('.', font=(FONT, 10), background='#11131b', foreground='#ececf2')
            s.configure('TFrame', background='#11131b')
            s.configure('TLabel', background='#11131b', foreground='#ececf2')
            s.configure('Muted.TLabel', foreground='#a9adbd')
            s.configure('Title.TLabel', font=(FONT, 25, 'bold'))
            s.configure('TButton', background='#2d3242', foreground='#f4f4f7', padding=(14, 8), borderwidth=0)
            s.map('TButton', background=[('active', '#404758'), ('disabled', '#20232d')])
            s.configure('Play.TButton', background='#744bd7', font=(FONT, 12, 'bold'), padding=(20, 12))
            s.map('Play.TButton', background=[('active', '#8862e8'), ('disabled', '#393247')])
            s.configure('TProgressbar', background='#9775ea', troughcolor='#232735', borderwidth=0)
            root = ttk.Frame(self.window, padding=28)
            root.pack(fill='both', expand=True)
            ttk.Label(root, text='Jarkins for Tekken 3 Expanded', style='Title.TLabel').pack(anchor='w')
            ttk.Label(root, text='ALPHA ' + version() + ' · built into the game by its own build',
                      style='Muted.TLabel').pack(anchor='w', pady=(4, 22))
            ttk.Label(root, text='Installs: ' + INSTALLS, wraplength=590, justify='left').pack(anchor='w', pady=(0, 14))
            ttk.Label(root, text='Uses the Expanded’s own Python and compilers; the first build takes a few minutes.\n'
                      'Your mod settings and game data stay. Nothing is uploaded.\n'
                      'Switch the mods on in the game’s Mods tab, Jarkins group.',
                      style='Muted.TLabel', justify='left').pack(anchor='w', pady=(0, 20))
            self.problem = problem()
            what, why = ('build', '') if self.problem else build_state()
            self.action = what
            self.status = tk.StringVar(value='Tekken 3 Expanded is not ready' if self.problem
                                       else 'Ready to play' if what == 'play' else 'Ready to install')
            self.detail = tk.StringVar(value=self.problem or why or f'Tekken 3 Expanded: {ROOT}')
            ttk.Label(root, textvariable=self.status, font=(FONT, 11, 'bold'), wraplength=585).pack(anchor='w')
            ttk.Label(root, textvariable=self.detail, style='Muted.TLabel', wraplength=585,
                      justify='left').pack(anchor='w', pady=(5, 10))
            self.progress = ttk.Progressbar(root, mode='determinate', maximum=1000, length=590)
            self.progress.pack(fill='x', pady=(0, 16))
            if what == 'play' and not self.problem:
                self.progress.configure(value=1000)
            actions = ttk.Frame(root)
            actions.pack(fill='x')
            text = 'Play' if what == 'play' and not self.problem else 'Install & play'
            self.primary = ttk.Button(actions, text=text, style='Play.TButton',
                                      command=self.play if text == 'Play' else self.start)
            self.primary.pack(side='right')
            self.cancel_button = ttk.Button(actions, text='Cancel', command=self.cancel, state='disabled')
            self.cancel_button.pack(side='right', padx=(0, 9))
            ttk.Button(actions, text='Open setup log', command=self.open_log).pack(side='left')
            if self.problem:
                self.primary.configure(state='disabled')
            self.window.protocol('WM_DELETE_WINDOW', self.close)
            self.window.after(100, self.poll)
            self.window.update_idletasks()
            width, height = self.window.winfo_reqwidth(), self.window.winfo_reqheight()
            x = max(0, (self.window.winfo_screenwidth() - width) // 2)
            y = max(0, (self.window.winfo_screenheight() - height) // 2)
            self.window.geometry(f'+{x}+{y}')

        def set_busy(self, value: bool) -> None:
            self.busy = value
            self.primary.configure(state='disabled' if value else 'normal')
            self.cancel_button.configure(state='normal' if value else 'disabled')

        def set_progress(self, fraction: float) -> None:
            value = int(max(0.0, min(1.0, fraction)) * 1000)
            if value > self.progress['value']:      # forward only: the build runs more than once
                self.progress.configure(value=value)

        def start(self) -> None:
            if game_running():
                self.status.set('Close the game first')
                self.detail.set('Tekken 3 Expanded is running: a running game cannot be built again.')
                return
            self.epoch += 1
            self.error = ''
            self.set_busy(True)
            self.progress.configure(value=0)
            self.status.set('Starting the build')
            self.detail.set('The Expanded’s setup rebuilds the game with the add-on in place.')
            threading.Thread(target=self.work, args=(self.epoch,), daemon=True).start()

        def work(self, epoch: int) -> None:
            """The Expanded's own update, in a process of its own; its plain
            progress lines (setup_backend.py --text) go to the log and the window."""
            env = dict(os.environ, PYTHONUTF8='1', PYTHONIOENCODING='utf-8')
            python = Path(sys.executable).with_name('python.exe') if WINDOWS else Path(sys.executable)
            command = [str(python), '-u', '-c', UPDATE_RUNNER, str(ROOT), ADDON.name]
            shown = [str(python), '-u', str(ROOT / 'launcher/setup_backend.py'), '--update', '--text']
            LOG.parent.mkdir(parents=True, exist_ok=True)
            with LOG.open('w', encoding='utf-8') as log:
                log.write('> ' + ' '.join(shown) + '\n')
                try:
                    process = subprocess.Popen(command, cwd=str(ROOT), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                               stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace',
                                               env=env, **popen_options())
                except OSError as error:
                    self.events.put((epoch, ('error', f'Could not start the Expanded’s setup: {error}')))
                    return
                job = Job()
                job.assign(process)
                self.process, self.job = process, job
                try:
                    for line in process.stdout:
                        log.write(line)
                        log.flush()
                        self.events.put((epoch, ('line', line.rstrip())))
                    code = process.wait()
                finally:
                    job.close()
            if code:
                self.events.put((epoch, ('failed', code)))
            else:
                self.events.put((epoch, ('done',)))

        def on_line(self, line: str) -> None:
            if not line or line.startswith('> '):
                return
            m = re.match(r'(.+?):\s*(\d+)\s*/\s*(\d+)\s*$', line)      # the build's step counter
            if m:
                self.status.set('Building the game with the add-on')
                self.set_progress(int(m[2]) / max(1, int(m[3])))
                self.detail.set(f'Step {m[2]} of {m[3]}. Your mod settings and game data stay.')
                return
            if line.startswith('Error: '):
                self.error = line[len('Error: '):]
                return
            head, _, tail = line.partition('  ')
            head, tail = head.strip(), tail.strip()
            if head:
                self.status.set(head)
            if tail:
                self.detail.set(tail)
            if head.startswith('Ready to play'):
                self.set_progress(1.0)

        def poll(self) -> None:
            try:
                while True:
                    epoch, event = self.events.get_nowait()
                    if epoch != self.epoch:
                        continue
                    kind = event[0]
                    if kind == 'line':
                        self.on_line(event[1])
                    elif kind in ('failed', 'error'):
                        self.process = None
                        self.set_busy(False)
                        self.status.set('The build needs attention')
                        self.detail.set(self.error or
                                        'Open the setup log for details, then click Try again.')
                        self.primary.configure(text='Try again', command=self.start, state='normal')
                    elif kind == 'done':
                        self.process = None
                        self.set_busy(False)
                        self.set_progress(1.0)
                        self.status.set('Jarkins is built into the game')
                        self.detail.set('Play opens the launcher: tick what you want in the Mods tab, '
                                        'under Jarkins, then start the game.')
                        self.primary.configure(text='Play', command=self.play)
            except queue.Empty:
                pass
            self.window.after(100, self.poll)

        def play(self) -> None:
            try:
                backend = expanded_backend()
                if backend is not None:
                    backend.launch_game(settings=True)      # its launcher: the Mods tab is there
                else:
                    subprocess.Popen([str(ROOT / PLAY)], cwd=str(ROOT))
                self.window.destroy()
            except Exception as error:   # noqa: BLE001 - pythonw has no console: say it in the window
                self.status.set('Could not launch the game')
                self.detail.set(f'{error}. Start {PLAY} yourself.')

        def cancel(self) -> None:
            self.epoch += 1
            if self.job:
                self.job.close()
                self.job = None
            if self.process:
                stop(self.process)
            self.process = None
            self.set_busy(False)
            self.status.set('Build cancelled')
            self.detail.set('What is done is kept. Open this again whenever you are ready.')
            self.primary.configure(text='Try again', command=self.start, state='normal')

        def close(self) -> None:
            if self.busy:
                self.cancel()
            self.window.destroy()

        def open_log(self) -> None:
            if LOG.is_file():
                open_file(LOG)
            else:
                self.detail.set('The log appears when the build starts.')

    app = App()
    if test_hook:
        test_hook(app)
    app.window.mainloop()


def main() -> None:
    if '--restore' in sys.argv:
        try:
            print(restore_game_backups(ROOT))
        except OSError as error:
            print(f'The game files could not be put back: {error}')
        return
    if WINDOWS:
        try:
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass
    try:
        gui()
    except Exception as error:   # noqa: BLE001 - pythonw has no console: show it
        import tkinter as tk
        from tkinter import messagebox
        w = tk.Tk()
        w.withdraw()
        messagebox.showerror('Jarkins add-on', str(error))


if __name__ == '__main__':
    main()
