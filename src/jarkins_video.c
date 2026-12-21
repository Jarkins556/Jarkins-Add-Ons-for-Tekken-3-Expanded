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
 *     fit wherever scattered free cells remain. It tries one 256-wide window
 *     of the lower band first (clear of TMST's overlay band at y 768..1023),
 *     then free cells anywhere in the lower band, then the upper band. Adjacent
 *     tiles that land in adjacent cells share one quad, so the 27 quads one
 *     node holds still cover every layout the add-on draws.
 */
#include "jarkins_video.h"
#include "jarkins_osd.h"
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
/* The chain is one node: its tag, then nine words a quad, and the two pairs of
 * drawing-area words (E3/E4) that widen the clip for those quads and give the
 * game's own back after them. The tag's word count is one byte, so 4 area words
 * and 9 words a quad leave room for 27 quads. The tile list is longer than the
 * quad list because adjacent cell tiles merge into one quad. */
enum { MAX_QUADS = 27, AREA_WORDS = 4,
       NODE_WORDS = 1 + AREA_WORDS + MAX_QUADS * 9, BUF_BYTES = NODE_WORDS * 4,
       MAX_TILES = 128 };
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

static int box_x, box_y, box_w, box_h;  /* the ink box, in picture coordinates */

/* One tile of the picture: a rectangle of ink (at most TILE_W wide and TILE_H
 * tall) and the free 16 x 64 cell of the upper half it is uploaded to. */
typedef struct {
    int x, y, w, h;                     /* its place in the picture */
    int cx, cy;                         /* its cell in the half */
} tile_t;
static tile_t tiles[MAX_TILES];
static int tile_count;
static int tile_overflow;                /* ink past the tile list's end */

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
 * `h` pixels tall. A picture is cut into 16-wide columns and TILE_H-tall bands,
 * so a column `h` tall takes ceil(h / TILE_H) cells; any free cells in the
 * lower band can hold them. 0 when none fits. */
int jarkins_video_room(int h, int limit) {
    if (!usable || limit <= 0 || h <= 0)
        return 0;
    const int rows = (h + TILE_H - 1) / TILE_H;
    int cells = 0;
    for (int cy = HALF_Y; cy < TMST_BAND_Y; cy += CELL_H)
        for (int cx = 0; cx < 1024; cx += TILE_W)
            if (cell_free(cx, cy)) cells++;
    const int room = (cells / rows) * TILE_W;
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

/* Places every tile in free cells of the band from x0 up to x1, left to right
 * and row to row. Answers 1 when all tiles fit. */
static int place_in_cells(int x0, int x1, int band_y) {
    int got = 0;
    for (int cy = band_y; cy < band_y + 256 && got < tile_count; cy += CELL_H) {
        for (int cx = x0; cx < x1 && got < tile_count; cx += TILE_W) {
            if (!cell_free(cx, cy)) continue;
            tiles[got].cx = cx;
            tiles[got].cy = cy;
            got++;
        }
    }
    return got == tile_count;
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
        if (next->y != run->y || next->h != run->h || next->cy != run->cy) break;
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

/* Finds a cell for every tile: one 256-wide window in the lower band first
 * (clear of TMST's overlay band at y 768..1023), then any free cell in the
 * lower band, then the upper band. A placement whose merged quads fit one
 * node wins; if none does, the lower band's cells are used as a best effort.
 * Answers 0 when the half has no room: nothing is then drawn rather than
 * written over another user's texels. */
static int place_tiles(void) {
    if (tile_count <= 0) return 0;
    for (int x0 = 0; x0 + 256 <= 1024; x0 += 64)
        if (place_in_cells(x0, x0 + 256, HALF_Y) && count_quads() <= MAX_QUADS)
            return 1;
    if (place_in_cells(0, 1024, HALF_Y) && count_quads() <= MAX_QUADS)
        return 1;
    for (int x0 = 0; x0 + 256 <= 1024; x0 += 64)
        if (place_in_cells(x0, x0 + 256, TMST_BAND_Y) && count_quads() <= MAX_QUADS)
            return 2;
    if (place_in_cells(0, 1024, TMST_BAND_Y) && count_quads() <= MAX_QUADS)
        return 2;
    if (place_in_cells(0, 1024, HALF_Y)) return 1;
    place_in_cells(0, 1024, TMST_BAND_Y);
    return 2;
}

/* Uploads one tile into its cell. */
static void upload_tile(const tile_t *t) {
    const int cx = t->cx, cy = t->cy, tw = t->w, th = t->h;
    for (int r = 0; r < th; r++) {
        const uint32_t *src = picture + (size_t)(t->y + r) * (size_t)pic_w + (size_t)t->x;
        for (int i = 0; i < tw; i++) row_texels[i] = texel_of(src[i]);
        if (tw & 1) row_texels[tw] = row_texels[tw - 1];   /* even, as the GPU likes */
        (void)psx_mod_gpu_high_vram_upload(cx, cy + r, tw + (tw & 1), 1, row_texels);
    }
}

/* Lays the quad that draws `tw` x `th` texels at `cx`,`cy` in the half, over
 * the rectangle at `px`,`py` in the game's 368x480 coordinates. The cell's
 * 64-aligned x is its texture page base; U/V are offsets inside that page.
 * A tile is at most 16 wide, so U stays at most 64; a band is at most 60 rows,
 * so V stays at most 252. */
static void add_quad(int px, int py, int tw, int th, int cx, int cy) {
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
    const uint32_t v0 = (uint32_t)(cy - band);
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
 * of tiles, all of them in the one node the tag at `packet` opens. Answers 1
 * when quads beyond the node's limit had to be left out. */
static int build_chain(void) {
    at = packet + 4;                 /* the tag is written once the words are counted */
    quads = 0;
    /* The clip widened to the picture's right edge for our quads: the game's own
     * area for everything else (x0 and both y values are the game's; only x1 is
     * ours). */
    word(area_e3);
    word((area_e4 & ~0x3FFu) | (uint32_t)(JARKINS_OSD_DRAW_W - 1));
    int dropped = 0;
    for (int i = 0; i < tile_count;) {
        int width = 0;
        const int n = run_length(i, &width);
        if (quads >= MAX_QUADS) {
            dropped = 1;
            break;
        }
        for (int k = i; k < i + n; k++)
            upload_tile(&tiles[k]);
        const tile_t *run = &tiles[i];
        add_quad(run->x, run->y, width, run->h, run->cx, run->cy);
        i += n;
    }
    /* ... and the game's own area back, so whatever is walked next - the frame's
     * other lists, the next frame's - is clipped exactly as the game asked. */
    word(area_e3);
    word(area_e4);
    /* The tag's top byte is the number of words that follow it (the tag itself
     * is not counted - the DMA reads it that way), the rest is the list's own
     * terminator: nothing is chained after this picture. */
    psx_mod_write_word(packet, ((uint32_t)(quads * 9 + AREA_WORDS)) << 24 | 0x00FFFFFFu);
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
            jarkins_log("jarkins: canvas needs more than %d quads in one node - "
                            "extra tiles not drawn\n", MAX_QUADS);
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
void __wrap_gpu_ws_prepass_linked_list(uint32_t start_addr) {
    if (want && usable && !linked) {
        uint32_t walk = start_addr & 0x00FFFFFFu, last = 0, node = 0;
        const uint32_t mine = packet & 0x00FFFFFFu;
        int n = 0, already = 0;
        while (walk != 0x00FFFFFFu && n < 8192) {
            /* Practice and its menus do not rebuild every list each frame, so
             * the chain spliced into one last frame can still be there. Splicing
             * it in again at the new tail would point the chain's last node at
             * its own first: the DMA walk then never ends, and the game either
             * drops frames until the watchdog fires or lands on its error path
             * (which halts at PC 0). If it is already in this list, leave it. */
            if (walk == mine) { already = 1; break; }
            node = 0x80000000u | walk;
            /* What the game clips itself to, before our chain is walked: our
             * quads widen it and give it back (note_area, build_chain). */
            note_area(node);
            last = walk;
            walk = psx_mod_read_word(node) & 0x00FFFFFFu;
            n++;
        }
        if (already) {
            static int told;
            linked = 1;
            if (!told) {
                told = 1;
                jarkins_log( "jarkins: strip still in this list - not spliced again\n");
            }
        }
        /* A list we walked to its end, long enough to be the frame's own. */
        else if (last && n >= 64 && walk == 0x00FFFFFFu) {
            const uint32_t tag = psx_mod_read_word(0x80000000u | last);
            psx_mod_write_word(0x80000000u | last,
                               (tag & 0xFF000000u) | mine);
            linked = 1;
        }
    }
    JARKINS_NEXT_PREPASS(start_addr);
}
