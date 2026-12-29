/*
 * Jarkins Lab: the Input Display.
 *
 * What it does
 *   Once a frame it reads the pad the player is using and remembers every new
 *   input: a press of an attack button (a button that was up last frame and is
 *   down now), or a change to another held direction (no direction to one, or
 *   one direction to another). Each entry is the direction and every attack
 *   button held on that frame. A release, a hold and a return to no direction
 *   add nothing. In Practice it draws those inputs as a strip in a corner, in
 *   the move list's own notation: a direction arrow, then the attack buttons
 *   that were held with it (square 1, triangle 2, cross 3, circle 4), oldest
 *   on the left, newest on the right. An input with no button held is the
 *   arrow alone.
 *
 * Where the input comes from
 *   sio_get_pad_buttons_slot(), the runtime's own pad state (sio.h): the same
 *   active-low bits the game reads, after the host keymap and any other mod's
 *   filter. Reading it changes nothing, so this mod never wraps input and
 *   cannot interfere with TMST's filters.
 *
 * Where it shows
 *   Practice only: the fight screen (SCREEN 8) with the game's mode word at
 *   PRACTICE (5) — the same test TMST's pause row makes. Arcade, VS, Team
 *   Battle, Survival, Ball and Force are left alone.
 *
 * How it draws
 *   Into the add-on's shared overlay canvas (jarkins_osd.h), in the game's own
 *   368x480 coordinates, so it can share the screen with the readouts instead
 *   of the two replacing each other's picture. Each frame the canvas is handed
 *   to jarkins_video.c, which uploads its ink as tiles into free cells of the
 *   upper VRAM half (y 512..1023, absent on stock hardware and asked for at
 *   activation) and appends one packet chain of its own to the end of the
 *   frame's main ordering table. The game's own 1024x512 texture space and its
 *   primitives are never touched, and on a frame the strip does not draw its
 *   chain is taken back out, so nothing is left behind on any screen.
 *
 *   The icons are baked from the PNGs in icons/ by tools/import_icons.py into
 *   jarkins_icons.h as 16 x 16 pictures with a transparent background: three
 *   arrow tiles (mirrored to cover all eight directions), the four-disc button
 *   cluster, and one tile per combination of lit discs. Each entry in the strip
 *   is a direction arrow (or a dot for none) followed, when buttons were held
 *   with it, by the cluster with those buttons lit.
 *
 * Debugging
 *   JARKINS_INPUT_LOG=1        every pad change, and every strip on/off with
 *                              the words that decided it, on stderr.
 *   JARKINS_INPUT_ANY_SCREEN=1 draws outside Practice too (checking the
 *                              drawing without playing).
 */
#include "mod_plugins.h"
#include "jarkins_video.h"
#include "jarkins_osd.h"
#include "sio.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PACKAGE "jarkins.lab"
#define FEATURE "input-display"

/* The game's screen and mode words, as TMST reads them (tmst_pause.c). */
#include "jarkins_icons.h"

#define SCREEN        0x800ae204u
#define PHASE         0x800ae224u
#define MODE          0x800afa88u
#define SCREEN_FIGHT  8
#define MODE_PRACTICE 5
/* The fight's own phase: below it the state is still set-up (the loading
 * screen, the way in), which draws for a while after STATE has already read 8.
 * Only a lower bound: within one live match the word has read both 6 and 8, so
 * it cannot tell the match from a menu. That is what PAUSED is for. */
enum { PHASE_FIGHT = 6 };
/* The fight's pause: 0 while the match runs, 1 or 2 for the player who paused.
 * Practice's own panels (1P FREESTYLE and the rest) are that pause, drawn over
 * the match by its overlay - TMST reads the same word for the same reason -
 * so this is what keeps the strip off the menu. */
enum { PAUSED = 0x80095494 };
/* Set every frame by input_vblank: START or SELECT is down, or went down. */
static int panel_key;
/* JARKINS_INPUT_ANY_SCREEN: for checking the drawing itself, the strip is not
 * kept to Practice. The keys still keep it off; the inputs are still its own. */
static int any_screen;
/* Set by START+SELECT, the way out of Practice: keeps the strip off until the
 * match is running again, so the way out and the menus it leads to are clear. */
static int leaving;

