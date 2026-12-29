/*
 * Jarkins selector names (jarkins.selector-names / selector-names): proper
 * costume names in TMST's Skin Selector panel.
 *
 * TMST's Skin Selector lists the outfit gallery's rows (its EXTRA rows: the
 * stock skins the Expanded's renderer loaded and the Jarkins packs' cards) as
 * "EXTRA 1", "EXTRA 2" ... This mod wraps two of TMST's functions, without
 * changing TMST's source:
 *
 *   tmst_skin_rows       (src/skins/tmst_skins_rows.c): notes which fighter
 *                        (id) each returned row list belongs to;
 *   tmst_skin_row_label  (src/skins/tmst_skins_rows.c): for an EXTRA row it
 *                        returns the row's costume name from the Expanded's
 *                        outfit catalog (tekken3_outfits_entry): the gallery
 *                        title of a card, the stock skin's catalog name.
 *                        A trailing " P<n>" tag is cut from card titles
 *                        (HUMAN P3 -> HUMAN); "&" reads AND (PINK & BLACK
 *                        -> PINK AND BLACK); characters the panel's title
 *                        font has no glyph for are left out with no gap
 *                        (CHEIF'S CHEIF -> CHEIFS CHEIF) and 0 is drawn as O
 *                        (JOKER 2O19).
 *                        Other rows: T3, TTT and LEGACY rows take their name
 *                        from the add-on's data file, mods/jarkins-data/
 *                        selector-names.txt (data/selector-names.txt; one
 *                        "fighter|row|number|NAME" line each; the LEGACY names
 *                        mostly say which Tekken the costume is from, or CUSTOM); a
 *                        row with no line there keeps TMST's own label
 *                        (T3 P1, TTT P1, LEGACY 1).
 *
 * TMST 1.2.5's panel holds the label in a 16-byte buffer (15 characters), so
 * "SUNBURST CHAMPION" and "MIDNIGHT TEMPLAR" do not fit there. For a name
 * that long the wrapper leaves TMST's own text out and draws the full name
 * itself with TMST's overlay builder API, at the panel's name position
 * (TMST 1.2.6 and its 40-byte buffer fit every name: no drawing then).
 *
 * The package requires tmst.ui.skin-selector. Without it, without TMST's
 * skin files at build time, or with the feature off, nothing here runs.
 */
#include "mod_plugins.h"
#include "tekken3_outfits.h"
#include "tmst_overlay.h"
#include "tmst_skins_rows.h"
#include "tmst_files.h"
#include "jarkins_video.h"
#ifdef JARKINS_T3_ROSTER
#include "tekken3_t3_roster.h"
#endif

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PLUGIN "jarkins.selector-names"

/* TMST's own symbols: wrapped (addon.cmake), the originals called on. */
extern int __real_tmst_skin_rows(const TmstSkinFacts *f, TmstSkinRow *rows, int max);
extern void __real_tmst_skin_row_label(const TmstSkinRow *r, char *out, unsigned size);

/* TMST core and the Expanded's runtime: weak, so a build without them still
 * links (the selector is off then and the real labels stay). */
extern int tmst_skins_on(void) __attribute__((weak));
extern int ws_nw_extra(void) __attribute__((weak));
extern unsigned tekken3_ttt1_grid_character(unsigned cell) __attribute__((weak));
extern const char *tekken3_guest_key(unsigned id) __attribute__((weak));

