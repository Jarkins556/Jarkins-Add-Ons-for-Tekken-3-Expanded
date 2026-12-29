/* Jarkins Lab: getting the overlay's picture onto the screen (jarkins_video.h).
 *
 * The add-on may not change the runtime, so the picture is drawn the way a
 * mod's picture is drawn: into the upper VRAM half, by a GPU packet of the
 * add-on's own, spliced into the frame's display list. It is the recipe TMST's
 * overlay uses (addons/tmst/src/core/tmst_overlay.c); both run on a stock
 * release, and nothing of the game's 1024x512 texture space is touched.
 *
 * What this file is careful about, each of which broke the game before:
 *
 *   - It never emits GP0(E1). E1 is the GPU's *drawing mode*, not a property
 *     of one primitive: bit 11 there is the mask bit (set on every pixel drawn
 *     afterwards) and bit 10 is "may draw to the display area". A packet that
 *     set those left the game's own primitives stamping the mask bit into its
 *     textures, which is what "the textures completely break in a match"
 *     looked like. The texture page goes in the quad's own word instead.
 *   - It uploads only the ink, into a place the pack itself reports free
 *     (its stage, hit-effect, wolf, PS2-weapon, arcade-HUD, roster-card and
 *     cinematic-prop reservations), never a blind block over the half. The
 *     arcade HUD's reservation is the one that matters in a fight: it keeps
 *     the PS1 loading background's copies in the same half, and the strip laid
 *     over them came out as flickering pieces of the loading screen.
 *   - It never writes the chain into a list that already contains it: Practice
 *     and its menus do not rebuild every list each frame, and splicing twice
 *     pointed the chain's tail at its own head, so the DMA walk never ended.
 *   - It retracts the chain when there is nothing to show (retract below): a
 *     list that is walked again still draws the chain it was given, so the
 *     frame that stops showing has to end that chain itself.
 *   - It lays the whole picture as ONE ordering-table node (build_chain), the
 *     way TMST's overlay lays its picture (tmst_overlay.c: prims_begin, then
 *     every quad, then prims_finish). A node per tile - which is what a chain
 *     of them was - lost every quad after the first in practice.
 *   - It packs the picture into free cells of the upper half (build_tiles,
 *     place_tiles): the ink is cut at the empty columns and rows between
 *     readouts, then into tiles no wider than 16 texels and no taller than 60
 *     rows. Each tile goes into a free 16 x 64 cell the pack itself reports
 *     free (its stage, hit-effect, wolf, PS2-weapon, laser, arcade-HUD,
 *     roster-card and cinematic-prop reservations), never a blind block over
 *     the half. The old layout needed one free rectangle as tall as the whole
 *     picture: with the health numbers and a combo block together that was a
 *     161 x 145 block, and a combo in the middle of a round found no place for
 *     it and made every readout disappear. Cells are 16 x 64, so tall layouts
 *     fit wherever scattered free cells remain. Short bands stack vertically
 *     inside a cell (menu lettering is 16 to 22 rows tall): a cell holds as
 *     many text bands as fit in its 64 rows, so the full Options screen needs
 *     tens of cells, not one cell per band. It tries the lower band first
 *     (clear of TMST's overlay band at y 768..1023), then the upper band.
 *     Adjacent tiles at the same height in adjacent cells share one quad, so
 *     the 27 quads one node holds still cover every layout the add-on draws.
 */
#include "jarkins_video.h"
#include "jarkins_osd.h"
#include "jarkins_ui_font.h"
#include "mod_plugins.h"
#include "gpu.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__) || defined(__ANDROID__) || defined(__APPLE__)
#include <unistd.h>
#endif

/* The upper half starts here: 512 lines, as on Namco System 12. */
enum { HALF_Y = 512 };
/* Below this line the half is TMST's: its match pictures sit in 768..1023, and
 * its selector pictures, which this add-on never draws under, start at 512. The
 * pack's own ink is placed under it (see place_tiles). */
enum { TMST_BAND_Y = 768 };
/* Each node of the chain: its tag, the drawing-area words (E3/E4) that widen
 * the clip, an optional backdrop rectangle, nine words a quad, and the game's
 * own area given back at the end. The tag's word count is one byte, so 5 words
 * before the quads, 2 after and 9 words a quad leave room for 27 quads a node.
 * Up to six nodes are chained (162 quads), because a busy screen can split a
 * long run of tiles across several cells, and the Options panel lays one quad
 * per 64 x 60-texel tile; the canvas tile list is longer than the quad list
 * because adjacent cell tiles merge into one quad. */
enum { MAX_QUADS = 27, MAX_NODES = 6,
       NODE_WORDS = 1 + 5 + MAX_QUADS * 9 + 2,
       BUF_BYTES = NODE_WORDS * MAX_NODES * 4, MAX_TILES = 256 };
/* Empty picture columns up to this wide stay in one run (letters of one
 * readout are two columns apart); the gap between player one's readouts and
 * player two's is over a hundred. Empty row stretches wider than ROW_GAP (the
 * space between the health line and a combo block) are separate runs. Each run
 * is cut into tiles no wider than one 16-texel cell and no taller than TILE_H
 * rows, and every tile goes into a free 16 x 64 cell of the upper half. */
enum { TILE_W = 16, TILE_H = 60, CELL_H = 64, ROW_GAP = 8, PIECE_GAP = 16 };

static uint32_t packet;                 /* our chain's first order-table node */
static int prepared;
static int usable;                      /* the half and the packet memory exist */

static const uint32_t *picture;         /* the canvas being shown */
static int pic_w = 368, pic_h = 480;
static int want;                        /* there is something to show */
static int linked;                      /* our chain is in this frame's list */
int jarkins_video_in_prepass;           /* gpu_ws_prepass_linked_list runs (jarkins_video.h) */

static int box_x, box_y, box_w, box_h;  /* the ink box, in picture coordinates */
static int backdrop_on;                 /* draw the opaque backdrop rectangle */
static uint32_t backdrop_gp0;           /* its GP0 colour */

/* One tile of the picture: a rectangle of ink (at most TILE_W wide and TILE_H
 * tall) and the free 16 x 64 cell of the upper half it is uploaded to, at
 * row `ty` inside the cell (short bands stack in one cell). */
typedef struct {
    int x, y, w, h;                     /* its place in the picture */
    int cx, cy;                         /* its cell in the half */
    int ty;                             /* its top row inside that cell */
} tile_t;
static tile_t tiles[MAX_TILES];
static int tile_count;
static int tile_overflow;                /* ink past the tile list's end */

/* A run of tiles one quad can draw: its first tile, tile count and width. */
typedef struct {
    int first, count, width;
} piece_t;

/* The free rows of each 16-wide column of the half, one bit a row above y 512:
 * 64 columns, 512 rows (8 words each). A row is free when no pack reservation
 * touches its 16 x 16 block. */
enum { FINE_COLS = 64, PAGE_ROWS = 256, FREE_WORDS = 8 };
typedef uint64_t free_map[FINE_COLS][FREE_WORDS];

static void bits_mark(uint64_t bits[FREE_WORDS], int y, int len, int on) {
    while (len > 0) {
        const int w = y >> 6, off = y & 63;
        int n = 64 - off;
        if (n > len) n = len;
        const uint64_t m = (n == 64 ? ~0ULL : ((1ULL << n) - 1)) << off;
        if (on) bits[w] |= m;
        else bits[w] &= ~m;
        y += n;
        len -= n;
    }
}

/* Are rows [y, y + h) free in every column c .. c + n - 1?  A tile is at
 * most 60 rows tall, so the span is at most two 64-bit words. */
static int run_free(free_map freebits, int c, int n, int y, int h) {
    const int w = y >> 6, off = y & 63;
    uint64_t lo, hi = 0;
    int hi_w = 0;
    if (off + h <= 64) {
        lo = ((1ULL << h) - 1) << off;
    } else {
        lo = ~0ULL << off;
        hi_w = 1;
        hi = (1ULL << (off + h - 64)) - 1;
    }
    for (int k = 0; k < n; k++) {
        const uint64_t *f = freebits[c + k];
        if ((f[w] & lo) != lo) return 0;
        if (hi_w && (f[w + 1] & hi) != hi) return 0;
    }
    return 1;
}

/* --- the drawing area the game draws with ----------------------------------
 *
 * E3 (top-left) and E4 (bottom-right): the clip rectangle every primitive is
 * drawn inside, x in bits 0-9 and y from bit 10. It is the game's own screen,
 * and the overlay's ink runs past it - the readouts reach the widescreen HUD's
 * ends, which the 4:3 screen does not. A primitive outside the area is simply
 * not drawn, so the area's right edge is widened for this add-on's own quads
 * and the game's own words are written straight back after them: the clip is
 * the game's again before the next list is walked, and nothing of the game's is
 * drawn through our change.
 *
 * The values are read out of the frame's own lists, the way TMST's overlay does
 * it (tmst_overlay.c: command_words, follow, gpu_e3/gpu_e4), because the game
 * changes them as the screen it is drawing changes - menus, the round, the
 * results. Until one is heard, the whole screen is assumed, which is what
 * TMST's overlay assumes too. */