/* Pad bits: 1 = released (sio.h's PS1 layout). */
enum {
    PAD_SELECT   = 0x0001,
    PAD_START    = 0x0008,
    PAD_UP       = 0x0010,
    PAD_RIGHT    = 0x0020,
    PAD_DOWN     = 0x0040,
    PAD_LEFT     = 0x0080,
    PAD_TRIANGLE = 0x1000,
    PAD_CIRCLE   = 0x2000,
    PAD_CROSS    = 0x4000,
    PAD_SQUARE   = 0x8000
};

enum { MAX_ENTRIES = 16, DEFAULT_ENTRIES = 8 };

/* A symbol's box, the gap after it, the wider gap between inputs, and the
 * width of an input that holds buttons: the direction arrow (or the no-direction
 * dot) and the button cluster beside it. An input with no button held is its
 * direction arrow alone. */
enum { SYM = 16, SYM_GAP = 2, ENTRY_GAP = 3, ENTRY_W = 2 * (SYM + SYM_GAP) - SYM_GAP };
enum { SCREEN_W = 368, MARGIN = 6, PANEL_PAD = 4 };
/* The strip is one row, and its ink lives in the upper VRAM half, where in
 * Practice the loaded stage and its effects can leave a free run only about
 * 192 pixels wide. The row shows the newest inputs that fit that room - five
 * at 192 - so it never outgrows its place and vanishes. */

/* The strip draws into the add-on's shared overlay canvas (jarkins_osd.h), in
 * the game's own coordinates, so it can share the screen with the readouts
 * instead of the two replacing each other's picture every frame. */

/* GP0 colours: 0x00BBGGRR, the move list's own notation colours. */
#define COLOR(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16))
#define C_NONE   COLOR(0x50, 0x50, 0x58)   /* nothing held */
#define C_PANEL  COLOR(0x00, 0x00, 0x00)   /* the panel behind the strip */

/* Where the strip sits (the "corner" option). */
enum { CORNER_BOTTOM_CENTRE, CORNER_BOTTOM_LEFT, CORNER_BOTTOM_RIGHT, CORNER_TOP_LEFT, CORNER_TOP_RIGHT };

/* --- what the player chose ------------------------------------------------- */

static int option_int(const char *id, int fallback, int lo, int hi) {
    char text[16] = "";
    if (!psx_mod_option_value(PACKAGE, FEATURE, id, text, sizeof text) || !text[0])
        return fallback;
    char *end = NULL;
    const long value = strtol(text, &end, 10);
    if (!end || *end != '\0' || value < lo || value > hi)
        return fallback;
    return (int)value;
}

static int option_corner(void) {
    char text[32] = "";
    if (!psx_mod_option_value(PACKAGE, FEATURE, "corner", text, sizeof text))
        return CORNER_BOTTOM_CENTRE;
    if (strcmp(text, "bottom-left") == 0) return CORNER_BOTTOM_LEFT;
    if (strcmp(text, "bottom-right") == 0) return CORNER_BOTTOM_RIGHT;
    if (strcmp(text, "top-left") == 0) return CORNER_TOP_LEFT;
    if (strcmp(text, "top-right") == 0) return CORNER_TOP_RIGHT;
    return CORNER_BOTTOM_CENTRE;
}

static int logging(void) {
    static int on = -1;
    if (on < 0) {
        const char *env = getenv("JARKINS_INPUT_LOG");
        on = env && *env && *env != '0';
    }
    return on;
}

/* --- state ---------------------------------------------------------------- */

static int armed;                   /* this launch's plan switched it on */
static int entries = DEFAULT_ENTRIES;
static int player = 1;
static int corner = CORNER_BOTTOM_CENTRE;

static uint16_t hist[MAX_ENTRIES];   /* the states, oldest first, newest last */
static int hist_n;
static uint16_t last_pad = 0xFFFF;   /* the pad word read last frame */

static unsigned frame;

/* --- the strip's picture --------------------------------------------------- */

/* The strip is drawn into a picture of its own and handed to the runtime's
 * host overlay, which is composited when the frame is presented. Nothing of it
 * ever enters VRAM, where Practice's menus would freeze it into their
 * background and keep showing it on every screen after. The picture is ARGB
 * (0xAARRGGBB, as host_osd takes it); the colours below are GP0's 0x00BBGGRR. */
static uint32_t cv_argb(uint32_t colour) {
    return 0xFF000000u | ((colour & 0xFFu) << 16) | (colour & 0xFF00u) |
           ((colour >> 16) & 0xFFu);
}