enum { SCREEN = 0x800ae204u, MODE = 0x800afa88u, VS_BLOCKS = 0x800b8d70u, ARCADE_BLOCKS = 0x8011864cu };
enum {
    VS_SCREEN = 10, TEAM_BATTLE = 2, PRACTICE = 5, TEKKEN_BALL = 7, VS_STRIDE = 172, QUICK_CPU = 7, TEAM_FULL = 10,
    ARCADE_STRIDE = 0x7c, CHOOSING_CPU = 3, ABSENT = 22,
    /* The COSTUME panel's geometry and title font, as TMST's tmst_skins.c has them. */
    CARD_TOP = 24, CARD_W = 136, SKIN_IMG_W = 92, SKIN_IMG_H = 190, SKIN_IMG_TOP = 22,
    GSKIN_W = 88, GSKIN_IMG_W = 76, GSKIN_IMG_H = 114, GSKIN_TOP = 70, GSKIN_GAP = 10,
    GRID_ARROW_LEFT_X = 38, GRID_ARROW_RIGHT_X = 330,
    FONT_PAGE = 832 / 64, FONT_CLUT = (505 << 6) | (336 / 16), FONT_U = 172,
    GLYPH_W = 14, GLYPH_H = 24, ADVANCE = 13,
    ROWSETS = 8, PENDING_MAX = 4, NAME_MAX = 48
};

static int active;                      /* the package's activation plugin ran */
static int overlay_registered;          /* our builder is with TMST's overlay */
static int overlay_dead;                /* no builder slot: TMST's fitted label stays */
static int overlay_misses;

/* ---- which fighter a row list belongs to ---------------------------------- */

typedef struct {
    const TmstSkinRow *base;
    int count;
    unsigned id;
    int transient;                      /* a stack array (RANDOM draw, Team Battle fill), not a panel's */
    unsigned age;
} RowSet;
static RowSet rowsets[ROWSETS];
static unsigned rowset_age;

static int near_stack(const void *p) {
    volatile char probe = 0;
    uintptr_t a = (uintptr_t)p, b = (uintptr_t)&probe;
    uintptr_t d = a > b ? a - b : b - a;
    (void)probe;
    return d < (16u << 20);
}

static void record_rows(const TmstSkinRow *base, int count, unsigned id) {
    int pick = -1, empty = -1, oldest = 0;
    if (!base || count <= 0) return;
    for (int i = 0; i < ROWSETS; i++) {
        if (rowsets[i].base == base) { pick = i; break; }
        if (!rowsets[i].base) {
            if (empty < 0) empty = i;
        } else if (rowsets[i].age < rowsets[oldest].age) {
            oldest = i;
        }
    }
    if (pick < 0) pick = empty >= 0 ? empty : oldest;
    rowsets[pick].base = base;
    rowsets[pick].count = count;
    rowsets[pick].id = id;
    rowsets[pick].transient = near_stack(base);
    rowsets[pick].age = ++rowset_age;
}

static const RowSet *find_rows(const TmstSkinRow *r) {
    uintptr_t a = (uintptr_t)r;
    const RowSet *best = NULL;
    for (int i = 0; i < ROWSETS; i++) {
        const RowSet *s = &rowsets[i];
        if (!s->base) continue;
        if (a >= (uintptr_t)s->base && a < (uintptr_t)(s->base + s->count)) {
            if (!best || s->age > best->age) best = s;
        }
    }
    return best;
}

int __wrap_tmst_skin_rows(const TmstSkinFacts *f, TmstSkinRow *rows, int max) {
    int n = __real_tmst_skin_rows(f, rows, max);
    if (f && rows && n > 0) record_rows(rows, n, f->id);
    return n;
}

/* ---- the costume name ------------------------------------------------------ */

/* The title cleaned for the panel's title font: upper case, 0 as O, "&" as
 * AND, characters with no glyph left out, spaces collapsed and trimmed, and a
 * trailing " P<n>" tag (card titles only) cut. */
