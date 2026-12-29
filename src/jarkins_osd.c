/* Jarkins Lab: the shared overlay canvas (jarkins_osd.h). */
#include "jarkins_osd.h"
#include "jarkins_video.h"
#include "jarkins_ui_font.h"

#include <string.h>

static uint32_t cv[JARKINS_OSD_W * JARKINS_OSD_H];
static unsigned cur_frame;          /* the frame the canvas is being built for */
static int have_frame;              /* cur_frame holds a frame number */
static int dirty;                   /* something drew into the canvas */
/* The box the canvas drew in, so the picture path uploads only what it
 * needs (an empty box is a frame with nothing to show). */
static int ink_x0 = JARKINS_OSD_W, ink_y0 = JARKINS_OSD_H, ink_x1 = -1, ink_y1 = -1;
static int blend;                   /* the fill about to be made blends */

/* GP0 colour (0x00BBGGRR) to the ARGB the host overlay takes (0xAARRGGBB). */
static uint32_t argb_of(uint32_t gp0) {
    return 0xFF000000u | ((gp0 & 0xFFu) << 16) | (gp0 & 0xFF00u) |
           ((gp0 >> 16) & 0xFFu);
}

void jarkins_osd_frame(unsigned frame_no) {
    /* Only a *newer* number opens a frame. Features number the vblank
     * themselves, and if one is a frame behind it must neither open the frame
     * again (presenting the canvas mid-frame) nor present an empty picture over
     * one another feature has just drawn: it just draws into the frame that is
     * already open. */
    if (have_frame && frame_no <= cur_frame)
        return;
    /* Present last frame's picture. The host overlay keeps a picture until it is
     * replaced or cleared, so a frame in which nothing drew has to take the last
     * picture away: that is how a feature whose gate has closed disappears
     * instead of staying on screen for the rest of the session. */
    if (jarkins_video_scene_ready())
        jarkins_video_present_scene();
    else
        jarkins_video_show(dirty ? cv : NULL, JARKINS_OSD_W, JARKINS_OSD_H,
                           ink_x0, ink_y0, ink_x1, ink_y1);
    memset(cv, 0, sizeof cv);
    blend = 0;
    dirty = 0;
    ink_x0 = JARKINS_OSD_W; ink_y0 = JARKINS_OSD_H; ink_x1 = -1; ink_y1 = -1;
    cur_frame = frame_no;
    have_frame = 1;
}

void jarkins_osd_put(int x, int y, uint32_t argb) {
    if (x < 0 || y < 0 || x >= JARKINS_OSD_W || y >= JARKINS_OSD_H)
        return;
    uint32_t *d = &cv[y * JARKINS_OSD_W + x];
    dirty = 1;
    if (x < ink_x0) ink_x0 = x;
    if (y < ink_y0) ink_y0 = y;
    if (x > ink_x1) ink_x1 = x;
    if (y > ink_y1) ink_y1 = y;
    if (!blend) {
        *d = argb;
        return;
    }
    const unsigned sa = (argb >> 24) & 0xFFu, ia = 255u - sa;
    const unsigned sr = (argb >> 16) & 0xFFu, sg = (argb >> 8) & 0xFFu, sb = argb & 0xFFu;
    const unsigned dr = (*d >> 16) & 0xFFu, dg = (*d >> 8) & 0xFFu, db = *d & 0xFFu;
    const unsigned da = (*d >> 24) & 0xFFu;
    const unsigned a = sa + da * ia / 255u;
    *d = (a << 24) | (((sr * sa + dr * ia) / 255u) << 16) |
         (((sg * sa + dg * ia) / 255u) << 8) | ((sb * sa + db * ia) / 255u);
}

void jarkins_osd_quad_half(int x, int y, int w, int h, uint32_t gp0) {
    const uint32_t c = (0x80u << 24) | (argb_of(gp0) & 0x00FFFFFFu);
    blend = 1;
    for (int r = 0; r < h; r++)
        for (int i = 0; i < w; i++)
            jarkins_osd_put(x + i, y + r, c);
    blend = 0;
}