static uint32_t area_e3 = 0xE3000000u;
static uint32_t area_e4 = 0xE4000000u | 479u << 10 | 367u;

static uint16_t row_texels[TILE_W + 1];  /* one row of a tile, uploaded at a time */
static uint32_t at;                     /* where the next packet word goes */
static int quads;                       /* the quads laid in this frame's node */

/* --- the add-on's log ----------------------------------------------------- */

/* The folder the game's own executable is in. The log goes there and not in the
 * working directory: a launcher, a shortcut or a different shell can start the
 * game anywhere, and then the log says nothing about which build wrote it - it
 * lands beside the exe whose build it describes instead (falling back to the
 * working directory only where the executable cannot be named). */
/* Fills `out` with the game's own executable path (not the log's): the log is
 * named from it, and its size and write time go into the log's first line. */
static int log_beside_game(char *out, size_t size) {
    char path[4096];
#if defined(_WIN32)
    if (!GetModuleFileNameA(NULL, path, (DWORD)sizeof path)) return 0;
#elif defined(__linux__) || defined(__ANDROID__) || defined(__APPLE__)
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0) return 0;
    path[n] = '\0';
#else
    (void)path;
    return 0;
#endif
    if (snprintf(out, size, "%s", path) >= (int)size) return 0;
    return 1;
}
void jarkins_log(const char *fmt, ...) {
    static FILE *f;
    static int opened;
    if (!opened) {
        opened = 1;
        char exe[4096], where[4200];
        struct stat st;
        int have_stat = 0;
        int beside = log_beside_game(exe, sizeof exe);
        if (beside) {
            have_stat = stat(exe, &st) == 0;
        }
        if (beside) {
            char *slash = strrchr(exe, '\\'), *fwd = strrchr(exe, '/');
            if (fwd > slash) slash = fwd;
            if (!slash) beside = 0;
            else {
                slash[1] = '\0';
                if (snprintf(where, sizeof where, "%sjarkins.log", exe) >= (int)sizeof where) beside = 0;
            }
        }
        f = fopen(beside ? where : "jarkins.log", "w");
        /* The first line says which file this is and when it was built, so the
         * log always names the build that wrote it. */
        if (f) {
            /* The executable's own size and write time name the exact build that
             * wrote this run: a file's __DATE__ only dates that one file, and a
             * change in another file leaves it unchanged. */
            char when[64] = "";
            if (have_stat) {
                time_t t = st.st_mtime;
                struct tm* tm = localtime(&t);
                if (tm) strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", tm);
                fprintf(f, "jarkins: log %s, built %s %s, exe %lld bytes, written %s\n",
                        where, __DATE__, __TIME__, (long long)st.st_size, when);
            } else
                fprintf(f, "jarkins: log %s, built %s %s\n",
                        beside ? where : "jarkins.log", __DATE__, __TIME__);
        }
    }
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    if (f) {
        vfprintf(f, fmt, ap);
        fflush(f);
    }
    vfprintf(stderr, fmt, ap2);
    va_end(ap2);
    va_end(ap);
}

/* --- what the pack has already claimed in the half ------------------------ */

/* Each answers 1 when the part of the half it uses covers the rectangle. They
 * are the pack's own reservations (src/tekken3_*_high_vram_used), absent on a
 * stock Expanded - where nothing else uses the half at all - so every test is
 * guarded by the pointer. */
extern int tekken3_stage_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
extern int tekken3_hit_effect_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
extern int tekken3_ttt1_wolf_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
extern int tekken3_ps2_laser_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
extern int tekken3_ps2_weapons_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
/* The arcade HUD's art (src/tekken3_arcade_hud.c), which is the one that keeps
 * the PS1 loading background's copies in the half for as long as those texels
 * stay in VRAM - through the fight and the cinematic after it. Without this
 * probe the overlay places its strip on a copy and both write it every frame:
 * the health numbers and the combo counter come out as flickering bits of the
 * loading screen. The roster's card tiles and the cinematics' props are kept
 * clear for the same reason: they are placed in the half too, and one of them
 * landing on the strip looks the same as the loading background did. */
extern int tekken3_arcade_hud_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
extern int tekken3_ttt1_roster_high_vram_used(int x, int y, int w, int h) __attribute__((weak));
extern int tekken3_cine_props_high_vram_used(int x, int y, int w, int h) __attribute__((weak));

/* One probe, in the shape the pack itself asks in: its own callers query a
 * 16-wide, 64-tall column (tekken3_ttt1_ps2_laser.c, tekken3_ttt1_combat.c), so
 * these functions are not asked about a whole screen-sized rectangle at once.
 * Asking for a big one was what made the game fault the moment a combo first
 * appeared - the frame the ink box grew and the search ran. */