static void clean_name(const char *src, int strip_tag, char *out, size_t size) {
    char tmp[64];
    size_t n = 0;
    if (!out || !size) return;
    out[0] = 0;
    if (!src || !*src) return;
    snprintf(tmp, sizeof tmp, "%s", src);
    if (strip_tag) {
        size_t end = strlen(tmp), p;
        while (end > 0 && tmp[end - 1] == ' ') end--;
        p = end;
        while (p > 0 && tmp[p - 1] >= '0' && tmp[p - 1] <= '9') p--;
        if (p < end && p >= 2 && tmp[p - 1] == 'P' && tmp[p - 2] == ' ') end = p - 2;
        tmp[end] = 0;
    }
    for (const char *s = tmp; *s; s++) {
        char c = *s;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c == '0') c = 'O';
        if (c == ' ' || c == '\t' || c == '&') {
            if (c == '&') {                         /* the word AND: RED & GOLD -> RED AND GOLD */
                if (n > 0 && out[n - 1] != ' ' && n + 1 < size) out[n++] = ' ';
                if (n + 3 < size) { memcpy(out + n, "AND", 3); n += 3; }
                if (n + 1 < size) out[n++] = ' ';
                continue;
            }
            if (n > 0 && out[n - 1] != ' ' && n + 1 < size) out[n++] = ' ';
            continue;
        }
        if (!((c >= '1' && c <= '9') || (c >= 'A' && c <= 'Z') || c == '!')) continue;
        if (n + 1 < size) out[n++] = c;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = 0;
}

/* ---- T3, TTT and LEGACY names (mods/jarkins-data/selector-names.txt) ------- */

/* The data file's lines: "fighter|row|number|NAME" (a '#' line is a comment).
 * fighter is the Expanded's key of the fighter ("paul", "kazuya"); row is T3,
 * TTT or LEGACY; number is the row's number as the file's header comment says.
 * Each name is cleaned once, here, as the panel's title font needs it. */
enum { NAMES_MAX = 384 };
typedef struct {
    char key[16];
    unsigned char type;                 /* 0 T3, 1 TTT, 2 LEGACY */
    unsigned char num;
    char name[NAME_MAX];
} NameEntry;
static NameEntry names[NAMES_MAX];
static int name_count;
static int names_loaded;

static void names_load(void) {
    char path[4300], line[192];
    if (names_loaded) return;
    names_loaded = 1;
    snprintf(path, sizeof path, "%smods/jarkins-data/selector-names.txt", tmst_files_game_dir());
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "jarkins: selector names: %s missing; T3/TTT/LEGACY rows keep TMST's labels\n", path);
        return;
    }
    while (fgets(line, sizeof line, f)) {
        char key[16], kind[8], raw[64], clean[NAME_MAX];
        unsigned num = 0;
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ' || line[n - 1] == '\t')) line[--n] = 0;
        if (line[0] == '#' || !line[0]) continue;
        if (sscanf(line, "%15[^|]|%7[^|]|%u|%63[^\r\n]", key, kind, &num, raw) != 4) continue;
        int type = !strcmp(kind, "T3") ? 0 : !strcmp(kind, "TTT") ? 1 : !strcmp(kind, "LEGACY") ? 2 : -1;
        if (type < 0 || num > 9) continue;
        if ((type == 0 || type == 2) && (num < 1 || num > 3)) continue;
        for (char *k = key; *k; k++) if (*k >= 'A' && *k <= 'Z') *k = (char)(*k + ('a' - 'A'));
        clean_name(raw, 0, clean, sizeof clean);
        if (!key[0] || !clean[0]) continue;
        int at = -1;
        for (int i = 0; i < name_count; i++)
            if (names[i].type == type && names[i].num == num && !strcmp(names[i].key, key)) { at = i; break; }
        if (at < 0) {
            if (name_count >= NAMES_MAX) {
                fprintf(stderr, "jarkins: selector names: selector-names.txt has more than %d names; the rest are ignored\n", NAMES_MAX);
                break;
            }
            at = name_count++;
        }
        snprintf(names[at].key, sizeof names[at].key, "%s", key);
        names[at].type = (unsigned char)type;
        names[at].num = (unsigned char)num;
        snprintf(names[at].name, sizeof names[at].name, "%s", clean);
    }
    fclose(f);
    fprintf(stderr, "jarkins: selector names: %d T3/TTT/LEGACY names from selector-names.txt\n", name_count);
}