/* --- the game's own HUD font ----------------------------------------------
 * The readouts are set in the font the game itself draws its HUD in - the
 * glyphs behind the STAGE line and its timer: the 4bpp sheet the text routine at
 * 0x8004ce74 draws from (glyph u/v table at 0x80021b98, texture page 13), ten
 * texels wide and sixteen tall, one cell per character.
 *
 * Every texel below is the game's own: each row is one scanline of a cell, four
 * bits a texel, the leftmost texel in the highest nibble, and the nibble is the
 * sheet's palette index at that spot. Nothing is redrawn or thinned. The sheet
 * draws every stroke in two parts - the bright edge (index 8 and up), which is
 * the glyph's outline, and the fill and line under it (1 to 7), which is the
 * body. The game sets the edge in one colour and the body in another; the
 * readouts set the edge in black - or in grey under the black body, which would
 * otherwise have no edge at all - and the body in the colour the setting names.
 * Index 0 is the empty space around the stroke. The 0, the 4, the 6, the 8
 * and the 9 draw their counters as outline-black texels - the O draws from the
 * 0's cell, so it gets the same - so each counter stays black in every colour.
 *
 * The 0 and the O draw from one cell, as the game draws them. The sheet's '
 * +' cell sits crooked - its outline is two texels thick on one side of the
 * upright and one on the other - so the '+' below is built from the hyphen's
 * stroke instead: a whole cross of body, two texels thick and equal arms, with
 * one texel of outline all round it, so the outline never crosses the body.
 * Only the glyphs the overlays draw: the digits, the letters of "COMBO" and
 * "DAMAGE", '+' between a string's hits, and space. Anything else draws as
 * a blank. */

/* Ten texels of cell per glyph, the width the game draws a character in. */
enum { GLYPH_W = 10, GLYPH_H = 16, GLYPH_GAP = 2 };

