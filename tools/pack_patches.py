"""Jarkins' packs, kept as patches keyed to the player's own discs.

Two kinds of pack hold files this add-on did not draw:

  * a costume skin pack (mods/jarkins.skin.mods/jarkins.skin.<pack>/data): the
    fighter's texture atlas (`julia.rgba`, `jin.rgba`, `king.rgba`) and the
    `mapping.bin` that says where on the model each part of it goes - the pack's
    art, and for every part a pack leaves alone, the game's own;
  * a guest character pack (mods/guest-mods/<pack>/data): a TTT1 model and its
    textures as the model loader reads them (`<Guest>-TTT1-arcade-P<n>.3dm`,
    `.tim`, `.acc`, `.face`, `.relocs`).

Neither is in this repository. What is, under tools/data/pack-patches/, is one
`.jsp` per pack: its data files compressed, then mixed with a key stream made
from the player's own disc. Without that disc a patch is noise; with it, apply
writes the pack's files back exactly as they were, checked against their
SHA-256.

    python tools/pack_patches.py make      (the author: patch every installed pack)
    python tools/pack_patches.py apply     (the player: write the packs' files)
    python tools/pack_patches.py check     (nothing recoverable in the repository)

The key is taken from what the Expanded already has on the machine: setup
records the disc image in .setup/last-inputs.json and extracts the disc's files
to disc/, so the key is SHA-256 of the disc's main executable where that is
there and of a data track's first megabyte where a disc image is, each mixed
with a name the add-on owns. A patch carries a key for every disc version it was
made with, and apply uses whichever of its own keys opens it:

    check      = SHA-256("check" + key), its first 16 bytes, per key
    content    = 32 random bytes per patch, wrapped with SHAKE-256("key" + key
                 + the patch's name)
    key stream = SHAKE-256("stream" + content + the patch's name)

A `.jsp`:
  "JSPATCH1"; u8 name's length, u8 keys, u16 0; u32 the payload's compressed
  length, u32 its length, 4 padded 0; the name (UTF-8), padded to 4; per key 16
  bytes of its check and 32 of the wrapped content key; 32 bytes the payload's
  SHA-256; then the payload (LZMA of "JSPACK01", the file count, and per file
  its name, its length and its bytes, mixed).

`art/texture-map.png` is a skin pack's atlas as a picture: apply writes it again
from the atlas it just unpacked, so the repository needs none of it either.
Text files (pack.txt, skin.txt, pack-report.json, the manifests) are the
add-on's own and stay in the repository as source.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import lzma
import os
import struct
import subprocess
import sys
from pathlib import Path

ADDON = Path(__file__).resolve().parents[1]
ROOT = ADDON.parents[1]
SKINS = ADDON / 'mods/jarkins.skin.mods'
GUESTS = ADDON / 'mods/guest-mods'
PATCHES = ADDON / 'tools/data/pack-patches'
DISC = ROOT / 'disc'                        # the Expanded's copy of the disc
LAST = ROOT / '.setup/last-inputs.json'     # the disc image setup was given
MAX_TOTAL = 64 * 1024 * 1024                # all the patches together (check)
HEAD = 1 << 20                              # of a data track, the key's bytes
TEXT = ('.txt', '.json', '.toml', '.md')    # the add-on's own files, not patched

MAGIC = b'JSPATCH1'
PLAIN = b'JSPACK01'
ATLAS_MAGIC = b'HDRGBA01'
MIX = b'jarkins skin pack  '                 # 20 bytes, ours to key the streams


# --- the key: the player's own disc ------------------------------------------

def cue_track(cue: Path) -> Path | None:
    """The disc image a cue sheet's first FILE names (its data track)."""
    try:
        text = cue.read_text(encoding='utf-8', errors='replace')
    except OSError:
        return None
    for line in text.splitlines():
        head = line.strip()
        if not head.upper().startswith('FILE'):
            continue
        name = head.split('"')[1] if '"' in head else head.split()[1]
        track = cue.parent / name
        if track.is_file():
            return track
    return None


def keys_from(path: Path) -> list[tuple[str, bytes]]:
    """The keys one disc source gives: a disc image, its cue sheet, or the
    disc's extracted main executable."""
    path = Path(path)
    if path.suffix.lower() == '.cue':
        track = cue_track(path)
        return keys_from(track) if track else []
    if not path.is_file():
        return []
    if path.suffix.lower() in ('.bin', '.iso') or path.stat().st_size > 8 * HEAD:
        with path.open('rb') as f:
            head = f.read(HEAD)
        return [('the disc image', hashlib.sha256(MIX + b' disc data ' + head).digest())]
    return [('the disc\'s executable', hashlib.sha256(MIX + b' disc exe ' + path.read_bytes()).digest())]


