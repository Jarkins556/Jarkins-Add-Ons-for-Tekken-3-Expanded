"""Build the skin preview sheet: every skin pack's L1 gallery card and its name.

    python addons/jarkins/tools/skin_previews.py [--check] [--out PATH] [--cards DIR]
                                                 [--pack-cards PATH]

The sheet is addons/jarkins/skin-previews.html. Its packs come from the gallery's
own card list (mods/jarkins-gallery/pack-cards.txt) and their pictures from
mods/jarkins-gallery/cards/<art>.rgba: each pack shows its card picture with the
costume name under it, grouped by fighter in roster order. A card row whose
picture is not saved yet is left out and named on stderr, so a new pack appears
only once its gallery card exists.

The tool is whole on its own: it reads the card list and card pictures itself, so
the public build keeps it beside its own gallery. The dev tree's sheet is built
from the dev gallery; the release's skin-previews.html is built from the release's
gallery only (the approved packs), by sync_release.py and again on every build.

addon.cmake runs this on every build (target jarkins-skin-previews). The file is
written only when its bytes change. --check writes nothing and exits 1 when the
file is missing or out of date.
"""
import argparse
import base64
import html
import io
import os
import struct
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ADDON = HERE.parent
PACK_CARDS = ADDON / 'mods/jarkins-gallery/pack-cards.txt'
CARDS = ADDON / 'mods/jarkins-gallery/cards'
OUT = ADDON / 'skin-previews.html'
CARD_SIZE = (444, 666)
JPEG_QUALITY = 85

# The game's roster, in its own order: the 23 natives by fighter id, then the 18
# TTT1 guests in the order the character catalogue (mods/ttt1/guests.txt) holds
# them. The number is what puts a fighter's drop-down in roster position - the
# launcher sorts its groups as text, so without it the sections come out in
# alphabetical order. install_packs.py builds its packs from these same tables.
ROSTER = [
    (1, 'Paul'), (2, 'Law'), (3, 'Lei'), (4, 'King'), (5, 'Yoshimitsu'),
    (6, 'Nina'), (7, 'Hwoarang'), (8, 'Xiaoyu'), (9, 'Eddy'), (10, 'Jin'),
    (11, 'Julia'), (12, 'Kuma'), (13, 'Bryan'), (14, 'Heihachi'), (15, 'Ogre'),
    (16, 'Mokujin'), (17, 'Gunjack'), (18, 'Panda'), (19, 'Anna'), (20, 'Tiger'),
    (21, 'True Ogre'), (22, 'Dr. B'), (23, 'Gon'),
    (24, 'Kazuya'), (25, 'Kunimitsu'), (26, 'Michelle'), (27, 'Baek'),
    (28, 'Armor King'), (29, 'Bruce'), (30, 'Jack-2'), (31, 'Lee'), (32, 'Ganryu'),
    (33, 'P.Jack'), (34, 'Devil'), (35, 'Angel'), (36, 'Roger'), (37, 'Alex'),
    (38, 'Tetsujin'), (39, 'Jun'), (40, 'Wang'), (41, 'Unknown'),
]

# A pack's card names its fighter by the game's fighter id: the natives are their
# ids, the guests 23 + their place in the catalogue.
FIGHTER_BY_ID = {
    0: 'Paul', 1: 'Law', 2: 'Lei', 3: 'King', 4: 'Yoshimitsu', 5: 'Nina',
    6: 'Hwoarang', 7: 'Xiaoyu', 8: 'Eddy', 9: 'Jin', 10: 'Julia', 11: 'Kuma',
    12: 'Bryan', 13: 'Heihachi', 14: 'Ogre', 15: 'Mokujin', 16: 'Gunjack',
    17: 'Panda', 18: 'Anna', 19: 'Tiger', 20: 'True Ogre',
    21: 'Dr. B', 22: 'Gon',
    23: 'Kazuya', 24: 'Kunimitsu', 25: 'Michelle', 26: 'Baek', 27: 'Armor King',
    28: 'Bruce', 29: 'Jack-2', 30: 'Lee', 31: 'Ganryu', 32: 'P.Jack',
    33: 'Devil', 34: 'Angel', 35: 'Roger', 36: 'Alex', 37: 'Tetsujin',
    38: 'Jun', 39: 'Wang', 40: 'Unknown',
}
ROSTER_NUMBER = dict((name, n) for n, name in ROSTER)
FIGHTER_BY_ID_REV = dict((name, i) for i, name in FIGHTER_BY_ID.items())