/* A native's key: the Expanded's own table (src/tekken3_t3_roster.h) where
 * the build has it, else the same keys spelled out. */
static const char *native_key(unsigned id) {
#ifdef JARKINS_T3_ROSTER
#define JSN_KEY_F(id, NAME, key, files, shown) key,
#define JSN_KEY_N(id, NAME, key, shown) key,
    static const char *const keys[] = { TEKKEN3_T3_ROSTER(JSN_KEY_F, JSN_KEY_N) };
#undef JSN_KEY_F
#undef JSN_KEY_N
#else
    static const char *const keys[] = {
        "paul", "law", "lei", "king", "yoshimitsu", "nina", "hwoarang", "xiaoyu", "eddy", "jin", "julia",
        "kuma", "bryan", "heihachi", "ogre", "mokujin", "gunjack", "gon", "anna", "drb", "trueogre"
    };
#endif
    return id < TMST_NATIVES && id < sizeof keys / sizeof *keys ? keys[id] : NULL;
}

/* The file's row type and number for a row; -1 when this file does not name
 * rows of its kind (an EXTRA, a DR character's). A native's TTT row is keyed
 * by its TTT1 variant (its model, whatever number the panel shows it under:
 * Anna's and Mokujin's TTT P1 are variants 3 and 2), a guest's by its costume
 * number (Tetsujin's TTT P2 is costume 3). A native without TTT1 models has
 * P1..P3, the game's own costumes: Tekken 3's, the T3 rows' numbers. */
static int name_slot(const TmstSkinRow *r, int guest, int *type, int *num) {
    if (r->kind == TMST_ROW_LEGACY) { *type = 2; *num = r->number; return 0; }
    if (r->kind == TMST_ROW_EXTRA) return -1;
    if (r->t3) { *type = 0; *num = r->t3; return 0; }       /* every T3 row and Gon's, Dr. B's */
    if (r->dr) return -1;
    if (r->plain) { *type = 0; *num = r->number; return 0; }
    if (r->kind != TMST_ROW_TTT) return -1;
    if (guest) { *type = 1; *num = r->number; return 0; }
    if (r->variant < 0) return -1;
    *type = 1; *num = r->variant; return 0;
}

static const char *names_find(const char *key, int type, int num) {
    if (!key || !*key) return NULL;
    for (int i = 0; i < name_count; i++)
        if (names[i].type == type && names[i].num == num && !strcmp(names[i].key, key)) return names[i].name;
    return NULL;
}

/* ---- the panel geometry (TMST's skin_box) and which slot it belongs to ----- */

static int wide_extra(void) {
    int e = ws_nw_extra ? ws_nw_extra() : 0;
    return e > 0 && e < 512 ? e : 0;
}
static unsigned mode(void) { return psx_mod_read_word(MODE); }
static int vs_grid_open(void) {
    unsigned s = psx_mod_read_word(VS_BLOCKS), s2 = psx_mod_read_word(VS_BLOCKS + VS_STRIDE), m = mode();
    if (psx_mod_read_word(SCREEN) != VS_SCREEN) return 0;
    if (m == TEKKEN_BALL) return s == 3 || s == 15 || s2 == 3 || s2 == 15;
    if (m == PRACTICE && (s == QUICK_CPU || s2 == QUICK_CPU)) return 1;
    if (m != 1 && m != TEAM_BATTLE) return s == 3 || s == 4 || s2 == 3 || s2 == 4;
    return m == 1 && (s == 3 || s == 4 || s == 12);
}
static int team_grid_open(void) {
    unsigned s = psx_mod_read_word(VS_BLOCKS);
    return psx_mod_read_word(SCREEN) == VS_SCREEN && mode() == TEAM_BATTLE && s >= 1 && s <= TEAM_FULL;
}
static int grid10_open(void) { return vs_grid_open() || team_grid_open(); }
static unsigned grid_state(unsigned p) { return psx_mod_read_word(ARCADE_BLOCKS + p * ARCADE_STRIDE); }
static unsigned cursor_character(unsigned p) {
    if (!grid10_open()) return psx_mod_read_word(ARCADE_BLOCKS + p * ARCADE_STRIDE + 0x1c);
    uint32_t block = VS_BLOCKS + p * VS_STRIDE;
    unsigned x = psx_mod_read_word(block + 8), y = psx_mod_read_word(block + 12);
    return x < 7 && y < 4 && tekken3_ttt1_grid_character ? tekken3_ttt1_grid_character(y * 7 + x) : ABSENT;
}
/* The panel's slot for a panel call: the slot whose cursor stands on the
 * fighter. -1 when both or neither do (mirror match: TMST's own fitted label stays). */