enum { PROBE_W = 16, PROBE_H = 64 };
static int cell_used(int x, int y) {
    if (tekken3_stage_high_vram_used && tekken3_stage_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_hit_effect_high_vram_used && tekken3_hit_effect_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_ttt1_wolf_high_vram_used && tekken3_ttt1_wolf_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_ps2_laser_high_vram_used && tekken3_ps2_laser_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_ps2_weapons_high_vram_used && tekken3_ps2_weapons_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_arcade_hud_high_vram_used && tekken3_arcade_hud_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_ttt1_roster_high_vram_used && tekken3_ttt1_roster_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    if (tekken3_cine_props_high_vram_used && tekken3_cine_props_high_vram_used(x, y, PROBE_W, PROBE_H)) return 1;
    return 0;
}

/* Past the half's own bounds? */
static int beyond(int x, int y, int w, int h) {
    return x < 0 || y < HALF_Y || x + w > 1024 || y + h > 1024;
}

/* Is any of the rectangle claimed? Walked as a grid of 16x64 cells, so no single
 * call carries more than the pack expects (see cell_used). */
static int taken(int x, int y, int w, int h) {
    if (beyond(x, y, w, h)) return 1;
    for (int cy = y; cy < y + h; cy += PROBE_H)
        for (int cx = x; cx < x + w; cx += PROBE_W)
            if (cell_used(cx, cy)) return 1;
    return 0;
}

/* Is one 16 x 64 cell of the half free for this add-on? */
static int cell_free(int cx, int cy) {
    return !taken(cx, cy, TILE_W, CELL_H);
}

/* The widest picture, up to `limit`, that the lower band has free cells for at
 * `h` pixels tall. A picture is cut into 16-wide columns; a short column (up to
 * TILE_H rows) stacks CELL_H / h times in a free cell, and a taller one takes
 * ceil(h / TILE_H) cells. 0 when none fits. */
int jarkins_video_room(int h, int limit) {
    if (!usable || limit <= 0 || h <= 0)
        return 0;
    int cells = 0;
    for (int cy = HALF_Y; cy < TMST_BAND_Y; cy += CELL_H)
        for (int cx = 0; cx < 1024; cx += TILE_W)
            if (cell_free(cx, cy)) cells++;
    const int columns = h <= TILE_H ? cells * (CELL_H / h)
                                    : cells / ((h + TILE_H - 1) / TILE_H);
    const int room = columns * TILE_W;
    return room > limit ? limit : room;
}

/* --- start-up -------------------------------------------------------------- */

int jarkins_video_prepare(void) {
    if (prepared) return usable;
    prepared = 1;
    /* The half exists only if a plugin asks before the renderer starts
     * sampling it, which is what an activation callback is for. */
    if (!psx_mod_gpu_high_vram_enable()) {
        jarkins_log( "jarkins: no upper VRAM half - overlays off\n");
        return 0;
    }
    /* ... and only the renderers that can sample it show anything: the
     * Vulkan/Android path cannot, so say so rather than working invisibly. */
    if (!psx_mod_gpu_high_vram_ready()) {
        jarkins_log( "jarkins: this renderer cannot sample the upper half - "
                        "overlays off\n");
        return 0;
    }
    packet = psx_mod_alloc_gpu_dma_memory(BUF_BYTES, 16);
    if (!packet || !psx_mod_gpu_high_vram_source(packet, BUF_BYTES)) {
        jarkins_log( "jarkins: no packet memory in the GPU arena - overlays off\n");
        return 0;
    }
    usable = 1;
    jarkins_log( "jarkins: overlay ready\n");
    return 1;
}

/* An ARGB pixel as the GPU's 15-bit texel: 0x0000 reads as see-through (that
 * is how the canvas' empty pixels stay empty), bit 15 makes it half
 * see-through, the rest is BGR555. Black cannot be 0x0000 - it would be a hole
 * - so it takes the darkest blue there is, as TMST's overlay does. */
static uint16_t texel_of(uint32_t argb) {
    const unsigned a = argb >> 24;
    if (a < 128) return 0;
    const unsigned r = (argb >> 19) & 31u;
    const unsigned g = (argb >> 11) & 31u;
    const unsigned b = (argb >> 3) & 31u;
    const uint16_t c = (uint16_t)(b << 10 | g << 5 | r);
    if (a < 255) return (uint16_t)(0x8000u | c);
    return c ? c : 0x0421u;
}

static uint32_t xy(int x, int y) {
    return ((uint32_t)(y & 0xFFFF) << 16) | (uint32_t)(x & 0xFFFF);
}

static void word(uint32_t w) {
    psx_mod_write_word(at, w);
    at += 4;
}

/* --- the tiles of the picture --------------------------------------------- */

/* Does this picture column hold any ink? The runs are cut where there is none
 * for a wide enough stretch, so a readout is not split across two runs. */
static int ink_in_column(int x) {
    for (int y = box_y; y < box_y + box_h; y++)
        if ((picture[(size_t)y * (size_t)pic_w + (size_t)x] >> 24) >= 128)
            return 1;
    return 0;
}

static int row_has_ink(int y, int x0, int x1) {
    const uint32_t *row = picture + (size_t)y * (size_t)pic_w;
    for (int x = x0; x <= x1; x++)
        if ((row[x] >> 24) >= 128) return 1;
    return 0;
}

static int column_has_ink(int x, int y0, int y1) {
    for (int y = y0; y <= y1; y++)
        if ((picture[(size_t)y * (size_t)pic_w + (size_t)x] >> 24) >= 128)
            return 1;
    return 0;
}

static void add_tile_rect(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (tile_count >= MAX_TILES) {
        tile_overflow = 1;
        return;
    }
    tiles[tile_count].x = x;
    tiles[tile_count].y = y;
    tiles[tile_count].w = w;
    tiles[tile_count].h = h;
    tile_count++;
}

/* One band of ink rows [y0..y1] in the columns x0..x1: tight to the columns
 * that hold ink in the band, then cut into pieces at most TILE_W wide and
 * TILE_H tall. */
static void add_tile_band(int x0, int x1, int y0, int y1) {
    int xa = x1 + 1, xb = x0 - 1;
    for (int x = x0; x <= x1; x++)
        if (column_has_ink(x, y0, y1)) {
            if (x < xa) xa = x;
            if (x > xb) xb = x;
        }
    if (xa > xb) return;
    for (int by = y0; by <= y1; by += TILE_H) {
        int bh = y1 - by + 1;
        if (bh > TILE_H) bh = TILE_H;
        for (int bx = xa; bx <= xb; bx += TILE_W) {
            int bw = xb - bx + 1;
            if (bw > TILE_W) bw = TILE_W;
            add_tile_rect(bx, by, bw, bh);
        }
    }
}

/* One run of picture columns that holds ink: split its rows at the empty
 * stretches between readouts, so the health numbers and a combo block below
 * them are separate bands instead of one tall box. */
static void add_tile_run(int x0, int x1) {
    const int end = box_y + box_h;
    int run = -1, last_ink = -1;
    for (int y = box_y; y < end; y++) {
        if (row_has_ink(y, x0, x1)) {
            if (run < 0) run = y;
            last_ink = y;
        } else if (run >= 0 && y - last_ink > ROW_GAP) {
            add_tile_band(x0, x1, run, last_ink);
            run = -1;
        }
    }
    if (run >= 0)
        add_tile_band(x0, x1, run, last_ink);
}

/* Splits the canvas' ink into tiles: first at the wide empty columns between
 * readouts, then at the empty rows between them, then into cell-sized pieces.
 * Sorted by picture row and column, so a layout keeps the same tiles when a
 * combo block joins the health numbers. */
static void build_tiles(void) {
    tile_count = 0;
    tile_overflow = 0;
    const int end = box_x + box_w;
    int run = -1, last_ink = -1;
    for (int x = box_x; x < end; x++) {
        if (ink_in_column(x)) {
            if (run < 0) run = x;
            last_ink = x;
        } else if (run >= 0 && x - last_ink > PIECE_GAP) {
            add_tile_run(run, last_ink);
            run = -1;
        }
    }
    if (run >= 0)
        add_tile_run(run, last_ink);
    /* Nothing at all on the canvas: there is then nothing to draw, but the box
     * the canvas reported says something was; fall back to the whole box, so a
     * blank frame still ends in a picture rather than a lost chain. */
    if (tile_count == 0) {
        for (int by = box_y; by < box_y + box_h; by += TILE_H) {
            int bh = box_y + box_h - by;
            if (bh > TILE_H) bh = TILE_H;
            for (int bx = box_x; bx < end; bx += TILE_W) {
                int bw = end - bx;
                if (bw > TILE_W) bw = TILE_W;
                add_tile_rect(bx, by, bw, bh);
            }
        }
    }
    /* Built run by run (left to right), sorted here by row and column. */
    for (int i = 1; i < tile_count; i++) {
        tile_t t = tiles[i];
        int j = i - 1;
        while (j >= 0 && (tiles[j].y > t.y ||
                          (tiles[j].y == t.y && tiles[j].x > t.x))) {
            tiles[j + 1] = tiles[j];
            j--;
        }
        tiles[j + 1] = t;
    }
}

/* How many tiles from `first` share one quad: tiles in one picture row, next
 * to each other in the picture, in adjacent cells of one cell row, with the
 * whole run inside the 8-bit U range of its texture page. Stores the run's
 * width and answers the number of tiles in it. */
static int run_length(int first, int *width) {
    const tile_t *run = &tiles[first];
    const int u0 = run->cx - (run->cx / 64) * 64;
    int w = run->w, n = 1;
    while (first + n < tile_count) {
        const tile_t *last = &tiles[first + n - 1];
        const tile_t *next = &tiles[first + n];
        if (next->y != run->y || next->h != run->h || next->cy != run->cy ||
            next->ty != run->ty) break;
        if (last->w != TILE_W || next->x != last->x + last->w ||
            next->cx != last->cx + TILE_W) break;
        if (u0 + w + next->w > 255) break;
        w += next->w;
        n++;
    }
    *width = w;
    return n;
}

static int count_quads(void) {
    int n = 0;
    for (int i = 0; i < tile_count;) {
        int width = 0;
        i += run_length(i, &width);
        n++;
    }
    return n;
}

/* Two tiles that are next to each other in the picture row, with the same
 * height, belong to the same run and want adjacent cells. */
static int tiles_join(const tile_t *a, const tile_t *b) {
    return b->y == a->y && b->h == a->h && b->x == a->x + a->w;
}

/* Finds room for every tile in the upper half's free rows. The free rows are
 * probed per 16 x 16 block: a 16 x 64 cell the pack has partly claimed still
 * gives up its free rows, which matters in a fight where most of the half is
 * reserved. Runs of neighbouring tiles (one row of a band or a short label
 * column) stay in adjacent columns, up to 15 tiles and 255 texels, the most
 * one 8-bit U page can hold. Each run goes to the lowest free rows it fits,
 * tallest runs first, so short text bands fill the gaps; rows in the lower
 * half of the upper region (y 512..767, clear of TMST's overlay band at
 * y 768..1023) win. A run that does not fit whole is split into smaller
 * pieces. Answers 0 when even single tiles have nowhere to go: nothing is
 * drawn then rather than written over another user's texels. */
static void probe_free_map(free_map freebits) {
    for (int c = 0; c < FINE_COLS; c++) {
        for (int w = 0; w < FREE_WORDS; w++) freebits[c][w] = 0;
        for (int r = 0; r < 8; r++) {
            const int cy = HALF_Y + r * CELL_H;
            if (cell_free(c * TILE_W, cy)) {
                bits_mark(freebits[c], r * CELL_H, CELL_H, 1);
            } else {
                for (int q = 0; q < 4; q++)
                    if (!taken(c * TILE_W, cy + q * 16, TILE_W, 16))
                        bits_mark(freebits[c], r * CELL_H + q * 16, 16, 1);
            }
        }
    }
}

static int place_tiles(void) {
    if (tile_count <= 0) return 0;
    enum { MAX_RUN = 15 };
    free_map freebits;
    probe_free_map(freebits);
    int free_rows = 0;
    for (int c = 0; c < FINE_COLS; c++)
        for (int w = 0; w < FREE_WORDS; w++)
            free_rows += __builtin_popcountll(freebits[c][w]);
    /* The pieces a quad can draw: neighbouring tiles of one picture row, at
     * most MAX_RUN tiles and 255 texels wide. */
    piece_t pieces[MAX_TILES];
    int piece_count = 0;
    for (int i = 0; i < tile_count;) {
        int n = 1;
        while (i + n < tile_count && tiles_join(&tiles[i + n - 1], &tiles[i + n]))
            n++;
        int left = n, at = i;
        while (left > 0) {
            int want = 0, width = 0;
            while (want < left && want < MAX_RUN &&
                   width + tiles[at + want].w <= 255) {
                width += tiles[at + want].w;
                want++;
            }
            if (want == 0) want = 1;    /* one tile is at most 16 wide */
            pieces[piece_count].first = at;
            pieces[piece_count].count = want;
            pieces[piece_count].width = width;
            piece_count++;
            at += want;
            left -= want;
        }
        i += n;
    }
    /* Tallest first, then widest: tall bands leave narrow gaps that the short
     * text bands fill. */
    for (int a = 1; a < piece_count; a++) {
        const piece_t p = pieces[a];
        const int ph = tiles[p.first].h;
        int b = a - 1;
        while (b >= 0 && (tiles[pieces[b].first].h < ph ||
                          (tiles[pieces[b].first].h == ph && pieces[b].width < p.width))) {
            pieces[b + 1] = pieces[b];
            b--;
        }
        pieces[b + 1] = p;
    }
    int upper_used = 0;
    for (int pi = 0; pi < piece_count; pi++) {
        int first = pieces[pi].first;
        int left = pieces[pi].count;
        const int height = tiles[first].h;
        while (left > 0) {
            int best_c = -1, best_y = 1000, best_n = 0;
            for (int want = left < MAX_RUN ? left : MAX_RUN; want >= 1; want--) {
                int width = 0;
                for (int k = 0; k < want; k++) width += tiles[first + k].w;
                if (width > 255) continue;
                for (int c = 0; c + want <= FINE_COLS; c++) {
                    const int u0 = (c % 4) * TILE_W;
                    if (u0 + width > 255) continue;
                    int y = -1;
                    const int max0 = PAGE_ROWS - 1 - height;
                    const int lim0 = best_y < 1000 && best_y - 1 < max0 ? best_y - 1 : max0;
                    for (int t = 0; t <= lim0; t++)
                        if (run_free(freebits, c, want, t, height)) { y = t; break; }
                    if (y < 0) {
                        const int max1 = 2 * PAGE_ROWS - 1 - height;
                        const int lim1 = best_y < 1000 && best_y - 1 < max1 ? best_y - 1 : max1;
                        for (int t = PAGE_ROWS; t <= lim1; t++)
                            if (run_free(freebits, c, want, t, height)) { y = t; break; }
                    }
                    if (y < 0) continue;
                    if (y < best_y || (y == best_y && best_c >= 0 && c < best_c)) {
                        best_y = y;
                        best_c = c;
                        best_n = want;
                    }
                }
                if (best_n) break;    /* the largest piece that fits */
            }
            if (!best_n) {
                static int told;
                if (!told) {
                    told = 1;
                    int ink_rows = 0;
                    for (int t = 0; t < tile_count; t++) ink_rows += tiles[t].h;
                    jarkins_log("jarkins: VRAM free %d cell(s) of texels, ink needs %d "
                                    "cell(s) in %d tile(s)\n",
                                free_rows / CELL_H, ink_rows / CELL_H, tile_count);
                }
                return 0;
            }
            const int band = best_y >= PAGE_ROWS ? TMST_BAND_Y : HALF_Y;
            for (int k = 0; k < best_n; k++) {
                bits_mark(freebits[best_c + k], best_y, height, 0);
                tiles[first + k].cx = (best_c + k) * TILE_W;
                tiles[first + k].cy = band;
                tiles[first + k].ty = best_y - (band - HALF_Y);
            }
            if (band == TMST_BAND_Y) upper_used = 1;
            first += best_n;
            left -= best_n;
        }
    }
    return upper_used ? 2 : 1;
}

/* Uploads one tile into its cell, at its own row inside the cell. */
static void upload_tile(const tile_t *t) {
    const int cx = t->cx, uy = t->cy + t->ty, tw = t->w, th = t->h;
    for (int r = 0; r < th; r++) {
        const uint32_t *src = picture + (size_t)(t->y + r) * (size_t)pic_w + (size_t)t->x;
        for (int i = 0; i < tw; i++) row_texels[i] = texel_of(src[i]);
        if (tw & 1) row_texels[tw] = row_texels[tw - 1];   /* even, as the GPU likes */
        (void)psx_mod_gpu_high_vram_upload(cx, uy + r, tw + (tw & 1), 1, row_texels);
    }
}

/* Lays the quad that draws `tw` x `th` texels at `cx`,`cy + ty` in the half,
 * over the rectangle at `px`,`py` in the game's 368x480 coordinates. The
 * cell's 64-aligned x is its texture page base; U/V are offsets inside that
 * page. A tile is at most 16 wide, so U stays at most 64; a band is at most
 * 60 rows and starts at ty <= 63 - 60, so V stays at most 252. */
static void add_quad(int px, int py, int tw, int th, int cx, int cy, int ty) {
    /* The page: x in 64-texel blocks, y in 256-line rows above 512, and bit 11
     * - the System 12 bit that means "the upper half" for a primitive drawn
     * from this add-on's own packet memory. It rides in the quad's fourth word
     * (bits 16-31), which is where a polygon's texture page belongs; the GPU's
     * drawing mode is left exactly as the game set it. */
    const int band = cy >= TMST_BAND_Y ? TMST_BAND_Y : HALF_Y;
    const int page_x = (cx / 64) * 64;
    const uint32_t page = (uint32_t)((page_x / 64) & 15) |
                          (uint32_t)(((band - HALF_Y) / 256) & 1) << 4 |
                          2u << 7 /* 15-bit texels */ |
                          1u << 11;
    const uint32_t u0 = (uint32_t)(cx - page_x);
    const uint32_t u1 = u0 + (uint32_t)tw;
    const uint32_t v0 = (uint32_t)(cy + ty - band);
    const uint32_t v1 = v0 + (uint32_t)th;

    /* Textured quad at 1:1, raw texels, the half see-through ones blended. */
    word(0x2E808080u);
    word(xy(px, py));                 word(u0 | v0 << 8);
    word(xy(px + tw, py));            word(u1 | v0 << 8 | page << 16);
    word(xy(px, py + th));            word(u0 | v1 << 8);
    word(xy(px + tw, py + th));       word(u1 | v1 << 8);
    quads++;
}

/* The whole chain, rebuilt each frame the picture is shown: one quad per run
 * of tiles, split across as many nodes as it needs (up to MAX_NODES). Each
 * node's tag top byte is the number of words that follow it; its low 24 bits
 * point at the next node, or end the list (0xFFFFFF) at the last. Answers 1
 * when quads beyond the chain's limit had to be left out. */
static int build_chain(void) {
    const uint32_t stride = (uint32_t)NODE_WORDS * 4u;
    int node = 0, in_node = 0, dropped = 0;
    uint32_t node_at = packet;
    at = packet + 4;                 /* the tag is written once the words are counted */
    quads = 0;
    /* The clip widened to the picture's right edge for our quads: the game's own
     * area for everything else. A backdrop covers the whole picture, so then the
     * clip is the whole 368x480 canvas. */
    if (backdrop_on) {
        word(0xE3000000u);
        word(0xE4000000u | (uint32_t)(JARKINS_OSD_H - 1) << 10 |
             (uint32_t)(JARKINS_OSD_DRAW_W - 1));
        /* One flat rectangle behind every textured tile. */
        word(0x60000000u | (backdrop_gp0 & 0xFFFFFFu));
        word(xy(0, 0));
        word((uint32_t)JARKINS_OSD_DRAW_W | (uint32_t)JARKINS_OSD_H << 16);
    } else {
        word(area_e3);
        word((area_e4 & ~0x3FFu) | (uint32_t)(JARKINS_OSD_DRAW_W - 1));
    }
    for (int i = 0; i < tile_count;) {
        int width = 0;
        const int n = run_length(i, &width);
        if (in_node >= MAX_QUADS) {
            if (node + 1 >= MAX_NODES) {
                dropped = 1;
                break;
            }
            psx_mod_write_word(node_at,
                ((uint32_t)((at - (node_at + 4)) / 4u) << 24) |
                ((node_at + stride) & 0x00FFFFFFu));
            node++;
            node_at = packet + (uint32_t)node * stride;
            at = node_at + 4;
            in_node = 0;
        }
        for (int k = i; k < i + n; k++)
            upload_tile(&tiles[k]);
        const tile_t *run = &tiles[i];
        add_quad(run->x, run->y, width, run->h, run->cx, run->cy, run->ty);
        in_node++;
        i += n;
    }
    /* ... and the game's own area back, so whatever is walked next - the frame's
     * other lists, the next frame's - is clipped exactly as the game asked. */
    word(area_e3);
    word(area_e4);
    psx_mod_write_word(node_at,
        ((uint32_t)((at - (node_at + 4)) / 4u) << 24) | 0x00FFFFFFu);
    return dropped;
}

/* Takes the picture away.
 *
 * Not splicing is not enough. Some screens do not rebuild every list each
 * frame (Practice, the pause menu, the round's own transition - which is what
 * the "strip still in this list" line in the log says), so a chain spliced into
 * one of them is walked again and again, still drawing the picture of the frame
 * it was last laid for. That is how the round's health numbers stayed on screen
 * over the winner's pose and on past the results, and how the bar under them
 * turned into whatever the texels beneath it held once the box or its place in
 * the half changed under a frame that was no longer rebuilt.
 *
 * So the frame that stops showing ends the chain itself: a tag with no words
 * after it and the list's own terminator as its next, written over the chain's
 * head. Whatever still points at us now walks into that and draws nothing, and
 * a picture that comes back is laid over the same head again (or found already
 * in a list, as the splice below finds it). */
static void retract(void) {
    if (!usable)
        return;
    psx_mod_write_word(packet, 0x00FFFFFFu);   /* no GP0 words; the walk ends */
}

void jarkins_video_backdrop(int on, uint32_t gp0) {
    backdrop_on = on != 0;
    backdrop_gp0 = gp0 & 0xFFFFFFu;
}

void jarkins_video_show(const uint32_t *argb, int w, int h,
                        int x0, int y0, int x1, int y1) {
    linked = 0;
    picture = argb;
    if (w > 0) pic_w = w;
    if (h > 0) pic_h = h;
    want = 0;
    /* NULL is the canvas' "nothing was drawn this frame": nothing to show, so
     * the chain is taken out of the picture rather than left to draw on. */
    if (!argb) {
        retract();
        return;
    }
    if (!usable) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > pic_w - 1) x1 = pic_w - 1;
    if (y1 > pic_h - 1) y1 = pic_h - 1;
    if (x1 < x0 || y1 < y0) {
        retract();
        return;
    }
    box_x = x0; box_y = y0; box_w = x1 - x0 + 1; box_h = y1 - y0 + 1;
    build_tiles();
    if (tile_overflow) {
        static int told;
        if (!told) {
            told = 1;
            jarkins_log("jarkins: canvas ink needs more than %d tiles - "
                            "extra tiles not drawn\n", MAX_TILES);
        }
    }
    const int placed = place_tiles();
    if (!placed) {
        static int told;
        if (!told) {
            told = 1;
            jarkins_log( "jarkins: no free cell in the half for %d tile(s), "
                            "%dx%d - nothing drawn\n", tile_count, box_w, box_h);
        }
        retract();
        return;
    }
    want = 1;
    if (build_chain()) {
        static int told;
        if (!told) {
            told = 1;
            jarkins_log("jarkins: canvas needs more than %d quads in the chain - "
                            "extra tiles not drawn\n", MAX_QUADS * MAX_NODES);
        }
    }
    /* What the overlay was given and where it put it: once, then again only when
     * the picture changes shape - the tiles, and the cells they went into, are
     * what say whether something went missing or moved. */
    static int told_q = -1, told_tc = -1, told_placed = -1;
    if (quads != told_q || tile_count != told_tc || placed != told_placed) {
        told_q = quads; told_tc = tile_count; told_placed = placed;
        jarkins_log( "jarkins: canvas box x %d..%d y %d..%d in %d tile(s) "
                        "(%s band), first cell %d,%d, in %d quad(s), drawn x %d..%d\n",
                box_x, box_x + box_w - 1, box_y, box_y + box_h - 1,
                tile_count, placed == 2 ? "upper" : "lower",
                tiles[0].cx, tiles[0].cy, quads,
                (int)(area_e3 & 0x3FFu), (int)(area_e4 & 0x3FFu));
    }
    /* The area the game's own primitives are clipped to, so a readout that still
     * stops short can be told apart from one the clip cut. */
    static int told_area = -1;
    if ((int)(area_e4 & 0x3FFu) != told_area) {
        told_area = (int)(area_e4 & 0x3FFu);
        jarkins_log( "jarkins: the game draws inside x %d..%d - the overlay widens it to %d\n",
                (int)(area_e3 & 0x3FFu), (int)(area_e4 & 0x3FFu), JARKINS_OSD_DRAW_W - 1);
    }
}