def disc_keys(extra: list[Path] | None = None) -> list[bytes]:
    """Every key this machine's copy of the game gives, in one list."""
    sources: list[Path] = [DISC / 'SLUS_004.02']
    try:
        recorded = json.loads(LAST.read_text(encoding='utf-8')).get('disc')
    except (OSError, ValueError):
        recorded = None
    if recorded:
        sources.append(Path(recorded))
    sources += sorted(DISC.glob('*.cue')) + sorted(DISC.glob('*.bin'))
    sources += list(extra or [])
    keys: list[bytes] = []
    for source in sources:
        for _, key in keys_from(source):
            if key not in keys:
                keys.append(key)
    if not keys:
        raise SystemExit('no disc to key the patches with: run the Expanded\'s "Setup Tekken 3.cmd" '
                         '(it records the disc image in .setup/last-inputs.json and extracts it to '
                         'disc/), or name one with --disc')
    return keys


def check_of(key: bytes) -> bytes:
    return hashlib.sha256(MIX + b'check' + key).digest()[:16]


def wrap(content: bytes, key: bytes, name: str) -> bytes:
    h = hashlib.shake_256(MIX + b'key' + key + name.encode('utf-8'))
    return bytes(a ^ b for a, b in zip(content, h.digest(len(content))))


# --- the patch ---------------------------------------------------------------

def pack_plain(files: dict[str, bytes]) -> bytes:
    out = [PLAIN, struct.pack('<B', len(files))]
    for name, data in sorted(files.items()):
        n = name.encode('utf-8')
        out += [struct.pack('<B', len(n)), n, struct.pack('<I', len(data)), data]
    return b''.join(out)


def unpack_plain(plain: bytes) -> dict[str, bytes]:
    if not plain.startswith(PLAIN):
        raise SystemExit('not a Jarkins pack payload')
    at, count = len(PLAIN), plain[len(PLAIN)]
    at += 1
    files = {}
    for _ in range(count):
        n = plain[at]
        at += 1
        name = plain[at:at + n].decode('utf-8')
        at += n
        size = struct.unpack_from('<I', plain, at)[0]
        at += 4
        files[name] = plain[at:at + size]
        at += size
    return files


def read_patch(path: Path) -> dict:
    data = path.read_bytes()
    if not data.startswith(MAGIC):
        raise SystemExit(f'{path.name}: not a Jarkins pack patch')
    at = len(MAGIC)
    nlen, keys = data[at], data[at + 1]
    at += 4
    payload_len, plain_len = struct.unpack_from('<2I', data, at)
    at += 8
    name = data[at:at + nlen].decode('utf-8')
    at += (nlen + 3) & ~3
    rows = []
    for _ in range(keys):
        rows.append((data[at:at + 16], data[at + 16:at + 48]))
        at += 48
    digest = data[at:at + 32]
    at += 32
    return dict(name=name, keys=rows, plain_len=plain_len, payload=data[at:at + payload_len],
                digest=digest)


def open_patch(path: Path, keys: list[bytes]) -> dict[str, bytes]:
    """The patch's files, unwrapped with whichever of these disc keys opens it."""
    patch = read_patch(path)
    checks = {check_of(key): key for key in keys}
    for check, wrapped in patch['keys']:
        key = checks.get(check)
        if key is None:
            continue
        content = wrap(wrapped, key, patch['name'])
        payload = wrap(patch['payload'], content, patch['name'])
        plain = lzma.decompress(payload)
        if hashlib.sha256(plain).digest() != patch['digest']:
            raise SystemExit(f'{path.name}: the payload does not match its SHA-256')
        if len(plain) != patch['plain_len']:
            raise SystemExit(f'{path.name}: expected {patch["plain_len"]} bytes, got {len(plain)}')
        return unpack_plain(plain)
    raise SystemExit(f'{path.name}: this disc is not one the patch was made for '
                     f'(the patch has {len(patch["keys"])} key(s), this machine gave {len(keys)})')