static int slot_for(unsigned id) {
    unsigned c0 = cursor_character(0), c1 = cursor_character(1);
    if (c0 == id && c1 != id) return 0;
    if (c1 == id && c0 != id) return 1;
    return -1;
}

typedef struct { int left, top, w, img_w, img_h; } Box;
static int portrait_x(unsigned p) {
    int reveal = wide_extra() / 2;
    if (vs_grid_open()) return p ? 283 : 86;
    if (team_grid_open()) return p ? 284 + reveal : 84 - reveal;
    return p ? 272 + reveal : 96 - reveal;
}
static Box skin_box(unsigned slot) {
    Box b = { portrait_x(slot) - CARD_W / 2, CARD_TOP, CARD_W, SKIN_IMG_W, SKIN_IMG_H };
    if (!grid10_open()) return b;
    int reveal = wide_extra() / 2;
    b.top = GSKIN_TOP; b.w = GSKIN_W; b.img_w = GSKIN_IMG_W; b.img_h = GSKIN_IMG_H;
    if (!slot) {
        b.left = GRID_ARROW_LEFT_X - GSKIN_GAP - GSKIN_W;
        if (b.left < 2 - reveal) b.left = 2 - reveal;
    } else {
        b.left = GRID_ARROW_RIGHT_X + GSKIN_GAP;
        if (b.left > 368 + reveal - 2 - GSKIN_W) b.left = 368 + reveal - 2 - GSKIN_W;
    }
    return b;
}

/* ---- the full name for a panel whose label buffer is too small ------------- */

static int title_glyph(char c) {
    if (c == '0') c = 'O';
    if (c >= '1' && c <= '9') return c - '1';
    if (c >= 'A' && c <= 'Z') return 9 + c - 'A';
    return c == '!' ? 35 : -1;
}
static uint32_t title_uv(int i, int du, int dv) {
    int u = FONT_U + i % 6 * GLYPH_W + du;
    return (uint32_t)(u > 255 ? 255 : u) | (uint32_t)(i / 6 * GLYPH_H + dv) << 8;
}
static void title_text(TmstPrims *k, const char *s, int cx, int y, int num, int den, uint32_t tint) {
    int n = (int)strlen(s), advance = ADVANCE * num / den, w = GLYPH_W * num / den, h = GLYPH_H * num / den;
    int x = cx - (n * advance + (w - advance)) / 2;
    for (; *s; s++, x += advance) {
        int i = title_glyph(*s);
        if (i < 0) continue;
        tmst_prim_room(k, 9);
        tmst_prim_word(k, 0x2c000000u | tint);
        tmst_prim_word(k, tmst_xy(x, y)); tmst_prim_word(k, title_uv(i, 0, 0) | (uint32_t)FONT_CLUT << 16);
        tmst_prim_word(k, tmst_xy(x + w, y)); tmst_prim_word(k, title_uv(i, GLYPH_W, 0) | (uint32_t)FONT_PAGE << 16);
        tmst_prim_word(k, tmst_xy(x, y + h)); tmst_prim_word(k, title_uv(i, 0, GLYPH_H));
        tmst_prim_word(k, tmst_xy(x + w, y + h)); tmst_prim_word(k, title_uv(i, GLYPH_W, GLYPH_H));
    }
}
static void title_fit(TmstPrims *k, const char *name, int cx, int y, int max_w, uint32_t tint) {
    /* TMST 1.2.5's panel picks the scale from the name's length (its three
     * branches); a name too long for its 16-byte buffer is drawn here as TMST
     * would draw it with room, stepping to a smaller scale if the box needs it
     * (the narrow 10-fighter grid box needs 1/4 for names over 21 characters,
     * which fits 28; a longer name keeps that scale and is cut to the box).
     * tests/check_packs.py runs the same sums, so a name that would be cut
     * does not pass the check. */
    static const int scale[5][2] = {{3, 5}, {1, 2}, {2, 5}, {1, 3}, {1, 4}};
    int len = (int)strlen(name), i;
    if (len * ADVANCE * 3 / 5 > max_w) i = 2;
    else if (len > 14) i = 1;
    else i = 0;
    for (; i < 4; i++) {
        int advance = ADVANCE * scale[i][0] / scale[i][1], w = GLYPH_W * scale[i][0] / scale[i][1];
        if (len * advance + (w - advance) <= max_w) break;
    }
    {
        int num = scale[i][0], den = scale[i][1], advance = ADVANCE * num / den, w = GLYPH_W * num / den;
        int fit = (max_w - (w - advance)) / advance;
        char cut[NAME_MAX];
        if (fit < 1) fit = 1;
        snprintf(cut, sizeof cut, "%s", name);
        if (fit < len) cut[fit] = 0;
        title_text(k, cut, cx, y, num, den, tint);
    }
}