static void cv_put(int x, int y, uint32_t argb) {
    jarkins_osd_put(x, y, argb);
}

/* An opaque filled box. */
static void quad(int x, int y, int w, int h, uint32_t colour) {
    const uint32_t c = cv_argb(colour);
    for (int r = 0; r < h; r++)
        for (int c2 = 0; c2 < w; c2++)
            cv_put(x + c2, y + r, c);
}

/* A box blended half and half with what is already in the picture: the panel
 * the strip sits on, darkening what is under it the way the game's own hint
 * bars do, instead of covering it. */
static void quad_half(int x, int y, int w, int h, uint32_t colour) {
    jarkins_osd_quad_half(x, y, w, h, colour);
}

/* One tile, scaled to SYM x SYM with its nearest pixel, flipped as asked. A
 * zero pixel is see-through, so the panel shows round the arrow's and the
 * lobes' edges. */
static void icon_draw(int x, int y, int id, int flip_h, int flip_v) {
    if (id < 0 || id >= ICON_COUNT)
        return;
    const jarkins_icon *ic = &jarkins_icons[id];
    for (int ry = 0; ry < SYM; ry++) {
        int sy = ry * (int)ic->h / SYM;
        if (flip_v)
            sy = (int)ic->h - 1 - sy;
        for (int rx = 0; rx < SYM; rx++) {
            int sx = rx * (int)ic->w / SYM;
            if (flip_h)
                sx = (int)ic->w - 1 - sx;
            const uint32_t c = ic->px[sy * (int)ic->w + sx];
            if (c)
                cv_put(x + rx, y + ry, 0xFF000000u | c);
        }
    }
}

/* The pad is active low: a clear bit is a pressed button. */
static int held(uint16_t b, uint16_t bit) { return (b & bit) == 0; }

/* The three arrow tiles cover all eight directions: the diagonal points
 * down-left and the others down and left, so each flip turns one into the
 * direction asked for - the diagonal mirrors right (dx > 0) and up
 * (dy < 0), the down arrow only up, the left arrow only right. */
static void draw_arrow(int x, int y, int dx, int dy) {
    if (dx && dy)
        icon_draw(x, y, ICON_ARROW_DIAG, dx > 0, dy < 0);
    else if (dy)
        icon_draw(x, y, ICON_ARROW_DOWN, 0, dy < 0);
    else
        icon_draw(x, y, ICON_ARROW_LEFT, dx > 0, 0);
}

/* The four discs, lit for every button held at once: the cluster underneath,
 * then the tile that is those discs and nothing else. */
static int buttons_mask(uint16_t b) {
    return (held(b, PAD_SQUARE) ? 1 : 0) | (held(b, PAD_TRIANGLE) ? 2 : 0) |
           (held(b, PAD_CROSS) ? 4 : 0) | (held(b, PAD_CIRCLE) ? 8 : 0);
}

/* Did an attack button just go down? The pad is active low, so a press is a
 * bit that was set (released) in the frame before and is clear (held) now.
 * A release is the opposite change and is not a press. */
static int new_press(uint16_t before, uint16_t now) {
    const uint16_t attack = PAD_SQUARE | PAD_TRIANGLE | PAD_CROSS | PAD_CIRCLE;
    return (before & (uint16_t)~now & attack) != 0;
}

/* The direction the pad holds, as a step on each axis: -1, 0 or 1. Opposite
 * bits held together (left and right, or up and down) cancel to 0, so they
 * count as no direction on that axis. */
static void direction_held(uint16_t b, int *dx, int *dy) {
    *dx = (held(b, PAD_LEFT) ? -1 : 0) + (held(b, PAD_RIGHT) ? 1 : 0);
    *dy = (held(b, PAD_UP) ? -1 : 0) + (held(b, PAD_DOWN) ? 1 : 0);
}

/* Did the player start holding a direction, or turn to another one? A
 * release back to no direction is not an input, and neither are opposing
 * bits that cancel out. */
static int new_direction(uint16_t before, uint16_t now) {
    int bx, by, nx, ny;
    direction_held(before, &bx, &by);
    direction_held(now, &nx, &ny);
    return (nx != 0 || ny != 0) && (nx != bx || ny != by);
}

/* An input's width: the direction arrow alone, or with the cluster beside it
 * when it holds a button too. */
static int entry_width(uint16_t b) { return buttons_mask(b) ? ENTRY_W : SYM; }