def write_patch(path: Path, files: dict[str, bytes], keys: list[bytes]) -> None:
    content = os.urandom(32)
    name = path.stem
    plain = pack_plain(files)
    payload = wrap(lzma.compress(plain, preset=6), content, name)
    n = name.encode('utf-8')
    out = [MAGIC, struct.pack('<BBHII', len(n), len(keys), 0, len(payload), len(plain)),
           n.ljust((len(n) + 3) & ~3, b'\0')]
    for key in keys:
        out += [check_of(key), wrap(content, key, name)]
    out += [hashlib.sha256(plain).digest(), payload]
    path.write_bytes(b''.join(out))


# --- the installed packs -----------------------------------------------------

def pack_dirs() -> list[Path]:
    """Every installed pack that holds files of ours to patch, in both trees."""
    out = []
    for tree in (SKINS, GUESTS):
        if tree.is_dir():
            out += sorted(p for p in tree.iterdir() if p.is_dir() and (p / 'data').is_dir())
    return out


def data_files(data: Path) -> dict[str, bytes]:
    """A pack's data files: everything that is not one of the add-on's texts."""
    return {p.name: p.read_bytes() for p in sorted(data.iterdir())
            if p.is_file() and p.suffix.lower() not in TEXT}


def pack_named(name: str) -> Path | None:
    for pack in pack_dirs():
        if pack.name == name:
            return pack
    return None


def atlas_of(data: Path) -> Path | None:
    """A skin pack's texture atlas: the biggest .rgba in data/ (the card art,
    when there is one, is a 444x666 picture and nowhere near it)."""
    cands = sorted(data.glob('*.rgba'), key=lambda p: p.stat().st_size, reverse=True)
    return cands[0] if cands else None


def texture_map(art: Path, atlas: bytes) -> None:
    """The atlas as a picture, for the pack's card: written again, never kept."""
    if not atlas.startswith(ATLAS_MAGIC):
        raise SystemExit('the atlas is not an HDRGBA01 picture')
    from PIL import Image
    w, h = struct.unpack_from('<2I', atlas, 8)
    art.mkdir(parents=True, exist_ok=True)
    Image.frombytes('RGBA', (w, h), atlas[16:16 + w * h * 4]).save(art / 'texture-map.png')


# --- the three things it does ------------------------------------------------

def make(also: list[Path]) -> None:
    """Patch every installed pack from its data files, as they are right now."""
    packs = pack_dirs()
    if not packs:
        raise SystemExit(f'no packs in {SKINS} or {GUESTS}')
    PATCHES.mkdir(parents=True, exist_ok=True)
    keys = disc_keys(also)
    total = 0
    for pack in packs:
        files = data_files(pack / 'data')
        if not files:
            print(f'  {pack.name}: no data files, skipped')
            continue
        out = PATCHES / f'{pack.name}.jsp'
        write_patch(out, files, keys)
        total += out.stat().st_size
        biggest = max(files, key=lambda n: len(files[n]))
        print(f'  {pack.name:<44} {out.stat().st_size / 1e6:6.2f} MB  '
              f'{len(files)} file(s), {biggest} {len(files[biggest]) / 1e6:.2f} MB')
    print(f'patched {len(list(PATCHES.glob("*.jsp")))} pack(s), {total / 1e6:.1f} MB, '
          f'{len(keys)} key(s) (cap {MAX_TOTAL / 1e6:.0f} MB)')


def apply(discs: list[Path] | None = None) -> dict[str, str]:
    """Write every pack's data files from its patch: the player's side."""
    keys = disc_keys(discs)
    done = {}
    for path in sorted(PATCHES.glob('*.jsp')):
        files = open_patch(path, keys)
        pack = pack_named(path.stem)
        if pack is None:
            raise SystemExit(f'{path.stem}: the patch has no pack folder beside it')
        data = pack / 'data'
        data.mkdir(parents=True, exist_ok=True)
        for name, body in files.items():
            target = data / name
            if not target.is_file() or target.read_bytes() != body:
                target.write_bytes(body)
        atlas = next((n for n in files if n.endswith('.rgba')), None)
        if atlas:
            texture_map(pack / 'art', files[atlas])
        done[path.stem] = f'{len(files)} file(s)'
        print(f'  {path.stem:<44} {len(files)} file(s), {sum(map(len, files.values())) / 1e6:.2f} MB')
    if not done:
        raise SystemExit(f'no patches in {PATCHES}')
    print(f'wrote {len(done)} pack(s) from this machine\'s discs')
    return done