STYLE = """
:root{color-scheme:dark}
*{box-sizing:border-box}
body{margin:0;padding:28px 32px 48px;background:#0d0d10;color:#e8e8ee;font:14px/1.5 ui-sans-serif,system-ui,sans-serif}
h1{font-size:19px;margin:0 0 4px;font-weight:600;letter-spacing:.2px}
.sub{color:#8b8b96;margin:0 0 26px;font-size:12.5px}
section{margin:0 0 26px;padding:0 0 22px;border-bottom:1px solid #1e1e26}
section:last-of-type{border-bottom:0;margin-bottom:0;padding-bottom:0}
h2{font-size:13px;margin:0 0 12px;font-weight:600;letter-spacing:.4px}
h2 em{font-style:normal;font-weight:400;color:#7d7d8a;margin-left:8px;font-size:12px}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(160px,1fr));gap:14px}
figure{margin:0;display:flex;flex-direction:column;background:#141419;border:1px solid #1e1e26;border-radius:4px;overflow:hidden}
figure img{display:block;width:100%;height:auto;aspect-ratio:444/666;background:#08080a}
figcaption{flex:1;display:flex;align-items:center;justify-content:center;min-height:44px;padding:7px 8px;text-align:center;font-size:11.5px;font-weight:600;letter-spacing:.3px;line-height:1.35;border-top:1px solid #1e1e26}
@media(max-width:600px){body{padding:20px 14px 36px}}
"""


def decode(path):
    """An HDRGBA01 picture (a gallery card) as an RGBA image."""
    data = Path(path).read_bytes()
    if data[:8] != b'HDRGBA01':
        raise SystemExit(f'{path}: not an HDRGBA01 picture')
    w, h = struct.unpack_from('<2I', data, 8)
    return Image.frombytes('RGBA', (w, h), data[16:16 + w * h * 4])


def card_rows(path=None):
    """The gallery's card rows: id, character, name, mask and art file stem."""
    rows = []
    for line in Path(path or PACK_CARDS).read_text(encoding='utf-8').splitlines():
        if '|' not in line or line.lstrip().startswith('#'):
            continue
        f = line.split('|')
        rows.append(dict(id=f[0], character=int(f[1]), name=f[2], mask=f[3],
                         art=f[5].strip()))
    return rows


def fighter_of(row):
    """The fighter a card row names, from its character ID."""
    return FIGHTER_BY_ID.get(row['character']) or f"Fighter {row['character']}"


def roster_key(row):
    """Sort key: the fighter's place in the game's roster; card order within it."""
    return ROSTER_NUMBER.get(fighter_of(row), len(ROSTER) + 1)


def card_file_ok(path):
    """True when a gallery card picture is saved and whole: HDRGBA01, 444x666 RGBA.

    A card that is not there yet - or is still being saved - is not an error:
    the pack waits for its capture and the sheet keeps it out.
    """
    try:
        with open(path, 'rb') as f:
            head = f.read(16)
        width, height = struct.unpack_from('<2I', head, 8)
        return (head[:8] == b'HDRGBA01' and (width, height) == CARD_SIZE
                and Path(path).stat().st_size == 16 + width * height * 4)
    except (OSError, struct.error):
        return False


def collect(cards_dir=None, pack_cards=None):
    """(shown, waiting): card rows in roster order, and rows without a complete card picture."""
    cards = Path(cards_dir) if cards_dir else CARDS
    shown, waiting = [], []
    for row in card_rows(pack_cards):
        card = cards / (row['art'] + '.rgba')
        (shown if card_file_ok(card) else waiting).append(row)
    shown.sort(key=roster_key)
    return shown, waiting