/* --- the Options screen's indexed panel ----------------------------------
 *
 * A full-screen menu cannot lean on the 15-bit canvas path in a busy paused
 * fight: the pack's reservations leave as little as sixty 16 x 64 cells of the
 * upper half free while the lettering and its giant TEKKEN 3 watermark, drawn
 * as 15-bit texels in bounding boxes, ask for a hundred or more. So the
 * Options screen is built as a short list of flat rectangles and text strings,
 * and every string is uploaded as 4-bit indexed texels - a quarter of the
 * space.
 *
 * Each string is set in one of sixteen 16-colour palettes (entry 0 is
 * transparent, 1 the drop shadow, 2 the outline, 3..15 thirteen steps of the
 * top-to-bottom gradient). Its ink is cut into tiles 64 texels wide (one
 * 16-halfword column) and 60 rows tall, and each tile goes into free rows of a
 * column and at most 60 rows of one 256-line page (V is 8 bits, so V1 must
 * stay at or below 255). The palette block (16 halfwords x 16 lines) takes a
 * free 16 x 16 patch too. A tile is its own textured quad, with the System 12
 * bits the renderer already reads for the canvas path: texpage bit 11 for the
 * upper half and CLUT bit 15 for a palette above line 512. The picture is one
 * chain (up to MAX_NODES nodes, 248 words of primitives each), so the
 * backdrop, the highlight bars and every string are drawn in the order the
 * screen asked for them.
 *
 * The screen is rendered with the same jarkins_ui_font.h faces and the same
 * three passes as the canvas text (shadow, outline, fill), so the lettering
 * keeps its shape, outline and gradient at full 368 x 480 resolution.
 */