static void draw_entry(uint16_t b, int x, int y) {
    int dx, dy, cx = x;
    direction_held(b, &dx, &dy);
    if (dx || dy)
        draw_arrow(cx, y, dx, dy);
    else
        quad(cx + SYM / 2 - 1, y + SYM / 2 - 1, 2, 2, C_NONE);   /* nothing held */
    const int mask = buttons_mask(b);
    if (mask) {
        cx += SYM + SYM_GAP;
        icon_draw(cx, y, ICON_CLUSTER, 0, 0);
        icon_draw(cx, y, jarkins_dots_icon[mask], 0, 0);
    }
}


/* Where the strip's row starts, by corner. */
static int strip_y0(void) {
    const int bottom = corner != CORNER_TOP_LEFT && corner != CORNER_TOP_RIGHT;
    return bottom ? 458 - SYM : 24;         /* the game draws rows 20..467 */
}

/* The width of the newest n inputs, panel and its side padding included. */
static int strip_width(int n) {
    int w = (n - 1) * ENTRY_GAP + 2 * PANEL_PAD;
    for (int i = hist_n - n; i < hist_n; i++)
        w += entry_width(hist[i]);
    return w;
}

/* The strip: the newest inputs in one row, left to right, as many as fit the
 * room the upper VRAM half has free. When even the newest one does not fit,
 * nothing is drawn. */
static void build_strip(void) {
    int n = hist_n;
    const int room = jarkins_video_room(SYM + 8, strip_width(n));
    if (room > 0)
        while (n > 0 && strip_width(n) > room)
            n--;
    if (n == 0)
        return;
    const int used = strip_width(n) - 2 * PANEL_PAD;
    const int y0 = strip_y0();
    const int x0 = corner == CORNER_BOTTOM_CENTRE ? (SCREEN_W - used) / 2 :
                   corner == CORNER_BOTTOM_RIGHT || corner == CORNER_TOP_RIGHT ? SCREEN_W - MARGIN - used : MARGIN;
    /* The panel first, so the icons sit on it: black, half see-through, with a
     * little room around them. */
    quad_half(x0 - PANEL_PAD, y0 - 4, used + 2 * PANEL_PAD, SYM + 8, C_PANEL);
    int x = x0;
    for (int i = hist_n - n; i < hist_n; i++) {
        draw_entry(hist[i], x, y0);
        x += entry_width(hist[i]) + ENTRY_GAP;
    }
}

/* --- the frame's ordering table ------------------------------------------- */

/* Ours is drawn when the strip has something to say and the game is in
 * Practice. Anything else leaves the frame exactly as the game built it. */
/* Whether the strip belongs on this screen at all; the inputs are what it has
 * to show. */
static int strip_live(void) {
    if (!psx_mod_game_started())
        return 0;
    if (any_screen)                     /* the words, but not the keys */
        return !panel_key;
    /* Practice only, the match itself, and nothing over it: STATE reads 8 from
     * the loading screen on and Practice's menu does not move it, so the phase
     * keeps out the set-up and the pause word keeps out the menu. The panel's
     * own key is the last of it: see panel_key in input_vblank. */
    return psx_mod_read_half(SCREEN) == SCREEN_FIGHT &&
           psx_mod_read_half(PHASE) >= PHASE_FIGHT &&
           psx_mod_read_word(MODE) == MODE_PRACTICE &&
           !psx_mod_read_word(PAUSED) && !panel_key;
}


/* --- plugins -------------------------------------------------------------- */

static void input_activate(void) {
    /* The upper VRAM half must exist before the renderer starts sampling
     * it, and activation is the only moment before that. */
    (void)jarkins_video_prepare();
    {
        const char *env = getenv("JARKINS_INPUT_ANY_SCREEN");
        any_screen = env && *env && *env != '0';
    }
    entries = option_int("entries", DEFAULT_ENTRIES, 4, MAX_ENTRIES);
    player  = option_int("player", 1, 1, 2);
    corner  = option_corner();
    hist_n  = 0;

    armed = 1;
    fprintf(stderr, "jarkins: input display armed (%d entries, pad %d, corner %d, practice only, "
                    "its own icons, drawn over the presented frame)\n",
            entries, player, corner);
}