static const uint64_t G_0[16] = {
    0x00BBBBBB00ULL, 0x0B72124A00ULL, 0xB1211117B0ULL, 0xB612B514A0ULL, 0xB41BBB12A0ULL, 0xB41BBB12A0ULL, 0xB31BBB12A0ULL, 0xB31BBB12A0ULL, 0xA21BBB13B0ULL, 0xA21BBB13B0ULL, 0xA21BBB14B0ULL, 0xA21BBB14B0ULL, 0xB415B216B0ULL, 0xB7111121B0ULL, 0x0942127B00ULL, 0x00BBBBB000ULL
};
static const uint64_t G_1[16] = {
    0x0000BB0000ULL, 0x000A23B000ULL, 0x00B113B000ULL, 0x0B3113B000ULL, 0xB51114B000ULL, 0xB51114B000ULL, 0xBBB514B000ULL, 0x00B514B000ULL, 0x00B415B000ULL, 0x00B315B000ULL, 0x00B315B000ULL, 0x00B215B000ULL, 0x00B215B000ULL, 0x00B215B000ULL, 0x00B215B000ULL, 0x000BBB0000ULL
};
static const uint64_t G_2[16] = {
    0x0BBBBBBB00ULL, 0xB811113AB0ULL, 0xB5111115B0ULL, 0x0BBB9313A0ULL, 0x0000B512A0ULL, 0x0000B512A0ULL, 0x0000B412A0ULL, 0x00BA4115B0ULL, 0x0B721139B0ULL, 0xB93112AB00ULL, 0xB6112AB000ULL, 0xA3118B0000ULL, 0xA2129BBB00ULL, 0x9111111190ULL, 0x91111112A0ULL, 0xBBBBBBBBB0ULL
};
static const uint64_t G_3[16] = {
    0x0BBBBBBB00ULL, 0xB8111139B0ULL, 0xB5111113A0ULL, 0xBBBB931190ULL, 0x0000B71190ULL, 0x0000B71190ULL, 0x00BBB41190ULL, 0x0B511113A0ULL, 0x0B311129B0ULL, 0x00BBB413A0ULL, 0x0000B71190ULL, 0x0000B71190ULL, 0x0BBB931190ULL, 0xA2111113A0ULL, 0x91111139B0ULL, 0xBBBBBBBB00ULL
};
static const uint64_t G_4[16] = {
    0x00000BBBB0ULL, 0x0000B613B0ULL, 0x00009213B0ULL, 0x000B5114B0ULL, 0x00091114B0ULL, 0x00B41214B0ULL, 0x0BA12B14B0ULL, 0x0B31BB15B0ULL, 0xB9118B15B0ULL, 0xB51BBB15BBULL, 0xA31111111BULL, 0xB41111111BULL, 0xBBBBB121BBULL, 0x0000B121B0ULL, 0x0000B131B0ULL, 0x0000BBBB00ULL
};
static const uint64_t G_5[16] = {
    0x0BBBBBBBB0ULL, 0xB511111190ULL, 0xB511111190ULL, 0xB4129BBBB0ULL, 0xB412A00000ULL, 0xA313B00000ULL, 0xA313BBBB00ULL, 0xA311113AB0ULL, 0xA3111115B0ULL, 0xBBBBA313B0ULL, 0x00009212B0ULL, 0x00009214B0ULL, 0xBBBA5215B0ULL, 0x91111129B0ULL, 0x9111127B00ULL, 0xBBBBBBB000ULL
};
static const uint64_t G_6[16] = {
    0x00BBBBBB00ULL, 0x0A721111A0ULL, 0x08111111A0ULL, 0xB4129BBB00ULL, 0xB413A00000ULL, 0xA213A00000ULL, 0xA214BBBA00ULL, 0xA211111800ULL, 0xA2111112B0ULL, 0xA214B512B0ULL, 0xA21BBB12B0ULL, 0xA21BBB12B0ULL, 0xA314B413B0ULL, 0xA4111116A0ULL, 0x0821113900ULL, 0x00BBBBA000ULL
};
static const uint64_t G_7[16] = {
    0xBBBBBBBBBBULL, 0x921111111BULL, 0x811111111BULL, 0xBBBBB4111BULL, 0x0000B4111BULL, 0x000B9215B0ULL, 0x000A3117B0ULL, 0x00B9114B00ULL, 0x00B5117B00ULL, 0x00B313B000ULL, 0x0B7115B000ULL, 0x0B4119B000ULL, 0xB9213AB000ULL, 0xB7117B0000ULL, 0xB5129B0000ULL, 0x0BBBB00000ULL
};
static const uint64_t G_8[16] = {
    0x00BBBBB000ULL, 0x0B31113900ULL, 0xB3111113B0ULL, 0xA114B411A0ULL, 0xA11BBB11A0ULL, 0x911BBB11A0ULL, 0xA314B411A0ULL, 0x0B21111900ULL, 0x0B11112900ULL, 0x9114B413A0ULL, 0x911BBB1190ULL, 0x911BBB1190ULL, 0x9114B41190ULL, 0xA3111113B0ULL, 0x0B11111900ULL, 0x00BBBBB000ULL
};
static const uint64_t G_9[16] = {
    0x00BBBBB000ULL, 0x0931113900ULL, 0xB3111116B0ULL, 0xA214B414A0ULL, 0xA21BBB12A0ULL, 0xA21BBB12A0ULL, 0xA215B412A0ULL, 0xA4111112A0ULL, 0x08111113A0ULL, 0x00BBB413A0ULL, 0x0000A314B0ULL, 0x0000A314B0ULL, 0x0BBB8116B0ULL, 0x9211111800ULL, 0x9111115A00ULL, 0x0BBBBBB000ULL
};
static const uint64_t G_M[16] = {
    0xBBBBBBBBB0ULL, 0xA313BB3190ULL, 0xA313B91190ULL, 0xA312971190ULL, 0xA211751190ULL, 0x9111531190ULL, 0x9111221190ULL, 0x9111112190ULL, 0x9121112190ULL, 0x9122112190ULL, 0x91241431A0ULL, 0x91241411A0ULL, 0x91381821A0ULL, 0x91381922A0ULL, 0x91384A13A0ULL, 0xBBBBBBBBB0ULL
};
static const uint64_t G_C[16] = {
    0x00BBBBBBB0ULL, 0x0B72111190ULL, 0xB921111190ULL, 0xB5114ABBB0ULL, 0xB4117B0000ULL, 0xB4118B0000ULL, 0xB3129B0000ULL, 0xB3129B0000ULL, 0xA2129B0000ULL, 0xA2129B0000ULL, 0xA2129B0000ULL, 0xA2129B0000ULL, 0xA2117BBBB0ULL, 0xB711111190ULL, 0xB941111290ULL, 0x0BBBBBBBB0ULL
};
static const uint64_t G_B[16] = {
    0x0BBBBBBB00ULL, 0xB8111139B0ULL, 0xB7111113A0ULL, 0xB7117A1190ULL, 0xB4117B1190ULL, 0xB4129B1190ULL, 0xB412A51190ULL, 0xA3111113B0ULL, 0xA311112900ULL, 0xA3129913B0ULL, 0xA3129B11A0ULL, 0xA213BA11A0ULL, 0xA213B411A0ULL, 0xA2111113A0ULL, 0xA2111139B0ULL, 0xBBBBBBBB00ULL
};
static const uint64_t G_A[16] = {
    0x000BBBBB00ULL, 0x00B7117B00ULL, 0x00B4113B00ULL, 0x00B2112AB0ULL, 0x0B911129B0ULL, 0x0B511129B0ULL, 0x0B213217B0ULL, 0xB9219317B0ULL, 0xB712A314B0ULL, 0xB315B314B0ULL, 0xA2111113B0ULL, 0x91111113B0ULL, 0xB115B411B0ULL, 0xB11AB511B0ULL, 0xB12AB511B0ULL, 0xBBBBBBBBB0ULL
};
static const uint64_t G_D[16] = {
    0x0BBBBBBB00ULL, 0xB711114AB0ULL, 0xB7111113A0ULL, 0xB711681190ULL, 0xB4117B1190ULL, 0xB4129B1190ULL, 0xB4129B1190ULL, 0xA3129B1190ULL, 0xA3129B1190ULL, 0xA3129B1190ULL, 0xA313BA1190ULL, 0xA113B711A0ULL, 0xA113B413B0ULL, 0xA2111117B0ULL, 0xA211127B00ULL, 0xBBBBBBB000ULL
};
static const uint64_t G_E[16] = {
    0x0BBBBBBBB0ULL, 0xB711111190ULL, 0xB7111113A0ULL, 0xB7117BBBB0ULL, 0xB4117B0000ULL, 0xB412900000ULL, 0xB4129BBB00ULL, 0xB3111115B0ULL, 0xB311113800ULL, 0xB3129BBB00ULL, 0xB312900000ULL, 0xA213A00000ULL, 0x9213ABBB00ULL, 0x92111115B0ULL, 0x91111118B0ULL, 0xBBBBBBBB00ULL
};
static const uint64_t G_G[16] = {
    0x00BBBBBBB0ULL, 0x0B72111190ULL, 0xB921111290ULL, 0xB5114ABB00ULL, 0xB4117B0000ULL, 0xB4118B0000ULL, 0xA3129B0000ULL, 0xA3129BBBB0ULL, 0xA2129B4190ULL, 0xA212AB1190ULL, 0xA212AB1190ULL, 0xA212AB1190ULL, 0xA3117512A0ULL, 0xB7111114B0ULL, 0xB9411139B0ULL, 0x0BBBBBBB00ULL
};
static const uint64_t G_PLUS[16] = {
    0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x000BBBB000ULL, 0x000B11B000ULL, 0x0BBB11BBB0ULL, 0x0B111111B0ULL, 0x0B111111B0ULL, 0x0BBB11BBB0ULL, 0x000B11B000ULL, 0x000BBBB000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL
};
static const uint64_t G_BLANK[16] = {
    0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL, 0x0000000000ULL
};