enum {
    MAX_PELEM = 48, PELEM_TEXT = 80, MAX_PTILE = 192,
    PSCR_W = 640, PSCR_H = 264,
    PAL_STYLES = 16, PAL_COLORS = 16,
    PTILE_W = 64, PTILE_H = 60,
    PRECT_WORDS = 3, PQUAD_WORDS = 9,
    PANEL_PRIM_CAP = 248
};

typedef struct {
    int kind;                       /* 0: solid rectangle, 1: text string */
    int x, y, w, h;
    uint32_t gp0;
    int font, scale, style;
    char text[PELEM_TEXT];
    int bx, by, bw, bh;             /* the ink box, in screen coordinates */
    int sx, sy;                     /* its top-left in pscratch */
    int first_tile, tile_count;
} pelem_t;

typedef struct {
    int px, py;                     /* the tile's top-left on screen */
    int sx, sy;                     /* its top-left in pscratch */
    int w, h;                       /* texels, at most 64 x 60 */
    int style;                      /* its palette row */
    int cx, cy, ty;                 /* where it went in the half */
} ptile_t;

static pelem_t pelem[MAX_PELEM];
static int pelem_count;
static ptile_t ptile[MAX_PTILE];
static int ptile_count;
static int panel_building, scene_ready;
static uint32_t scene_backdrop;
static int panel_rect_count, panel_upper, panel_dropped;
static int clut_col, clut_row;
static struct { uint32_t top, bottom, outline, shadow; int set; } pstyle[PAL_STYLES];
static uint16_t ppal[PAL_STYLES][PAL_COLORS];
static uint8_t pscratch[PSCR_W * PSCR_H];

void jarkins_video_style(int style, uint32_t top_gp0, uint32_t bottom_gp0,
                         uint32_t outline_gp0, uint32_t shadow_gp0) {
    if (style < 0 || style >= PAL_STYLES) return;
    pstyle[style].top = top_gp0;
    pstyle[style].bottom = bottom_gp0;
    pstyle[style].outline = outline_gp0;
    pstyle[style].shadow = shadow_gp0;
    pstyle[style].set = 1;
}

void jarkins_video_panel_reset(void) {
    scene_ready = 0;
    panel_building = 0;
    pelem_count = 0;
}

void jarkins_video_panel_begin(uint32_t backdrop_gp0) {
    pelem_count = 0;
    scene_backdrop = backdrop_gp0 & 0xFFFFFFu;
    panel_building = 1;
    scene_ready = 0;
}

void jarkins_video_panel_rect(int x, int y, int w, int h, uint32_t gp0) {
    if (!panel_building || pelem_count >= MAX_PELEM || w <= 0 || h <= 0) return;
    pelem_t *e = &pelem[pelem_count++];
    memset(e, 0, sizeof *e);
    e->kind = 0;
    e->x = x; e->y = y; e->w = w; e->h = h;
    e->gp0 = gp0 & 0xFFFFFFu;
}