/* The slots of TMST's two panels: normally each slot's cursor names it; in a
 * mirror match (both cursors on one fighter) a frame that draws both panels
 * tells them apart (TMST draws slot 0, then slot 1), and its rows base is
 * remembered for the frames after. */
static struct { const void *base; int slot; } base_slots[2];
static int base_slot_count;
static const void *frame_bases[2];
static int frame_calls;

static int slot_of_base(const void *base) {
    for (int i = 0; i < base_slot_count; i++)
        if (base_slots[i].base == base) return base_slots[i].slot;
    return -1;
}
static void note_base_slot(const void *base, int slot) {
    for (int i = 0; i < base_slot_count; i++)
        if (base_slots[i].base == base) { base_slots[i].slot = slot; return; }
    if (base_slot_count < 2) {
        base_slots[base_slot_count].base = base;
        base_slots[base_slot_count].slot = slot;
        base_slot_count++;
    }
}

typedef struct { int slot; char name[NAME_MAX]; } Pending;
static Pending pending[PENDING_MAX];
static int pending_count;

static void draw_panel_name(TmstPrims *k, int slot, const char *name) {
    static const uint32_t tints[3] = {0x00317c, 0x009880, 0x009236};
    Box b = skin_box((unsigned)slot);
    int colour = slot && !grid10_open() && grid_state(1) == CHOOSING_CPU ? 2 : slot;
    int cx = b.left + b.w / 2, y = b.top + SKIN_IMG_TOP + b.img_h + 6;
    /* The narrow 10-fighter grid box (88 px) keeps 4 px for a name, 2 px a side:
     * 84 px at 1/4 is 28 characters; the card box (136 px) keeps 8 px as before. */
    title_fit(k, name, cx, y, b.w - (grid10_open() ? 4 : 8), tints[colour]);
}

static void overlay_prims(TmstPrims *k) {
    int n = pending_count;
    pending_count = 0;
    frame_calls = 0;
    if (!k || n <= 0 || !active) return;
    if (tmst_skins_on && !tmst_skins_on()) return;
    for (int i = 0; i < n; i++) draw_panel_name(k, pending[i].slot, pending[i].name);
}

static void queue_pending(int slot, const char *name) {
    if (pending_count >= PENDING_MAX) return;
    pending[pending_count].slot = slot;
    snprintf(pending[pending_count].name, sizeof pending[pending_count].name, "%s", name);
    pending_count++;
    if (!overlay_registered) {
        overlay_registered = 1;
        /* Called from inside TMST's builder: the overlay runs our builder after it. */
        tmst_overlay_set_prims(overlay_prims);
    }
}