static const uint64_t *glyph(char c) {
    switch (c) {
    case '0': case 'O': return G_0;
    case '1': return G_1;   case '2': return G_2;   case '3': return G_3;
    case '4': return G_4;   case '5': return G_5;   case '6': return G_6;
    case '7': return G_7;   case '8': return G_8;   case '9': return G_9;
    case 'M': return G_M;   case 'C': return G_C;   case 'B': return G_B;
    case 'A': return G_A;   case 'D': return G_D;   case 'E': return G_E;
    case 'G': return G_G;   case '+': return G_PLUS;
    default: return G_BLANK;
    }
}

/* The sheet's palette index at one texel: 0 when the cell is empty there. */
static unsigned glyph_texel(const uint64_t *rows, int r, int i) {
    return (unsigned)((rows[r] >> (4 * (GLYPH_W - 1 - i))) & 0xFu);
}

/* The columns a glyph actually draws in: answers 0 for a blank one. */
static int glyph_ink_span(char c, int *first, int *last) {
    const uint64_t *rows = glyph(c);
    int lo = GLYPH_W, hi = -1;
    for (int r = 0; r < GLYPH_H; r++)
        for (int i = 0; i < GLYPH_W; i++)
            if (glyph_texel(rows, r, i)) {
                if (i < lo) lo = i;
                if (i > hi) hi = i;
            }
    *first = lo;
    *last = hi;
    return hi >= 0;
}