void jarkins_video_panel_text(int x, int y, const char *text, int font,
                              int scale, int style) {
    if (!panel_building || pelem_count >= MAX_PELEM || !text || !*text) return;
    pelem_t *e = &pelem[pelem_count++];
    memset(e, 0, sizeof *e);
    e->kind = 1;
    e->x = x; e->y = y;
    e->font = font;
    e->scale = scale < 1 ? 1 : scale;
    e->style = style & (PAL_STYLES - 1);
    size_t n = strlen(text);
    if (n >= PELEM_TEXT) n = PELEM_TEXT - 1;
    memcpy(e->text, text, n);
    e->text[n] = '\0';
}

void jarkins_video_panel_end(void) {
    if (!panel_building) return;
    panel_building = 0;
    scene_ready = 1;
}

int jarkins_video_scene_ready(void) {
    return scene_ready;
}

static uint16_t gp0_texel(uint32_t gp0) {
    const unsigned r = (gp0 & 0xFFu) >> 3;
    const unsigned g = ((gp0 >> 8) & 0xFFu) >> 3;
    const unsigned b = ((gp0 >> 16) & 0xFFu) >> 3;
    const uint16_t c = (uint16_t)(b << 10 | g << 5 | r);
    return c ? c : 0x0421u;         /* black cannot be 0x0000 (transparent) */
}

static uint32_t gp0_mix(uint32_t a, uint32_t b, int t, int n) {
    const uint32_t r = ((a & 0xFFu) * (uint32_t)(n - t) + (b & 0xFFu) * (uint32_t)t) / (uint32_t)n;
    const uint32_t g = (((a >> 8) & 0xFFu) * (uint32_t)(n - t) + ((b >> 8) & 0xFFu) * (uint32_t)t) / (uint32_t)n;
    const uint32_t bl = (((a >> 16) & 0xFFu) * (uint32_t)(n - t) + ((b >> 16) & 0xFFu) * (uint32_t)t) / (uint32_t)n;
    return r | (g << 8) | (bl << 16);
}

static void build_palettes(void) {
    memset(ppal, 0, sizeof ppal);
    for (int s = 0; s < PAL_STYLES; s++) {
        if (!pstyle[s].set) continue;
        ppal[s][0] = 0x0000u;
        ppal[s][1] = gp0_texel(pstyle[s].shadow);
        ppal[s][2] = gp0_texel(pstyle[s].outline);
        for (int l = 0; l < 13; l++)
            ppal[s][3 + l] = gp0_texel(gp0_mix(pstyle[s].top, pstyle[s].bottom, l, 12));
    }
}

static unsigned panel_glyph_at(unsigned ch) {
    if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
    if (ch < 32 || ch > 126) ch = '?';
    return ch - 32;
}

static void pblock(int ax, int ay, int size, int idx, int ox, int oy, int sw, int sh) {
    const int sx = ax - ox, sy = ay - oy;
    for (int dy = 0; dy < size; dy++) {
        const int y = sy + dy;
        if (y < 0 || y >= sh) continue;
        uint8_t *row = pscratch + (size_t)y * PSCR_W;
        for (int dx = 0; dx < size; dx++) {
            const int x = sx + dx;
            if (x >= 0 && x < sw) row[x] = (uint8_t)idx;
        }
    }
}

/* Renders one text element into pscratch, exactly as the canvas path sets it
 * (shadow, outline, then gradient fill per face row), and tightens its ink box.
 * Answers 0 for a blank or oversized string. */
static int panel_layout_text(pelem_t *e) {
    if (e->font < JARKINS_FONT_MENU || e->font > JARKINS_FONT_SMALL)
        e->font = JARKINS_FONT_MENU;
    const JarkinsUiFace *f = &JARKINS_UI_FACES[e->font];
    const int h = f->height, cw = f->width, sc = e->scale;
    int adv_sum = 0;
    for (const unsigned char *p = (const unsigned char *)e->text; *p; p++)
        adv_sum += f->advance[panel_glyph_at(*p)];
    adv_sum *= sc;
    const int edge = sc <= 2 ? 1 : sc / 2;
    const int sh_off = edge;
    const int pad = 3 * edge + 2;
    const int sw = adv_sum + cw * sc + 2 * pad + 2;
    const int sh = h * sc + 2 * pad + 2;
    if (sw > PSCR_W || sh > PSCR_H) return 0;
    for (int r = 0; r < sh; r++)
        memset(pscratch + (size_t)r * PSCR_W, 0, (size_t)sw);
    const int ox = e->x - pad, oy = e->y - pad;
    const uint32_t *rows = f->rows;
    for (int pass = 0; pass < 3; pass++) {
        int cx = e->x;
        for (const unsigned char *p = (const unsigned char *)e->text; *p; p++) {
            const unsigned gi = panel_glyph_at(*p);
            for (int r = 0; r < h; r++) {
                const uint32_t bits = rows[(size_t)gi * (size_t)h + (size_t)r];
                if (!bits) continue;
                const int lvl = 3 + (12 * r) / (h - 1);
                for (int c = 0; c < cw; c++) {
                    if (!(bits & (1u << c))) continue;
                    const int bx = cx + c * sc, by = e->y + r * sc;
                    if (pass == 0)
                        pblock(bx + sh_off, by + sh_off, sc + 2 * edge, 1, ox, oy, sw, sh);
                    else if (pass == 1)
                        pblock(bx - edge, by - edge, sc + 2 * edge, 2, ox, oy, sw, sh);
                    else
                        pblock(bx, by, sc, lvl, ox, oy, sw, sh);
                }
            }
            cx += f->advance[gi] * sc;
        }
    }
    int minx = sw, miny = sh, maxx = -1, maxy = -1;
    for (int y = 0; y < sh; y++) {
        const uint8_t *row = pscratch + (size_t)y * PSCR_W;
        for (int x = 0; x < sw; x++) {
            if (!row[x]) continue;
            if (x < minx) minx = x;
            if (x > maxx) maxx = x;
            if (y < miny) miny = y;
            if (y > maxy) maxy = y;
        }
    }
    e->bx = ox + minx; e->by = oy + miny;
    e->bw = maxx >= minx ? maxx - minx + 1 : 0;
    e->bh = maxy >= miny ? maxy - miny + 1 : 0;
    e->sx = minx; e->sy = miny;
    return e->bw > 0 && e->bh > 0;
}

/* Cuts every string's ink box into tiles of at most 64 x 60 texels. */
static int panel_build_tiles(void) {
    ptile_count = 0;
    for (int i = 0; i < pelem_count; i++) {
        pelem_t *e = &pelem[i];
        e->first_tile = ptile_count;
        e->tile_count = 0;
        if (e->kind != 1) continue;
        if (!panel_layout_text(e)) continue;
        for (int oy = 0; oy < e->bh; oy += PTILE_H) {
            for (int ox = 0; ox < e->bw; ox += PTILE_W) {
                if (ptile_count >= MAX_PTILE) return 0;
                ptile_t *t = &ptile[ptile_count++];
                t->px = e->bx + ox;
                t->py = e->by + oy;
                t->sx = e->sx + ox;
                t->sy = e->sy + oy;
                t->w = e->bw - ox > PTILE_W ? PTILE_W : e->bw - ox;
                t->h = e->bh - oy > PTILE_H ? PTILE_H : e->bh - oy;
                t->style = e->style;
                t->cx = t->cy = t->ty = 0;
            }
        }
        e->tile_count = ptile_count - e->first_tile;
    }
    return 1;
}

/* Puts the palette block and every tile into free rows of the half. Tiles are
 * 16 halfwords wide (one column of the free map); tallest first, lowest rows
 * first, the lower band (y 512..767) before the upper one. */