def card_uri(img):
    """The card as a JPEG data URI for the sheet (JPEG has no alpha; the cards are opaque)."""
    if img.getextrema()[3][0] < 255:
        ground = Image.new('RGBA', img.size, (13, 13, 16, 255))
        img = Image.alpha_composite(ground, img)
    buf = io.BytesIO()
    img.convert('RGB').save(buf, 'JPEG', quality=JPEG_QUALITY)
    return 'data:image/jpeg;base64,' + base64.b64encode(buf.getvalue()).decode('ascii')


def build_html(shown, cards_dir=None):
    """The whole sheet, as text, for the rows collect() reports shown."""
    cards = Path(cards_dir) if cards_dir else CARDS
    rows = [row for row in sorted(shown, key=roster_key)
            if card_file_ok(cards / (row['art'] + '.rgba'))]
    n = len(rows)
    parts = [
        '<!doctype html>\n<html lang="en">\n<meta charset="utf-8">\n',
        '<meta name="viewport" content="width=device-width, initial-scale=1">\n',
        '<title>Jarkins skin mods &mdash; previews</title>\n',
        f'<style>{STYLE}</style>\n',
        '<h1>Jarkins skin mods &mdash; previews</h1>\n',
        '<p class="sub">Every skin pack\'s L1 gallery card, with the costume name under '
        'the picture. In the game, pick the card in the L1 gallery to wear it. '
        f'{n} preview{"" if n == 1 else "s"}.</p>\n',
    ]
    start = 0
    while start < n:
        fighter = fighter_of(rows[start])
        end = start
        while end < n and fighter_of(rows[end]) == fighter:
            end += 1
        group = rows[start:end]
        parts.append(f'<section><h2>{html.escape(fighter)}<em>{len(group)}</em></h2>\n'
                     '<div class="grid">\n')
        for row in group:
            name = html.escape(row['name'])
            uri = card_uri(decode(cards / (row['art'] + '.rgba')))
            parts.append(f'<figure><img src="{uri}" width="444" height="666" alt="">'
                         f'<figcaption>{name}</figcaption></figure>\n')
        parts.append('</div></section>\n')
        start = end
    if not rows:
        parts.append('<p class="sub">No gallery cards are saved yet.</p>\n')
    parts.append('</html>\n')
    return ''.join(parts)


def main():
    ap = argparse.ArgumentParser(description='Build the Jarkins skin preview sheet (skin-previews.html).')
    ap.add_argument('--check', action='store_true',
                    help='write nothing; exit 1 when the sheet is missing or out of date')
    ap.add_argument('--out', type=Path, default=OUT, help='the sheet to write')
    ap.add_argument('--cards', type=Path, default=None, help='the folder of gallery card pictures')
    ap.add_argument('--pack-cards', type=Path, default=None,
                    help='the gallery card list (pack-cards.txt)')
    args = ap.parse_args()
    cards = args.cards if args.cards else CARDS
    shown, waiting = collect(cards, args.pack_cards)
    n = len(shown)
    if waiting:
        print(f'{args.out.name}: waiting for {len(waiting)} gallery card(s): '
              + ', '.join(r['art'] for r in waiting), file=sys.stderr)
        for row in waiting:
            path = cards / (row['art'] + '.rgba')
            if path.exists():
                print(f'  {path.name}: not a complete 444x666 HDRGBA01 picture, skipped',
                      file=sys.stderr)
    data = build_html(shown, cards).encode('utf-8')
    noun = f'{n} preview' + ('' if n == 1 else 's')
    hint = 'run addons/jarkins/tools/skin_previews.py'
    if args.check:
        if not args.out.is_file():
            raise SystemExit(f'{args.out.name} is missing: {hint}')
        if args.out.read_bytes() != data:
            raise SystemExit(f'{args.out.name} is out of date: {hint}')
        print(f'{args.out.name}: up to date ({noun})')
        return
    if args.out.is_file() and args.out.read_bytes() == data:
        print(f'{args.out.name}: up to date ({noun})')
        return
    args.out.parent.mkdir(parents=True, exist_ok=True)
    tmp = args.out.with_name(f'{args.out.name}.{os.getpid()}.tmp')
    try:
        tmp.write_bytes(data)
        os.replace(tmp, args.out)
    finally:
        if tmp.exists():
            tmp.unlink()
    print(f'{args.out.name}: written ({noun}, {len(data)} bytes)')


if __name__ == '__main__':
    main()