void jarkins_osd_text_ink_edges(const char *text, int scale, int *lead, int *trail) {
    if (scale < 1)
        scale = 1;
    const int adv = GLYPH_W + GLYPH_GAP;
    const int n = (int)strlen(text);
    int first_i = -1, first_col = 0, last_i = -1, last_col = 0;
    for (int i = 0; i < n; i++) {
        int lo, hi;
        if (!glyph_ink_span(text[i], &lo, &hi))
            continue;
        if (first_i < 0) {
            first_i = i;
            first_col = lo;
        }
        last_i = i;
        last_col = hi;
    }
    const int blank = first_i < 0;      /* nothing draws: treat as no bearing */
    if (lead)
        *lead = blank ? 0 : (first_i * adv + first_col) * scale;
    if (trail)
        *trail = blank ? 0 : ((n - 1 - last_i) * adv + (GLYPH_W - 1 - last_col)) * scale;
}

int jarkins_osd_text_width(const char *text, int scale) {
    int n = 0;
    while (text[n])
        n++;
    return n ? n * (GLYPH_W + GLYPH_GAP) * scale - GLYPH_GAP * scale : 0;
}

/* The outline: black, or grey under a body dark enough to have no edge of its
 * own (the pack's black), so the letter reads as a letter and not as a hole. */
static uint32_t glyph_outline(uint32_t body) {
    const unsigned lum = (((body >> 16) & 0xFFu) * 77u + ((body >> 8) & 0xFFu) * 151u
                          + (body & 0xFFu) * 28u) / 256u;
    return lum < 48u ? 0xFF808080u : 0xFF000000u;
}

/* One glyph, the way the game draws its own lettering: the sheet's edge band
 * (palette index 8 and up) is the glyph's outline and takes the outline colour; the
 * rest of the stroke (indices 1 to 7) is the readout's colour, flat. Index 0 is a
 * hole, so the stage shows through a counter the cell leaves open. */
static void glyph_put(const uint64_t *rows, int x, int y, int scale,
                      uint32_t body) {
    const uint32_t outline = glyph_outline(body);
    for (int r = 0; r < GLYPH_H; r++)
        for (int i = 0; i < GLYPH_W; i++) {
            const unsigned t = glyph_texel(rows, r, i);
            if (!t)
                continue;
            const uint32_t col = t >= 8 ? outline : body;
            for (int sy = 0; sy < scale; sy++)
                for (int sx = 0; sx < scale; sx++)
                    jarkins_osd_put(x + i * scale + sx, y + r * scale + sy, col);
        }
}