static int panel_place_tiles(void) {
    free_map freebits;
    probe_free_map(freebits);
    clut_col = -1;
    clut_row = 0;
    for (int y = 0; y + 16 <= 2 * PAGE_ROWS && clut_col < 0; y++) {
        for (int c = 0; c < FINE_COLS; c++) {
            if (!run_free(freebits, c, 1, y, 16)) continue;
            clut_col = c;
            clut_row = y;
            break;
        }
    }
    if (clut_col < 0) return 0;
    bits_mark(freebits[clut_col], clut_row, 16, 0);
    int order[MAX_PTILE];
    for (int i = 0; i < ptile_count; i++) order[i] = i;
    for (int a = 1; a < ptile_count; a++) {
        const int v = order[a];
        int b = a - 1;
        while (b >= 0 && (ptile[order[b]].h < ptile[v].h ||
                          (ptile[order[b]].h == ptile[v].h && ptile[order[b]].w < ptile[v].w))) {
            order[b + 1] = order[b];
            b--;
        }
        order[b + 1] = v;
    }
    for (int oi = 0; oi < ptile_count; oi++) {
        ptile_t *t = &ptile[order[oi]];
        int bc = -1, by = 1000;
        for (int c = 0; c < FINE_COLS; c++) {
            if ((c % 4) * 64 + t->w > 255) continue;  /* U1 must fit 8 bits */
            const int lim0 = PAGE_ROWS - 1 - t->h;
            const int lim1 = 2 * PAGE_ROWS - 1 - t->h;
            for (int y = 0; y <= lim0 && y < by; y++)
                if (run_free(freebits, c, 1, y, t->h)) { by = y; bc = c; break; }
            for (int y = PAGE_ROWS; y <= lim1 && y < by; y++)
                if (run_free(freebits, c, 1, y, t->h)) { by = y; bc = c; break; }
        }
        if (bc < 0) return 0;
        bits_mark(freebits[bc], by, t->h, 0);
        const int band = by >= PAGE_ROWS ? TMST_BAND_Y : HALF_Y;
        t->cx = bc * TILE_W;
        t->cy = band;
        t->ty = by - (band - HALF_Y);
    }
    return 1;
}

static uint32_t panel_clut_attr(int style) {
    /* Style s is row clut_row + s of the palette block; CLUT X is in
     * 16-halfword units, Y above 512 is flagged by bit 15 (System 12). */
    const int y = clut_row + (style & (PAL_STYLES - 1));
    return (uint32_t)(clut_col & 0x3F) | ((uint32_t)(y & 0x1FF) << 6) | 0x8000u;
}

/* Uploads one tile: 16 halfwords a row, four 4-bit texels to a halfword with
 * the leftmost texel in the lowest nibble. */
static void panel_upload_tile(const ptile_t *t) {
    uint16_t row[16];
    for (int r = 0; r < t->h; r++) {
        memset(row, 0, sizeof row);
        const uint8_t *src = pscratch + (size_t)(t->sy + r) * PSCR_W + (size_t)t->sx;
        for (int x = 0; x < t->w; x++) {
            const unsigned v = src[x] & 15u;
            if (v) row[x >> 2] |= (uint16_t)(v << ((x & 3) * 4));
        }
        (void)psx_mod_gpu_high_vram_upload(t->cx, t->cy + t->ty + r, 16, 1, row);
    }
}

static void panel_add_quad(const ptile_t *t) {
    const int band = t->cy >= TMST_BAND_Y ? TMST_BAND_Y : HALF_Y;
    const int page_x = (t->cx / 64) * 64;
    const uint32_t page = (uint32_t)((page_x / 64) & 15) |
                          (uint32_t)(((band - HALF_Y) / 256) & 1) << 4 |
                          1u << 11;        /* 4-bit texels, upper half */
    const uint32_t u0 = (uint32_t)(t->cx - page_x) * 4;
    const uint32_t u1 = u0 + (uint32_t)t->w;
    const uint32_t v0 = (uint32_t)(t->cy + t->ty - band);
    const uint32_t v1 = v0 + (uint32_t)t->h;
    const uint32_t clut = panel_clut_attr(t->style) << 16;
    word(0x2E808080u);
    word(xy(t->px, t->py));                 word(u0 | v0 << 8 | clut);
    word(xy(t->px + t->w, t->py));          word(u1 | v0 << 8 | page << 16);
    word(xy(t->px, t->py + t->h));          word(u0 | v1 << 8);
    word(xy(t->px + t->w, t->py + t->h));   word(u1 | v1 << 8);
    quads++;
}

static void panel_node_open(int first, int *words) {
    word(0xE3000000u);
    word(0xE4000000u | (uint32_t)(JARKINS_OSD_H - 1) << 10 |
         (uint32_t)(JARKINS_OSD_DRAW_W - 1));
    *words = 2;
    if (first) {
        word(0x60000000u | (scene_backdrop & 0xFFFFFFu));
        word(xy(0, 0));
        word((uint32_t)JARKINS_OSD_DRAW_W | (uint32_t)JARKINS_OSD_H << 16);
        *words += PRECT_WORDS;
        panel_rect_count++;
    }
}

static int build_panel_chain(void) {
    const uint32_t stride = (uint32_t)NODE_WORDS * 4u;
    int node = 0, words = 0;
    uint32_t node_at = packet;
    at = packet + 4;
    quads = 0;
    panel_rect_count = 0;
    panel_upper = 0;
    panel_dropped = 0;
    panel_node_open(1, &words);
    for (int i = 0; i < pelem_count && !panel_dropped; i++) {
        pelem_t *e = &pelem[i];
        if (e->kind == 0) {
            if (words + PRECT_WORDS > PANEL_PRIM_CAP) {
                if (node + 1 >= MAX_NODES) { panel_dropped = 1; break; }
                psx_mod_write_word(node_at, ((uint32_t)words << 24) |
                                             ((node_at + stride) & 0x00FFFFFFu));
                node++;
                node_at = packet + (uint32_t)node * stride;
                at = node_at + 4;
                panel_node_open(0, &words);
            }
            word(0x60000000u | (e->gp0 & 0xFFFFFFu));
            word(xy(e->x, e->y));
            word((uint32_t)e->w | (uint32_t)e->h << 16);
            words += PRECT_WORDS;
            panel_rect_count++;
            continue;
        }
        /* Render the string again for its texels (the tiles carry its box). */
        if (!panel_layout_text(e)) continue;
        for (int k = 0; k < e->tile_count; k++) {
            const ptile_t *t = &ptile[e->first_tile + k];
            if (words + PQUAD_WORDS > PANEL_PRIM_CAP) {
                if (node + 1 >= MAX_NODES) { panel_dropped = 1; break; }
                psx_mod_write_word(node_at, ((uint32_t)words << 24) |
                                             ((node_at + stride) & 0x00FFFFFFu));
                node++;
                node_at = packet + (uint32_t)node * stride;
                at = node_at + 4;
                panel_node_open(0, &words);
            }
            panel_upload_tile(t);
            panel_add_quad(t);
            words += PQUAD_WORDS;
            if (t->cy >= TMST_BAND_Y) panel_upper = 1;
        }
    }
    word(area_e3);
    word(area_e4);
    words += 2;
    psx_mod_write_word(node_at, ((uint32_t)words << 24) | 0x00FFFFFFu);
    return panel_dropped;
}

void jarkins_video_present_scene(void) {
    scene_ready = 0;
    linked = 0;
    want = 0;
    if (!usable) return;
    build_palettes();
    const int built = panel_build_tiles();
    const int placed = built && panel_place_tiles();
    if (!placed) {
        static int told;
        if (!told) {
            told = 1;
            jarkins_log("jarkins: no free cell in the half for %d panel tile(s) - nothing drawn\n",
                        ptile_count);
        }
        retract();
        return;
    }
    const int cx = clut_col * TILE_W, uy = HALF_Y + clut_row;
    for (int r = 0; r < PAL_STYLES; r++)
        (void)psx_mod_gpu_high_vram_upload(cx, uy + r, PAL_COLORS, 1, ppal[r]);
    want = 1;
    if (build_panel_chain()) {
        static int told;
        if (!told) {
            told = 1;
            jarkins_log("jarkins: panel needs more than %d quads in the chain - "
                            "extra tiles not drawn\n", MAX_QUADS * MAX_NODES);
        }
    }
    static int told_t = -1, told_q = -1, told_r = -1, told_u = -1, told_c = -1;
    const int cu = clut_col * 1000 + clut_row;
    if (ptile_count != told_t || quads != told_q || panel_rect_count != told_r ||
        panel_upper != told_u || cu != told_c) {
        told_t = ptile_count; told_q = quads; told_r = panel_rect_count;
        told_u = panel_upper; told_c = cu;
        int x0 = JARKINS_OSD_W, y0 = JARKINS_OSD_H, x1 = -1, y1 = -1;
        for (int i = 0; i < ptile_count; i++) {
            const ptile_t *t = &ptile[i];
            if (t->px < x0) x0 = t->px;
            if (t->py < y0) y0 = t->py;
            if (t->px + t->w - 1 > x1) x1 = t->px + t->w - 1;
            if (t->py + t->h - 1 > y1) y1 = t->py + t->h - 1;
        }
        jarkins_log("jarkins: panel x %d..%d y %d..%d in %d tile(s), %d quad(s), "
                    "%d rect(s) (%s band), palette cell %d,%d\n",
                    x0, x1, y0, y1, ptile_count, quads, panel_rect_count,
                    panel_upper ? "upper" : "lower", clut_col, clut_row);
    }
}

/* --- what the game clips itself to ---------------------------------------- */

/* How many words the GP0 command at `i` takes, read the way the GPU reads it:
 * the same walk TMST's overlay does over the frame's own lists
 * (tmst_overlay.c: command_words), so the two add-ons agree on where a command
 * ends - a polyline runs to its terminator, an image transfer to its size. */