def tracked(folder: Path) -> list[str]:
    """Files git is keeping under a folder: the thing that must not happen."""
    try:
        out = subprocess.run(['git', '-C', str(ADDON), 'ls-files', '--', str(folder.relative_to(ADDON))],
                             capture_output=True, text=True).stdout
    except OSError:
        return []
    return [line for line in out.splitlines() if line.strip()]


def guest_default_problems() -> list[str]:
    """A costume of two packs names one of them as its default, and it is one of
    them. mods/jarkins-data/guest-defaults.txt is what the launch shows before a
    card is chosen (src/jarkins_skins.c); a costume missing from it falls back to
    the folder order, which a rename changes without anyone noticing."""
    defaults = ADDON / 'data/guest-defaults.txt'
    if not defaults.is_file():
        return ['data/guest-defaults.txt is missing: a costume of two packs falls back to '
                'its folder order']
    packs: dict[tuple[str, str], set[str]] = {}
    for line in (ADDON / 'data/guest-cards.txt').read_text(encoding='utf-8').splitlines():
        if '|' not in line or line.lstrip().startswith('#'):
            continue
        f = [part.strip() for part in line.split('|')]
        if len(f) >= 5 and f[2]:
            packs.setdefault((f[0], f[3]), set()).add(f[4])
    named: dict[tuple[str, str], list[str]] = {}
    for line in defaults.read_text(encoding='utf-8').splitlines():
        if '|' not in line or line.lstrip().startswith('#'):
            continue
        f = [part.strip() for part in line.split('|')]
        if len(f) >= 3 and f[0] and f[1] and f[2]:
            named.setdefault((f[0], f[1]), []).append(f[2])
    problems = []
    for key, names in sorted(packs.items()):
        chosen = named.get(key, [])
        if len(names) < 2:
            if chosen:
                problems.append(f'character {key[0]} P{key[1]}: a default is named for a costume '
                                f'of one pack ({chosen[0]})')
            continue
        if len(chosen) != 1:
            problems.append(f'character {key[0]} P{key[1]}: {len(names)} packs '
                            f'({", ".join(sorted(names))}), {len(chosen)} named as the default '
                            f'(name exactly one)')
        elif chosen[0] not in names:
            problems.append(f'character {key[0]} P{key[1]}: default {chosen[0]} is not a pack of it')
    for key in sorted(named):
        if key not in packs:
            problems.append(f'character {key[0]} P{key[1]}: a default named for a costume no card names')
    return problems


def check(discs: list[Path] | None = None) -> None:
    """The repository's side: every pack patched, one copy of each, small enough,
    and no pack data in git. (A working folder keeps its files: apply rebuilds them.)"""
    problems = guest_default_problems()
    patches = sorted(PATCHES.glob('*.jsp'))
    total = sum(p.stat().st_size for p in patches)
    patched = {p.stem for p in patches}
    installed = {p.name for p in pack_dirs()}
    for name in sorted(installed - patched):
        problems.append(f'{name}: installed but not patched')
    for name in sorted(patched - installed):
        problems.append(f'{name}: patched but not installed')
    if total > MAX_TOTAL:
        problems.append(f'the patches are {total / 1e6:.1f} MB, over the {MAX_TOTAL / 1e6:.0f} MB cap')
    for tree in (SKINS, GUESTS):
        for name in tracked(tree / ''):
            parts = Path(name).parts
            if 'data' in parts and Path(name).suffix.lower() not in TEXT:
                problems.append(f'{name}: pack data tracked by git (keep the packs as patches)')
    keys = disc_keys(discs)
    for p in patches:
        try:
            files = open_patch(p, keys)
        except SystemExit as error:
            problems.append(str(error))
            continue
        if not files:
            problems.append(f'{p.name}: empty')
    print(f'{len(patches)} patch(es), {total / 1e6:.1f} MB, {len(installed)} pack(s) installed '
          f'({len([p for p in pack_dirs() if p.parent == SKINS])} skin, '
          f'{len([p for p in pack_dirs() if p.parent == GUESTS])} guest), '
          f'{len(keys)} disc key(s) on this machine')
    for line in problems:
        print(f'  {line}')
    if problems:
        raise SystemExit(1)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('make', 'apply', 'check'))
    ap.add_argument('--disc', type=Path, action='append', default=[],
                    help='a disc image, cue sheet or SLUS_004.02 to key with as well')
    a = ap.parse_args()
    if a.what == 'make':
        make(a.disc)
    elif a.what == 'apply':
        apply(a.disc)
    else:
        check(a.disc)


if __name__ == '__main__':
    main()