void jarkins_osd_text(int x, int y, const char *text, uint32_t gp0, int scale) {
    if (scale < 1)
        scale = 1;
    const uint32_t body = argb_of(gp0);
    int cx = x;
    for (const char *p = text; *p; p++) {
        glyph_put(glyph(*p), cx, y, scale, body);
        cx += (GLYPH_W + GLYPH_GAP) * scale;
    }
}

/* --- the native-style menu faces ------------------------------------------ */

static const unsigned glyph_at(unsigned ch) {
    if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
    if (ch < 32 || ch > 126) ch = '?';
    return ch - 32;
}

static const JarkinsUiFace *ui_face(int font) {
    if (font < JARKINS_FONT_MENU || font > JARKINS_FONT_SMALL)
        font = JARKINS_FONT_MENU;
    return &JARKINS_UI_FACES[font];
}

int jarkins_osd_font_width(const char *text, int font, int scale) {
    if (scale < 1)
        scale = 1;
    const JarkinsUiFace *f = ui_face(font);
    int w = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        w += f->advance[glyph_at(*p)] * scale;
    return w;
}

/* Mix two GP0 colours; t and n are small row counts. */
static uint32_t mix_gp0(uint32_t a, uint32_t b, int t, int n) {
    if (n <= 0) return a;
    const uint32_t r = ((a & 0xFFu) * (uint32_t)(n - t) + (b & 0xFFu) * (uint32_t)t) / (uint32_t)n;
    const uint32_t g = (((a >> 8) & 0xFFu) * (uint32_t)(n - t) + ((b >> 8) & 0xFFu) * (uint32_t)t) / (uint32_t)n;
    const uint32_t bl = (((a >> 16) & 0xFFu) * (uint32_t)(n - t) + ((b >> 16) & 0xFFu) * (uint32_t)t) / (uint32_t)n;
    return r | (g << 8) | (bl << 16);
}

static void ui_block(int x, int y, int size, uint32_t argb) {
    for (int dy = 0; dy < size; dy++)
        for (int dx = 0; dx < size; dx++)
            jarkins_osd_put(x + dx, y + dy, argb);
}

/* The glyphs of the whole string are drawn in three passes - shadow, edge,
 * then fill - so a later letter's edge never cuts into an earlier one's fill
 * where the italic tops meet. */
void jarkins_osd_font_text(int x, int y, const char *text, int font, int scale,
                           uint32_t top_gp0, uint32_t bottom_gp0,
                           uint32_t outline_gp0, uint32_t shadow_gp0) {
    if (scale < 1)
        scale = 1;
    const JarkinsUiFace *f = ui_face(font);
    const int edge = scale <= 2 ? 1 : scale / 2;
    const int shadow_off = edge;
    const uint32_t shadow = argb_of(shadow_gp0);
    const uint32_t outline = argb_of(outline_gp0);
    const uint32_t *rows = f->rows;
    const int h = f->height, cw = f->width;

    for (int pass = 0; pass < 3; pass++) {
        int cx = x;
        for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
            const unsigned gi = glyph_at(*p);
            for (int r = 0; r < h; r++) {
                const uint32_t bits = rows[(size_t)gi * (size_t)h + (size_t)r];
                if (!bits)
                    continue;
                const uint32_t fill = argb_of(mix_gp0(top_gp0, bottom_gp0, r, h - 1));
                for (int c = 0; c < cw; c++) {
                    if (!(bits & (1u << c)))
                        continue;
                    const int bx = cx + c * scale;
                    const int by = y + r * scale;
                    if (pass == 0) {
                        ui_block(bx + shadow_off, by + shadow_off, scale + 2 * edge, shadow);
                    } else if (pass == 1) {
                        ui_block(bx - edge, by - edge, scale + 2 * edge, outline);
                    } else {
                        ui_block(bx, by, scale, fill);
                    }
                }
            }
            cx += f->advance[gi] * scale;
        }
    }
}