static int command_words(uint32_t node, unsigned i, unsigned n) {
    const uint32_t w = psx_mod_read_word(node + 4 + i * 4);
    const unsigned op = w >> 24;
    if (op >= 0x20 && op < 0x40) {                      /* polygons */
        const unsigned verts = (op & 8) ? 4u : 3u, tex = (op & 4) ? 1u : 0u;
        const unsigned shaded = (op & 0x10) ? 1u : 0u;
        return (int)(1u + verts * (1u + tex) + shaded * (verts - 1u));
    }
    if (op >= 0x40 && op < 0x60) {                      /* lines */
        const unsigned shaded = (op & 0x10) ? 1u : 0u;
        if (!(op & 8)) return 3 + (int)shaded;
        unsigned k = i + 1;                             /* polyline: to its terminator */
        while (k < n && (psx_mod_read_word(node + 4 + k * 4) & 0xF000F000u) != 0x50005000u) k++;
        return (int)(k - i + 1);
    }
    if (op >= 0x60 && op < 0x80)                        /* rectangles */
        return 2 + ((op & 4) ? 1 : 0) + (((op & 0x18) == 0) ? 1 : 0);
    if (op >= 0x80 && op < 0xA0) return 4;              /* VRAM to VRAM copy */
    if (op >= 0xA0 && op < 0xC0) {                      /* CPU to VRAM */
        const uint32_t size = i + 2 < n ? psx_mod_read_word(node + 4 + (i + 2) * 4) : 0;
        return 3 + (int)((((size & 0xFFFFu) * (size >> 16)) + 1u) / 2u);
    }
    if (op >= 0xC0 && op < 0xE0) return 3;              /* CPU to VRAM, V0 */
    if (op == 0x02) return 3;                           /* fill */
    return 1;                                           /* the E commands, NOP */
}

/* Reads the drawing area out of one node of the game's own list: every E3/E4 it
 * sets is kept, so the last one in the list - the area the frame is drawn
 * inside - is what our quads widen and give back. */
static void note_area(uint32_t node) {
    const unsigned n = psx_mod_read_word(node) >> 24;
    for (unsigned i = 0; i < n;) {
        const uint32_t w = psx_mod_read_word(node + 4 + i * 4);
        if ((w >> 24) == 0xE3u) area_e3 = w;
        else if ((w >> 24) == 0xE4u) area_e4 = w;
        const int len = command_words(node, i, n);
        if (len <= 0) break;
        i += (unsigned)len;
    }
}

/* The runtime is about to walk this frame's ordering table. Its main list is
 * the long one (the set-up lists the GPU is given are short); our chain goes at
 * the end of it, so it is drawn with, and over, the game's own primitives. */
/* Two add-ons cannot both define __wrap_gpu_ws_prepass_linked_list, and TMST's
 * overlay wraps the same routine: with both folders in, the link failed on the
 * duplicate and the Expanded dropped both add-ons. addon.cmake hands the holder
 * of the wrapper to us under a name of ours and says which case this build is:
 *
 *   JARKINS_PREPASS_CHAINED  another add-on wraps it (TMST); its wrapper is
 *                            compiled as jarkins_next_prepass, called below
 *   JARKINS_PREPASS_BRIDGED  nobody does: our wrapper is the game's own, and
 *                            __real_ is the routine to call on
 *   JARKINS_CHAINS_TMST      the older route, kept for macOS and 1.5.0
 *
 * On its own the add-on needs neither TMST nor its source. */
#if defined(JARKINS_CHAINS_TMST)
extern void jarkins_tmst_prepass(uint32_t start_addr);
#define JARKINS_NEXT_PREPASS jarkins_tmst_prepass
#elif defined(JARKINS_PREPASS_CHAINED)
extern void jarkins_next_prepass(uint32_t start_addr);
#define JARKINS_NEXT_PREPASS jarkins_next_prepass
#else
extern void __real_gpu_ws_prepass_linked_list(uint32_t start_addr);
#define JARKINS_NEXT_PREPASS __real_gpu_ws_prepass_linked_list
#endif
/* --- the paused stage after the Options screen closes ---------------------
 *
 * A paused Tekken 3 match keeps its stage in the framebuffer: the frame's
 * list still brings the whole frozen 3D scene, under a drawing area clipped
 * to the strip behind the HUD and the pause box (an E3/E4 pair, the second
 * node of the list: x 0..367, y 20..181). Rows below 182 are not drawn again
 * for as long as the pause lasts, so the pause sits on the pixels the game
 * left there.
 *
 * The Options screen covers the whole screen. When it closes in a paused
 * match, those rows would still show it. The add-on has nowhere to keep
 * 368 x 298 pixels (the free cells of the upper half are far too few for a
 * full copy), but it can let the game repaint itself: for the one frame
 * after the close, the clip node is widened to the whole screen, and the
 * game's own words go back at the next list. The frozen scene is drawn over
 * our picture, and the paused frame's usual clip is in place again. */
enum { PAUSED_WORD = 0x80095494u };
static uint32_t clip_addr, clip_o0, clip_o1;
static int clip_on, clip_frames, want_before;

/* Gives the game's own clip words back (the list after the one we widened). */
static void clip_give_back(void) {
    if (!clip_on) return;
    psx_mod_write_word(0x80000000u | clip_addr, clip_o0);
    psx_mod_write_word(0x80000000u | (clip_addr + 4u), clip_o1);
    clip_on = 0;
}

void __wrap_gpu_ws_prepass_linked_list(uint32_t start_addr) {
    if (usable && psx_mod_game_started()) {
        uint32_t walk = start_addr & 0x00FFFFFFu, last = 0, node = 0;
        const uint32_t mine = packet & 0x00FFFFFFu;
        int n = 0, found = 0;
        clip_give_back();
        if (psx_mod_read_word(PAUSED_WORD) == 0)
            clip_frames = 0;
        else if (want_before && !want)
            clip_frames = 2;   /* the two lists each frame is walked in */
        want_before = want;
        while (walk != 0x00FFFFFFu && n < 8192) {
            /* Practice, its menus and the paused frame do not rebuild every
             * list each frame, so the chain spliced into one last frame can
             * still be there. Splicing it in again at the new tail would point
             * the chain's last node at its own first: the DMA walk then never
             * ends, and the game either drops frames until the watchdog fires
             * or lands on its error path (which halts at PC 0). If it is
             * already in this list, leave it; when nothing is to be shown, cut
             * it out of the list after the node that leads into it. */
            if (walk == mine) { found = 1; break; }
            node = 0x80000000u | walk;
            /* What the game clips itself to, before our chain is walked: our
             * quads widen it and give it back (note_area, build_chain). */
            note_area(node);
            if (clip_frames > 0 && !clip_on && n < 8 &&
                psx_mod_read_word(PAUSED_WORD) != 0) {
                const uint32_t h = psx_mod_read_word(node);
                if ((h >> 24) == 2u) {
                    const uint32_t c0 = psx_mod_read_word(node + 4u);
                    const uint32_t c1 = psx_mod_read_word(node + 8u);
                    if ((c0 >> 24) == 0xE3u && (c1 >> 24) == 0xE4u &&
                        ((c1 >> 10) & 0x3FFu) <= 240u) {
                        clip_addr = walk;
                        clip_o0 = c0;
                        clip_o1 = c1;
                        psx_mod_write_word(node + 4u, 0xE3000000u);
                        psx_mod_write_word(node + 8u,
                                           0xE4000000u | (479u << 10) | 367u);
                        clip_on = 1;
                        if (clip_frames == 2)
                            jarkins_log("jarkins: paused stage repainted after close\n");
                        clip_frames--;
                    }
                }
            }
            last = walk;
            walk = psx_mod_read_word(node) & 0x00FFFFFFu;
            n++;
        }
        if (found && !want) {
            const uint32_t after = psx_mod_read_word(0x80000000u | mine) & 0x00FFFFFFu;
            if (last) {
                const uint32_t tag = psx_mod_read_word(0x80000000u | last);
                psx_mod_write_word(0x80000000u | last, (tag & 0xFF000000u) | after);
            }
            psx_mod_write_word(packet, 0x00FFFFFFu);
            linked = 0;
        } else if (found) {
            linked = 1;
        }
        /* A list we walked to its end, long enough to be the frame's own. */
        if (want && !linked && last && n >= 64 && walk == 0x00FFFFFFu) {
            const uint32_t tag = psx_mod_read_word(0x80000000u | last);
            psx_mod_write_word(0x80000000u | last,
                               (tag & 0xFF000000u) | mine);
            linked = 1;
        }
    }
    jarkins_video_in_prepass = 1;
    JARKINS_NEXT_PREPASS(start_addr);
    jarkins_video_in_prepass = 0;
}