/* ---- the label wrapper ----------------------------------------------------- */

void __wrap_tmst_skin_row_label(const TmstSkinRow *r, char *out, unsigned size) {
    char clean[NAME_MAX];
    const RowSet *set;
    int len;
    if (!active || !r || !out || size < 2) goto real;
    if (tmst_skins_on && !tmst_skins_on()) goto real;
    set = find_rows(r);
    if (!set) goto real;
    clean[0] = 0;
    if (r->kind == TMST_ROW_EXTRA) {
        if (r->card >= 0) {
            const Tekken3OutfitEntry *e = tekken3_outfits_entry((int)set->id, r->card);
            if (e && e->name[0]) clean_name(e->name, 1, clean, sizeof clean);
        } else if (r->skin >= 0) {
            for (int i = 0; i < 256; i++) {
                const Tekken3OutfitEntry *e = tekken3_outfits_entry((int)set->id, i);
                if (!e) break;
                if (!e->extra && e->skin == r->skin && e->name[0]) {
                    clean_name(e->name, 0, clean, sizeof clean);
                    break;
                }
            }
        }
    } else {
        int type = 0, num = 0, guest = set->id >= TMST_NATIVES;
        if (name_slot(r, guest, &type, &num) == 0) {
            const char *key = guest ? (tekken3_guest_key ? tekken3_guest_key(set->id) : NULL) : native_key(set->id);
            const char *n = names_find(key, type, num);
            if (n) clean_name(n, 0, clean, sizeof clean);
        }
    }
    len = (int)strlen(clean);
    if (len <= 0) goto real;
    if (size >= 24 || len <= (int)size - 1) {
        snprintf(out, size, "%s", clean);
        return;
    }
    /* Longer than the label buffer (TMST 1.2.5's panel: 15 characters): for
     * the panel's own call (during the frame's list walk) TMST's text is left
     * out and the overlay builder draws the full name; a log line gets the
     * fitted name. */
    if (jarkins_video_in_prepass && !set->transient) {
        int slot = slot_for(set->id);
        if (slot < 0) slot = slot_of_base(set->base);
        if (frame_calls < 2) frame_bases[frame_calls] = set->base;
        frame_calls++;
        if (frame_calls == 2 && frame_bases[0] && frame_bases[1] && frame_bases[0] != frame_bases[1]) {
            note_base_slot(frame_bases[0], 0);
            note_base_slot(frame_bases[1], 1);
            if (slot < 0) slot = 1;                 /* this is the frame's second call: slot 1 */
        }
        if (slot >= 0 && !overlay_dead) {
            queue_pending(slot, clean);
            out[0] = 0;
            return;
        }
    }
    snprintf(out, size, "%s", clean);
    return;
real:
    __real_tmst_skin_row_label(r, out, size);
}

/* ---- plugin ---------------------------------------------------------------- */

static void selector_tick(void) {
    frame_calls = 0;
    if (!active) return;
    if (pending_count > 0) {
        /* The overlay never ran our builder for it: no slot, or it never drew.
         * Keep TMST's fitted label from here on (at most two blank frames). */
        pending_count = 0;
        if (++overlay_misses >= 3) overlay_dead = 1;
    } else if (overlay_misses > 0) {
        overlay_misses--;
    }
}

static void activate(void) {
    active = 1;
    names_load();
    tmst_overlay_prepare();
    fprintf(stderr, "jarkins: selector names: on (%d names from selector-names.txt; extras from the outfit catalog)\n", name_count);
}

PSX_MOD_CONSTRUCTOR(jarkins_register_selector_names) {
    (void)psx_mod_register_activation_plugin(PLUGIN, activate);
    (void)psx_mod_register_vblank_plugin(PLUGIN, selector_tick);
}