/* ---- Colour settings: one table for the whole pack (jarkins_osd.h) ---- */

#define JGP0(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16))

/* The ten colour families of the chart, each in its light, neutral and dark
 * state. The names are the stored values: "<family>_<state>". */
static const struct { const char *name; uint32_t gp0; } COLOURS[] = {
    { "red_light",     JGP0(0xec, 0x83, 0x83) },
    { "red_neutral",   JGP0(0xe0, 0x30, 0x30) },
    { "red_dark",      JGP0(0x85, 0x14, 0x14) },
    { "orange_light",  JGP0(0xff, 0xb7, 0x70) },
    { "orange_neutral", JGP0(0xdb, 0x6d, 0x00) },
    { "orange_dark",   JGP0(0x99, 0x4c, 0x00) },
    { "gold_light",    JGP0(0xf4, 0xd4, 0x7c) },
    { "gold_neutral",  JGP0(0xe8, 0xb0, 0x14) },
    { "gold_dark",     JGP0(0x8d, 0x6b, 0x0c) },
    { "yellow_light",  JGP0(0xff, 0xf3, 0x9e) },
    { "yellow_neutral", JGP0(0xff, 0xd9, 0x00) },
    { "yellow_dark",   JGP0(0x99, 0x82, 0x00) },
    { "green_light",   JGP0(0x83, 0xec, 0xa9) },
    { "green_neutral", JGP0(0x30, 0xe0, 0x70) },
    { "green_dark",    JGP0(0x14, 0x85, 0x3d) },
    { "blue_light",    JGP0(0x60, 0xa8, 0xff) },
    { "blue_neutral",  JGP0(0x00, 0x73, 0xff) },
    { "blue_dark",     JGP0(0x00, 0x45, 0x99) },
    { "purple_light",  JGP0(0xb8, 0x70, 0xff) },
    { "purple_neutral", JGP0(0x80, 0x00, 0xff) },
    { "purple_dark",   JGP0(0x4d, 0x00, 0x99) },
    { "pink_light",    JGP0(0xff, 0x70, 0xb0) },
    { "pink_neutral",  JGP0(0xff, 0x00, 0x72) },
    { "pink_dark",     JGP0(0x99, 0x00, 0x44) },
    { "brown_light",   JGP0(0xc4, 0xa4, 0x84) },
    { "brown_neutral", JGP0(0x7b, 0x4b, 0x2a) },
    { "brown_dark",    JGP0(0x4a, 0x28, 0x10) },
    { "grey_light",    JGP0(0xff, 0xff, 0xff) },
    { "grey_neutral",  JGP0(0xc0, 0xc0, 0xc0) },
    /* Near black, not 000000: 0 is the "no colour" sentinel every feature uses.
     * The overlay maps it to the darkest opaque texel (1,1,1 of 31). */
    { "grey_dark",     JGP0(0x01, 0x01, 0x01) },
};

uint32_t jarkins_osd_colour_of(const char *name, uint32_t fallback) {
    if (!name || !name[0])
        return fallback;
    for (size_t i = 0; i < sizeof COLOURS / sizeof COLOURS[0]; i++)
        if (strcmp(name, COLOURS[i].name) == 0)
            return COLOURS[i].gp0;
    return fallback;
}

uint32_t jarkins_osd_edge_of(uint32_t gp0) {
    const int r = (int)(gp0 & 0xFF), g = (int)((gp0 >> 8) & 0xFF), b = (int)((gp0 >> 16) & 0xFF);
    /* Rec. 601 luma: dark ink wants a light edge to stand off a dark stage. */
    return (r * 77 + g * 151 + b * 28) / 256 < 48 ? JGP0(0xd8, 0xd8, 0xd8) : JGP0(0x10, 0x08, 0x00);
}