static void input_vblank(void) {
    frame++;
    if (!armed)
        return;
    /* Opens this frame's shared canvas: the first overlay feature to reach its
     * vblank presents last frame's picture and clears it for this one's drawing. */
    jarkins_osd_frame(frame);
    const uint16_t now = sio_get_pad_buttons_slot(player - 1);
    /* Keep the previous frame's word on every frame, on screen or not: a press
     * or a new direction is a change from last frame's word, so a hold that
     * began before Practice was live is not recorded. */
    const uint16_t before = last_pad;
    last_pad = now;
    /* Practice's panel freezes the frame it opens on, and the menus after it use
     * that frame as their background: a strip drawn there stays baked into them
     * until a new session draws the background again (the icons sat at the
     * bottom of MODE SELECT, which is what this is for). START or SELECT opens
     * that panel, so the strip is not drawn while either is down, nor on the
     * frame they went down. */
    {
        static uint16_t keys_before;
        const uint16_t keys = PAD_START | PAD_SELECT;
        panel_key = (now & keys) != keys || (keys_before & keys) != keys;
        keys_before = now;
    }
    const int live = strip_live();
    /* START+SELECT is how Practice is left: from that press the strip is off
     * until the match is running again, whatever the menus on the way out say
     * (the one after it reads screen 4, phase 1, mode 5 - still Practice's
     * mode). The inputs go with it. */
    /* Bits are 1 for released, so both held reads as both bits clear. */
    if ((now & (PAD_START | PAD_SELECT)) == 0) {
        leaving = 1;
        hist_n = 0;
    } else if (live) {
        leaving = 0;
    }
    /* Remembered inputs belong to the session the strip is on screen for: when
     * Practice's own words go (a menu, another mode, the way in) they are
     * dropped, so a new session starts clean and nothing of the old one can be
     * drawn. A live match stalls the motion words for a moment at a round
     * change; that hides the strip but keeps its inputs, since the words stay. */
    if (!any_screen &&
        (psx_mod_read_half(SCREEN) != SCREEN_FIGHT ||
         psx_mod_read_word(MODE) != MODE_PRACTICE))
        hist_n = 0;
    /* One entry per new input: a press of an attack button, or a change to
     * another held direction. The entry is the direction and every button held
     * on that frame. A release, a return to no direction, and a hold add
     * nothing. */
    if (live && (new_press(before, now) || new_direction(before, now))) {
        if (hist_n == entries) {          /* the strip is full: oldest out */
            memmove(hist, hist + 1, sizeof hist[0] * (size_t)(entries - 1));
            hist_n--;
        }
        hist[hist_n++] = now;
    }
    const int strip_now = live && !leaving && hist_n > 0;
    /* Rebuilt every frame it belongs on screen, after this frame's input is
     * recorded so a new input is on the strip at once. When it does not belong,
     * nothing is drawn: the shared canvas starts empty every frame, so the
     * strip is gone from the presented picture without anything having to erase
     * it. */
    if (strip_now)
        build_strip();
    /* Where the strip comes and goes, with the words that decide it. A pad
     * change cannot be the trigger: what matters is the frame the gate flips. */
    if (logging()) {
        static int last_strip = -1;
        const int strip = strip_now;
        if (strip != last_strip) {
            last_strip = strip;
            fprintf(stderr, "jarkins: strip %s (frame %u, screen %u phase %u mode %u paused %u leaving %d)\n",
                    strip ? "on" : "off", frame, (unsigned)psx_mod_read_half(SCREEN),
                    (unsigned)psx_mod_read_half(PHASE), (unsigned)psx_mod_read_word(MODE),
                    (unsigned)psx_mod_read_word(PAUSED), leaving);
        }
    }
    /* Every pad change is worth a line for anyone reading the log - against
     * the pad itself, not against the history, which is empty off screen and
     * holds no moment without a button. */
    if (now == before)
        return;
    if (logging())
        fprintf(stderr, "jarkins: input %04x (frame %u, screen %u phase %u mode %u paused %u)\n",
                (unsigned)now, frame, (unsigned)psx_mod_read_half(SCREEN),
                (unsigned)psx_mod_read_half(PHASE), (unsigned)psx_mod_read_word(MODE),
                (unsigned)psx_mod_read_word(PAUSED));
}

PSX_MOD_CONSTRUCTOR(jarkins_register_input) {
    (void)psx_mod_register_activation_plugin("jarkins.input", input_activate);
    (void)psx_mod_register_vblank_plugin("jarkins.input", input_vblank);
}
