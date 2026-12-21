/*
 * Jarkins Lab: HUD colours.
 *
 * Why this file exists
 *   The fight's own HUD is the game's art: the bars, the timer, the messages and
 *   the pips each read a palette row that already sits in VRAM, and their prims
 *   name that row by its CLUT code. So a colour is not a redraw - it is those
 *   sixteen entries rewritten, and every copy of the element changes with them.
 *
 * Fifteen settings, fifteen sets of rows
 *   bars               bar fill 7EDC: the part of the bar that still holds life
 *   timer              7F1C: the round clock over the bars
 *   bar's red          7EDE: the part of the bar already lost, and the four metal
 *                      end caps
 *   bar's red          7EDD: the yellow chunk that flashes where life was just lost.
 *                      Its own row, drawn only while the chunk shows, so it stayed
 *                      yellow until 2026-12-14 (measured off the screen: the chunk's
 *                      four shades are this row's entries 9-12, C7FF 87FF 83BF 837F)
 *   bar's frame        the silver ring: the grey entries of both 7EDC and 7EDE, which
 *                      hold the same greys in each row (0xA8/0x68/0x38 on the rows
 *                      just inside the strip's top and bottom, measured off
 *                      caps2/s_3313.png). A row's grey entries go to this setting and
 *                      its coloured ones to the fill, so the frame can wear its own
 *                      colour while the bar keeps its hue.
 *   centred messages   7E90 to 7E99: the VS word, K.O., PERFECT!, TIME UP,
 *                      YOU WIN!, YOU LOSE, DRAW, 7E97, the mode banner (and the
 *                      centre GAME OVER, and the versus splash's big names),
 *                      READY? (and the CONTINUE? countdown)
 *   round pips         7F18 (lit) and 7F19 (empty), the two rows the game fills
 *                      the same four slots with, so one colour must cover both
 *   team figures       7ED0 (available) and 7ED1 (knocked out), the two rows the
 *                      Team Battle roster draws its eight figures a side from
 *   name plates        7F10, 7F12 and 7F14, the name's bar, plus 7F11, 7F13 and
 *                      7F15, the band under it (a polygon of its own): the game
 *                      picks the pair, so a colour writes all six
 *   mode name          7E16, and 7E56, which the attract characters screen draws
 *                      the percentage's whole part from and Practice the count on
 *                      its combo popup (7E16 draws the small ".1%" beside it)
 *   stage line         7E17
 *   wins counter       7E11 and 7E58, the top and bottom WIN lines: 7E11 also
 *                      draws the Practice TOTAL DMG labels, 7E58 the mode select
 *                      list
 *   placement/credits  7E15, which also draws the stage-time counter, the placement
 *                      and the result screen's player two text, 7E52, the
 *                      after-game table's placement (1ST), and 7E59, the table's
 *                      time digits
 *   game over line     7E12: the top-right GAME OVER and the intro card's NAMCO
 *   A set writes every row that names it. ROADMAP.md measured every position;
 *   the pips sit at x 137/151 and 202/216, y 70, the Team Battle figures in eight
 *   slots a side at y 64, the plates under the bars, the wins counter at the top left
 *   and the credit line at the top right.
 *
 * Rows that draw other text
 *   A row belongs to one setting, so anything else the game draws from it changes
 *   with that setting. 7E16 also draws Practice's
 *   DMG:nnn(nnn%) line (y 72) and the after-game table's names; 7E17 also draws
 *   player one's text (y 365) and, in Practice, the DAMAGE word on the second line
 *   of the combo popup (y 176; the popup's count and its COMBO word are other rows);
 *   7E56 draws the percentage's whole part on the attract characters screen, the
 *   TEAM BATTLE banner, Team Battle's player one name, the Team Battle select
 *   screen's CHARACTER SELECT title and credit line, Practice's combo count, the
 *   after-game table's right-hand code and the GREATEST SURVIVORS card's WINS words;
 *   7E16 also draws that screen's character names and the percentage's small part;
 *   7E11 also draws the Practice TOTAL DMG labels; 7E15 also draws the
 *   stage-time counter, the placement and player two's result text; 7E52 draws the
 *   after-game table's placement; 7E59 draws the table's time digits and one main
 *   menu item name, which the game reloads for the menu and so keeps its own colour. 7E12 draws two texts that never share a screen:
 *   the top-right GAME OVER and the intro card's NAMCO.
 *
  *   The attract characters screen's percentage is one number in two rows: the whole
 *   part (78) is 7E56 and the small ".1%" beside it is 7E16, so the mode colour owns
 *   both and the figure takes one colour. 7E56 also draws the GREATEST SURVIVORS
 *   card's WINS words, and 7E52 draws both screens' ranks.
 *
 * Force mode
 *   It draws the fight's HUD and needs no rows of its own, but it puts other words on
 *   some of them: 7E15 the label SCORE, 7E16 the score and hi-score numbers, 7E12 the
 *   label HI-SCORE and 7F1C the countdown. So each of those options names them.
 *   The red number under HI-SCORE is baked into a 64x64 tile sprite, with no palette
 *   to write, so it stays the game's own. The card is drawn outside a
 *   fight, so it keeps the game's own colour. Each is a separate setting, so a
 *   colour moves its other text only while that text is drawn with a fight on the
 *   screen. ROADMAP.md has every position and the trace they come from.
 *
 * Positions come from the code
 *   x = (code & 0x3F) * 16, y = (code >> 6) & 0x1FF, so the table names rows by
 *   code and a row cannot drift from what the prims use.
 *
 * How a colour is made
 *   Each entry keeps its own brightness and wears the chosen hue: its luma over
 *   that row's brightest luma scales the colour, the rule src/jarkins_plates.c
 *   used for the plate families. Entry 0, zero-brightness entries and the game's
 *   bit 15 are left alone, so only the hue changes, never the blend.
 *   A bar row's painted shades are solid: the drained part's shades carry bit 15, a
 *   fade that lets the stage through, and a faded shade shows the stage instead of the
 *   colour. Only a shade actually given a colour loses the bit; a shade left stock
 *   keeps the game's own, so a colour on the drained part leaves the silver frame
 *   exactly as the game drew it. Only the two bar rows carry the rule.
 *   A text row's outline is painted black under any colour, black text included, so a
 *   word keeps a sharp edge instead of the game's brown one. The outline is the
 *   near-black edge (every channel 4 of 31 or less) and the darkest fifth of the row's
 *   ladder. Black text has no white rim: it reads off its own lifted ladder instead
 *   (the user's request, 2026-12-14: a white edge looked ugly).
 *   The black is 0001, never 0000: a word the game fades in (YOU LOSE) is drawn
 *   semi-transparently, and 0000 is the see-through texel there, so an edge painted
 *   with it disappears and the letters get holes.
 *   Every per-row rule (`.frame_mask`, `.top`, `.lift`, `.solid`, `.ink`,
 *   `.rim15`) is a field of the row table, so the paint loop has no code for a
 *   particular row and a new row is one line. No row has a colour scheme of its own:
 *   every coloured piece, the name plates included, takes the setting's colour at its
 *   own brightness steps, so one setting reads the same everywhere.
 *   The Grey family's dark and light states keep a short range of grey steps instead
 *   of their own shade, in one table (`grey_range`): Black 1 to 4 of 31 and
 *   White 28 to 31, so Black reads black with near-black edges
 *   and White reads white, and a row of either keeps its bevel. Black
 *   is 010101, the pack's black from the one colour table (src/jarkins_osd.c), the
 *   shade the damage readouts draw black ink with; used as a shade it is too dark
 *   to read, so its rows take the range rather than the colour.
 *   The user asked on 2026-12-16 for Black to be actually black and not dark grey,
 *   so the range sits at the bottom of the ladder (1 to 4).
 *
 * When it writes
 *   Only on the screens the settings name. Every row is painted while a fight is on
 *   the screen (the game's screen word reads 8). The rows marked `outside` - the
 *   mode name's row (7E16), the row that draws the splash's STAGE line (7E56) and
 *   the mode banner's row (7E98), which draws the splash's big names (XIAOYU,
 *   HWOARANG) - are painted every frame on that same screen and on the load and
 *   the VS grid (11 and 10), because the versus splash is drawn with the fight's
 *   own screen word: measured 2026-12-14, the splash's frame answers 8, the VS
 *   word, `LEI` and `KING` and the STAGE line all come with it. The game uploads a
 *   row again for each screen that draws it, so a write made during a fight does
 *   not hold on the splash; a write every frame does hold. Seen 2026-12-12: with
 *   the message colour red the splash's names came out red. So the message colour
 *   names the splash's big names as well as the messages.
 *
 * Every other screen keeps the game's own
 *   The main menu draws its mode names from these same rows: TOURNAMENT, PRACTICE,
 *   THEATER and OPTION take the rows 7E50 to 7E5C, and the rows this mod writes are
 *   among them (7E52, 7E56, 7E58, 7E59). So a row left painted recolours a menu
 *   item, and the mode colour, painted every frame for the splash, recoloured one
 *   item on every menu the moment it was set. Off a fight and off the splash this
 *   mod now puts its rows back: a row whose words are still this mod's gets the
 *   game's own words again, and a row the game has already reloaded is left alone.
 *   The colours stay chosen, so the next fight paints them again at once.
 *   The attract screen's use percentage and the after-game table are drawn on
 *   screens of their own and keep the game's colours for the same reason.
 *
 *   A row's original words are read once, before its first write. A set is
 *   written when its colour changes and once a second after that, in case the
 *   game put its rows back; the repeat is silent.
 *
 * The per-fight dump
 *   When a fight starts (the HUD was gone for a while and is back) each row is
 *   compared with the game's own words. A row that differs prints one line -
 *   game, now and ours words - and the rest are counted in a closing line, so a
 *   fight's dump stays on one screen. "this mod's row" means the write stands;
 *   "something else" means another writer changed it. A row the game put back
 *   reads as the game's own and is only counted, which is how a game that
 *   re-uploads every row between fights reads.
 */
#include "mod_plugins.h"
#include "gpu_render.h"
#include "jarkins_video.h"
#include "jarkins_osd.h"

#include <string.h>

#define PACKAGE  "jarkins.lab"
#define FEATURE  "hud-colors"

enum {
    HUD_ROUTINE = 0x8003d6b0,
    SCREEN = 0x800ae204,     /* the game's own screen word (TMST reads it too) */
    SCREEN_FIGHT = 8,        /* a fight is on the screen, and the versus splash */
    SCREEN_VS = 10,          /* the VS grid: the character pick */
    SCREEN_LOADING = 11,     /* the load before the fight */
    CLUT_ENTRIES = 16,
    REASSERT_FRAMES = 60,    /* write again after this many frames */
    FIGHT_GAP_FRAMES = 30,   /* this many frames with no HUD = a new fight */
    SET_BARS = 0,            /* which setting a row follows */
    SET_BAR_RED = 1,
    SET_FRAME = 2,
    SET_TIMER = 3,
    SET_MESSAGES = 4,
    SET_PIPS = 5,
    SET_PIP_FRAME = 6,       /* the pips' silver outline, entries 7-13 of both rows */
    SET_PIP_DRAIN = 7,       /* the drained pip, entries 1-6 of 7F19 */
    SET_TEAM = 8,
    SET_NAMES = 9,
    SET_MODE = 10,
    SET_STAGE = 11,
    SET_WINS = 12,
    SET_CREDIT = 13,
    SET_GAMEOVER = 14,
    SET_COUNT = 15
};

/* One setting: the option it reads and the colour it has painted with. */
typedef struct {
    const char *option;
    const char *label;
    char applied[24];        /* the colour the rows now wear, or "" */
    unsigned applied_at;     /* frame_no of the last write */
} hud_colour;

static hud_colour sets[SET_COUNT] = {
    { "bar_color",     "health bar" },
    { "bar_red_color", "health bar's drained part" },
    { "bar_frame_color", "health bar's silver frame" },
    { "timer_color",   "round timer" },
    { "message_color", "centred messages" },
    { "pip_color",     "filled round pip" },
    { "pip_frame_color", "round pips' silver outline" },
    { "pip_empty_color", "drained round pip" },
    { "team_color",    "Team Battle figures" },
    { "plate_color",   "name plates" },
    { "mode_color",    "mode name" },
    { "stage_color",   "stage line" },
    { "wins_color",    "wins counter" },
    { "credit_color",  "placement and credits" },
    { "gameover_color", "game over and intro card" },
};

/* One palette row: the code the prims name, and both versions of its words. */
typedef struct {
    const char *name;
    unsigned code;
    int set;                             /* which setting colours its coloured entries */
    int frame_set;                       /* which setting colours its grey entries, or -1 */
    uint16_t frame_mask;                 /* entries the frame setting paints; 0 = is_grey() */
    unsigned top;                        /* luma to scale by; 0 = the row's own brightest */
    unsigned lift;                       /* painted shades raised to this percentage; 0 = as drawn */
    int solid;                           /* 1 = painted shades lose the bit 15 fade */
    int ink;                             /* 1 = its near-black entries are the letters' edge */
    int outside;                         /* 1 = painted outside a fight too (the splash) */
    int rim15;                           /* 1 = entry 15 is the name's own outline */
    int plate;                           /* 1 = a name plate's row: grey light and dark take a ladder */
    int every_frame;                     /* 1 = written every frame (the game re-uploads it) */
    const unsigned char *grey_ladder;    /* the row's own black ladder, or 0 for the black range */
    uint16_t original[CLUT_ENTRIES];     /* as the game had it */
    uint16_t painted[CLUT_ENTRIES];      /* as this mod wrote it */
    int have_original, have_painted;
} hud_row;

/* The bar chunk's ladder for black: the five shades it is drawn with (entries 9-13)
 * keep the game's order, bright at the top of the bar and deeper at the bottom, and sit
 * above the black range the rest of the HUD takes (1 to 4), so the chunk reads lighter
 * than the drained part beside it. Its other entries are the silver it shades with, and
 * they take the frame colour instead. */
static const unsigned char chunk_grey_black[16] = {
    [9] = 6, [10] = 5, [11] = 5, [12] = 4, [13] = 3};

/* A bar row carries two kinds of entry: its coloured ones (the life and the drained
 * part) and its grey ones (the silver frame, the same greys in both rows). The
 * colour settings own one kind each, so the frame can take a colour of its own. */
static hud_row rows[] = {
    { "bar fill",   0x7EDC, SET_BARS, SET_FRAME, .solid = 1, .every_frame = 1 },
    /* The drained part's shades run from 90 to 24 of the row's top (270): 33% down to
     * 9%. Raised to 160% they run 144 to 38 (53% to 14%), so the lost half shows a
     * colour on a dark stage and still sits under the life half. */
    { "bar drained", 0x7EDE, SET_BAR_RED, SET_FRAME, .lift = 160, .solid = 1,
      .every_frame = 1 },
    /* The chunk that flashes on the bar where life was just lost: its own row, between
     * the life row and the drained one, with the bar's split (coloured shades on 9-13,
     * silver on 1-8), so it wears the drained colour and the bar frame. No lift: the
     * game's own shades are bright already, and raising them flattened the steps into
     * one. Black takes the ladder above, which keeps those steps and sits lighter. */
    { "bar lost chunk", 0x7EDD, SET_BAR_RED, SET_FRAME, .solid = 1,
      .every_frame = 1, .grey_ladder = chunk_grey_black },
    { "timer",      0x7F1C, SET_TIMER, -1, .ink = 1 },
    { "VS word",    0x7E90, SET_MESSAGES, -1, .ink = 1 },
    { "K.O.",       0x7E91, SET_MESSAGES, -1, .ink = 1 },
    { "PERFECT!",   0x7E92, SET_MESSAGES, -1, .ink = 1 },
    { "TIME UP",    0x7E93, SET_MESSAGES, -1, .ink = 1 },
    { "YOU WIN!",   0x7E94, SET_MESSAGES, -1, .ink = 1 },
    { "YOU LOSE",   0x7E95, SET_MESSAGES, -1, .ink = 1 },
    { "DRAW",       0x7E96, SET_MESSAGES, -1, .ink = 1 },
    { "message 7E97", 0x7E97, SET_MESSAGES, -1, .ink = 1 },
    /* The splash's big names read this row too, so it is painted outside a fight as
     * well; the message colour names the names. */
    { "mode banner", 0x7E98, SET_MESSAGES, -1, .outside = 1, .rim15 = 1 },
    { "READY?",     0x7E99, SET_MESSAGES, -1 },
    /* The pips: entries 1-6 are the pip itself (bright yellow lit, near black
     * drained) and 7-13 the silver outline both rows share, so the outline has one
     * colour for a filled pip and a drained one. 309 (the lit row's brightest) is
     * both rows' top, so the shared greys come out the same in each. */
    { "pips lit",   0x7F18, SET_PIPS, SET_PIP_FRAME, .frame_mask = 0x3F80, .top = 309 },
    { "pips empty", 0x7F19, SET_PIP_DRAIN, SET_PIP_FRAME, .frame_mask = 0x3F80, .top = 309 },
    { "team in",    0x7ED0, SET_TEAM, -1 },
    { "team out",   0x7ED1, SET_TEAM, -1 },
    /* A plate is a bar (entries 10-13) with the name written over it (1-9, and the
     * highlight at 14). It takes the setting's colour through the same tint as every
     * other piece, so the name is as deep as the other coloured text and the bar keeps
     * the game's own darker body. White and Black have no hue to tint, so
     * their plates read off `plate_grey_black` and `plate_grey_white` instead (the
     * user's request, 2026-12-14). */
    { "plate 7F10", 0x7F10, SET_NAMES, -1, .plate = 1 },
    { "plate 7F12", 0x7F12, SET_NAMES, -1, .plate = 1 },
    { "plate 7F14", 0x7F14, SET_NAMES, -1, .plate = 1 },
    /* The band the name sits on is a second piece with a row of its own: a polygon
     * (op 0x2D) reading 7F11/7F13/7F15 (272/304/336,508), drawn additively. Painting
     * only the bar left the name on the costume's own colour, which is the border a
     * player sees around a recoloured name. */
    { "plate strip 7F11", 0x7F11, SET_NAMES, -1 },
    { "plate strip 7F13", 0x7F13, SET_NAMES, -1 },
    { "plate strip 7F15", 0x7F15, SET_NAMES, -1 },
    /* The mode name stays the game's own until the settings write it; the game
     * uploads the row again for each screen that draws the name, so it is painted
     * every frame outside a fight and its words are re-read when the upload lands. */
    { "mode name",  0x7E16, SET_MODE, -1, .ink = 1, .outside = 1 },
    /* The attract characters screen draws a use percentage from two rows: the whole
     * part (78) is this one and the small ".1%" the mode name's row, so the mode
     * colour must write this row too or the figure takes two colours. */
    { "usage digits", 0x7E56, SET_MODE, -1, .ink = 1, .outside = 1 },
    { "stage line", 0x7E17, SET_STAGE, -1, .ink = 1 },
    { "wins line",  0x7E11, SET_WINS, -1, .ink = 1 },
    { "wins line bottom", 0x7E58, SET_WINS, -1, .ink = 1 },
    { "credit line", 0x7E15, SET_CREDIT, -1, .ink = 1 },
    { "placement",  0x7E52, SET_CREDIT, -1, .ink = 1 },
    { "after-game time digits", 0x7E59, SET_CREDIT, -1, .ink = 1 },

    { "game over line", 0x7E12, SET_GAMEOVER, -1, .ink = 1 },
};

#define ROW_COUNT ((int)(sizeof rows / sizeof rows[0]))

/* Set by the activation callback: the feature is on for this launch. */
static int on;
static unsigned frame_no;

static unsigned hud_seen, ticked;
static unsigned last_hud_frame, fight_no;

/* --- the rows ------------------------------------------------------------- */

static unsigned row_x(const hud_row *row) { return (row->code & 0x3Fu) * 16u; }
static unsigned row_y(const hud_row *row) { return (row->code >> 6) & 0x1FFu; }

/* The sixteen words that row holds in VRAM right now. */
static void read_row(const hud_row *row, uint16_t *out) {
    for (int i = 0; i < CLUT_ENTRIES; i++)
        out[i] = gr_vram_read(row_x(row) + (unsigned)i, row_y(row));
}

/* The game's own words, read once, before this mod writes them. */
static void read_original(hud_row *row) {
    if (row->have_original)
        return;
    read_row(row, row->original);
    row->have_original = 1;
}

/* --- the colour ----------------------------------------------------------- */

static unsigned luma_of(uint16_t c) {
    return (unsigned)(c & 0x1Fu) * 3u + (unsigned)((c >> 5) & 0x1Fu) * 6u +
           (unsigned)((c >> 10) & 0x1Fu);
}

/* The colours that cannot take their own shade, and the short range of grey steps
 * their rows take instead. A colour here is painted as a grey step scaled into
 * `low` to `high`, so the row keeps its bevel. Two entries; a third such colour is
 * one line.
 *   Black is the pack's black, 010101 from the one colour table
 *   (src/jarkins_osd.c): used as a shade, its darkest steps sink to 0000, which is
 *   the see-through texel of a word the game fades in, and a Black word would
 *   get holes. So the range starts at 1. Its top is 4: the user asked on 2026-12-16
 *   for Black to be actually black, not dark grey (it was 2 to 10). Scaled the
 *   ordinary way White comes out grey, so it takes the top of the ladder instead. */
static const struct {
    const char *name;
    unsigned low, high;
} grey_range[] = {
    { "grey_dark", 1, 4 },
    { "grey_light", 28, 31 },
};

/* The grey range for `gp0`, or 0 when the colour keeps its own hue. The colour
 * names are looked up once, so a painted row costs nothing more than a compare. */
static int grey_range_of(uint32_t gp0, unsigned *low, unsigned *high) {
    enum { COUNT = sizeof grey_range / sizeof grey_range[0] };
    static uint32_t resolved[COUNT];
    static int known;
    if (!known) {
        for (int i = 0; i < (int)COUNT; i++)
            resolved[i] = jarkins_osd_colour_of(grey_range[i].name, 0);
        known = 1;
    }
    for (int i = 0; i < (int)COUNT; i++) {
        if (gp0 != resolved[i])
            continue;
        *low = grey_range[i].low;
        *high = grey_range[i].high;
        return 1;
    }
    return 0;
}

/* One entry of the ladder, wearing `gp0` (0x00BBGGRR) at its own brightness. Every
 * other colour keeps its own hue; Black and White take a range from
 * `grey_range`. */
static uint16_t tinted(uint16_t entry, uint32_t gp0, unsigned top, unsigned lift) {
    unsigned luma = luma_of(entry);
    if (!luma || !top)
        return entry;                  /* transparent or black: the game's own */
    if (lift > 100u) {                 /* a dim shade, raised but never past the top */
        const unsigned raised = luma * lift / 100u;
        luma = raised < top ? raised : top;
    }
    unsigned low, high;
    if (grey_range_of(gp0, &low, &high)) {
        /* No hue to give (Black), or one that must not sink to grey (Grey -
         * Light): the range carries the shape instead of the colour. */
        const unsigned level = low + (luma * (high - low)) / top;
        const uint16_t grey = (uint16_t)(level | (level << 5) | (level << 10));
        return (uint16_t)(grey | (entry & 0x8000u));
    }
    const unsigned r = gp0 & 0xFFu, g = (gp0 >> 8) & 0xFFu, b = (gp0 >> 16) & 0xFFu;
    const unsigned nr = r * luma / top, ng = g * luma / top, nb = b * luma / top;
    const uint16_t rgb = (uint16_t)(((nr * 31u + 127u) / 255u) |
                                    (((ng * 31u + 127u) / 255u) << 5) |
                                    (((nb * 31u + 127u) / 255u) << 10));
    return (uint16_t)(rgb | (entry & 0x8000u));
}

/* The ink of a text row's outline. Two tests, either one is enough:
 *   - every channel at most 4 of 31 (0x8842, 0x9464), the near-black edges; or
 *   - the entry sits in the darkest third of the row's ladder (7E98's 802c, 7E91's
 *     8010), the dark shade the letters are outlined with in the warmer rows.
 * The test is only asked of a row marked `ink`, because near-black shades are not
 * always an outline: 7F19's darkest pip shade (9084) and the Team Battle figures'
 * 8001 are part of their own colour ladder and have to take the setting's hue. */
static int is_ink(uint16_t c, unsigned top) {
    if ((c & 0x7FFFu) == 0)            /* 0000 is the transparent entry, not ink */
        return 0;
    if ((c & 0x1Fu) <= 4u && ((c >> 5) & 0x1Fu) <= 4u && ((c >> 10) & 0x1Fu) <= 4u)
        return 1;
    return top && luma_of(c) * 10u <= top * 3u;   /* the darkest third of the ladder */
}

/* A grey entry: its three channels are the same. The bar's silver frame is drawn
 * from these, and its life and drained parts from the coloured ones. */
static int is_grey(uint16_t c) {
    const unsigned r = c & 0x1Fu, g = (c >> 5) & 0x1Fu, b = (c >> 10) & 0x1Fu;
    return r == g && g == b;
}

/* A grey step of the black ladder: no hue, only the step. */
static uint16_t grey_step(unsigned level) {
    if (level > 31u)
        level = 31u;
    return (uint16_t)(level | (level << 5) | (level << 10));
}

/* A name plate's own ladder for the two colours with no hue. The plain tint leaves a
 * Black plate's name as dark as its bar, so the Black and White
 * plates keep one grey ladder each: the name light at the top, the bar near the
 * bottom, the outline darkest. Every other piece, and every plate in a colour, takes
 * the setting's colour through `tinted()` like the rest of the HUD. Five-bit levels;
 * entries 0 and 15 clear. */
static const unsigned char plate_grey_black[16] = {
    0, 4, 4, 3, 3, 3, 2, 2, 2, 2, 2, 1, 1, 1, 5, 0};
static const unsigned char plate_grey_white[16] = {
    0, 31, 31, 30, 30, 29, 29, 28, 28, 27, 24, 22, 18, 16, 31, 0};

/* The grey ladder of `gp0` when it is Black or White, or 0 for a colour
 * that takes the tint. The names are looked up once. */
static const unsigned char *plate_grey_of(uint32_t gp0) {
    static uint32_t dark, light;
    static int known;
    if (!known) {
        dark = jarkins_osd_colour_of("grey_dark", 0);
        light = jarkins_osd_colour_of("grey_light", 0);
        known = 1;
    }
    if (gp0 == dark)
        return plate_grey_black;
    return gp0 == light ? plate_grey_white : 0;
}

/* One row wearing its colours: each entry keeps its brightness. A row with a frame
 * setting takes `frame_gp0` on its grey entries and `fill_gp0` on the coloured ones,
 * and a 0 leaves that kind the game's own. Other rows wear `fill_gp0` throughout. */
static void paint_row(hud_row *row, uint32_t fill_gp0, uint32_t frame_gp0) {
    read_original(row);
    unsigned top = row->top;
    if (!top) {
        for (int i = 1; i < CLUT_ENTRIES; i++) {
            const unsigned l = luma_of(row->original[i]);
            if (l > top)
                top = l;
        }
    }
    for (int i = 0; i < CLUT_ENTRIES; i++) {
        const uint16_t entry = row->original[i];
        const int framed = row->frame_mask ? ((row->frame_mask >> i) & 1u) != 0
                                           : (row->frame_set >= 0 && is_grey(entry));
        const uint32_t gp0 = framed ? frame_gp0 : fill_gp0;
        const unsigned char *grey = (row->plate && gp0) ? plate_grey_of(gp0) : 0;
        uint16_t painted;
        if (grey) {
            /* A Black or White plate reads off its own grey ladder. */
            const unsigned level = grey[i];
            painted = (uint16_t)(level | (level << 5) | (level << 10));
        } else if (row->rim15 && i == CLUT_ENTRIES - 1 && gp0) {
            /* Entry 15 is the outline the game draws around a name (the versus splash's
             * big names' row). It takes the dark end of the ladder, as the game's own
             * outlines do, black text included (the user's report, 2026-12-14: the
             * splash names had no outline, and a white rim under black looked ugly). */
            painted = (uint16_t)(0x0001u | (entry & 0x8000u));
        } else if (!framed && row->grey_ladder && plate_grey_of(gp0) == plate_grey_black) {
            /* A row with a ladder of its own in black: a luma tint cannot keep its
             * steps (the chunk's top two shades differ in blue alone). */
            painted = grey_step(row->grey_ladder[i]);
        } else if (row->ink && is_ink(entry, top)) {
            /* An outline, the dark end of the ladder under the word, as the game draws
             * its own, black text included. The black is 0001, not the 0000 of the rows'
             * first entry: a word the game fades in (YOU LOSE) is drawn
             * semi-transparently, and there 0000 is the see-through texel, so an
             * edge painted with it vanished and left holes in the letters. */
            painted = 0x0001u;
        } else {
            /* A row may raise its painted shades (its `lift`), so a dim ladder still
             * shows the hue; a stock row is never tinted, so it stays as drawn. */
            const unsigned lift = (gp0 && !framed && row->lift) ? row->lift : 100u;
            painted = gp0 ? tinted(entry, gp0, top, lift) : entry;
        }
        /* Only a painted shade loses the fade; a stock one keeps it, so a colour on
         * one kind of entry leaves the other kind exactly as the game drew it. */
        row->painted[i] = (row->solid && gp0) ? (uint16_t)(painted & 0x7FFFu) : painted;
        gr_vram_write(row_x(row) + (unsigned)i, row_y(row), row->painted[i]);
    }
    row->have_painted = 1;
}

/* Undo a paint: the row gets the game's own words back. */
static void restore_row(hud_row *row) {
    for (int i = 0; i < CLUT_ENTRIES; i++)
        gr_vram_write(row_x(row) + (unsigned)i, row_y(row), row->original[i]);
    row->have_painted = 0;
}

/* Every row this mod still has in VRAM goes back to the game's own words, so a
 * screen that is not a fight - the main menu first of all, whose mode names read
 * these rows - never draws ours. A row the game has already reloaded with its own
 * words is not ours to touch. The chosen colours are kept, so the next fight
 * paints them again on its first frame. */
static void restore_ours(void) {
    int put_back = 0;
    for (int r = 0; r < ROW_COUNT; r++) {
        hud_row *row = &rows[r];
        if (!row->have_painted)
            continue;
        uint16_t here[CLUT_ENTRIES];
        read_row(row, here);
        if (memcmp(here, row->painted, sizeof here) != 0) {
            row->have_painted = 0;     /* the game's words: nothing of ours to undo */
            continue;
        }
        restore_row(row);
        put_back = 1;
    }
    if (!put_back)
        return;
    /* A set whose rows went back is written again at once when a fight starts,
     * silently: `applied_at` 0 is older than the reassert window. */
    for (int s = 0; s < SET_COUNT; s++)
        if (sets[s].applied[0])
            sets[s].applied_at = 0;
}

/* --- the per-fight dump --------------------------------------------------- */
/* --- the per-fight dump --------------------------------------------------- */

/* Sixteen words as hex, space separated. `out` takes 81 bytes. */
static void row_words(const uint16_t *row, char *out) {
    static const char hex[] = "0123456789abcdef";
    char *p = out;
    for (int i = 0; i < CLUT_ENTRIES; i++) {
        if (i)
            *p++ = ' ';
        *p++ = hex[(row[i] >> 12) & 0xF];
        *p++ = hex[(row[i] >> 8) & 0xF];
        *p++ = hex[(row[i] >> 4) & 0xF];
        *p++ = hex[row[i] & 0xF];
    }
    *p = '\0';
}

/* One row at the start of a fight. Prints a line only when the words are not the
 * game's own; returns 1 when they are (the game's, or this mod's first read). */
static int dump_row(hud_row *row) {
    char game[81], now[81], ours[81];
    uint16_t here[CLUT_ENTRIES];
    const char *verdict;

    read_row(row, here);
    if (!row->have_original) {         /* nothing painted yet: this is the game's */
        memcpy(row->original, here, sizeof here);
        row->have_original = 1;
        return 1;
    }
    if (memcmp(here, row->original, sizeof here) == 0)
        return 1;                      /* the game's words: never painted, or put back */

    verdict = (row->have_painted && memcmp(here, row->painted, sizeof here) == 0)
                  ? "this mod's row"
                  : "something else";

    row_words(row->original, game);
    row_words(here, now);
    if (row->have_painted)
        row_words(row->painted, ours);
    else
        strcpy(ours, "none yet");

    jarkins_log("jarkins hud colours: fight %u %s %04x (%u,%u) game %s now %s ours %s: %s\n",
                fight_no, row->name, row->code, row_x(row), row_y(row),
                game, now, ours, verdict);
    return 0;
}

/* --- one frame ------------------------------------------------------------ */

/* The colour a setting holds, or "" when the file has none. A setting still on
 * the game's own takes "Every setting at once" (all_colors): 1.6.5's launcher
 * dropped the old preset key, so the shared colour is read here. */
static void option_of(const hud_colour *set, char *out, size_t size) {
    if (!psx_mod_option_value(PACKAGE, FEATURE, set->option, out, size))
        out[0] = '\0';
    if (out[0] && strcmp(out, "stock") != 0) return;
    if (psx_mod_option_value(PACKAGE, FEATURE, "all_colors", out, size) &&
            out[0] && strcmp(out, "stock") != 0)
        return;
    out[0] = '\0';
}

/* The colour a setting holds this frame, or 0 for stock or an unknown name. */
static uint32_t gp0_of(const hud_colour *set) {
    char name[24] = "";
    option_of(set, name, sizeof name);
    return name[0] ? jarkins_osd_colour_of(name, 0) : 0;
}

/* Every row a setting touches: it is painted with that setting's `gp0` (0 for
 * stock) and its other setting's colour, read from the file, so a bar row can carry
 * a fill colour and a frame colour at once. Both 0 gives the game's own words back. */
static void colour_rows(int index, uint32_t gp0) {
    for (int r = 0; r < ROW_COUNT; r++) {
        hud_row *row = &rows[r];
        if (row->set != index && row->frame_set != index)
            continue;
        const uint32_t fill = row->set == index ? gp0 : gp0_of(&sets[row->set]);
        const uint32_t frame = row->frame_set < 0 ? 0
                             : row->frame_set == index ? gp0
                             : gp0_of(&sets[row->frame_set]);
        if (!fill && !frame)
            restore_row(row);
        else
            paint_row(row, fill, frame);
    }
}

/* 1 when a row of this set is written every frame: the game uploads the bar rows again
 * on every hit, and its own yellow damage trail showed through until the next rewrite
 * (the user's report, 2026-12-14). */
static int set_every_frame(int index) {
    for (int r = 0; r < ROW_COUNT; r++)
        if (rows[r].every_frame && (rows[r].set == index || rows[r].frame_set == index))
            return 1;
    return 0;
}

/* One setting, one frame: restore, reassert, or paint its rows. */
static void paint_set(hud_colour *set, int index) {
    char name[24] = "";
    option_of(set, name, sizeof name);

    /* Empty or "stock" is the game's own: nothing is written but our own undo. */
    if (!name[0] || strcmp(name, "stock") == 0) {
        if (!set->applied[0])
            return;                    /* never painted: nothing to undo */
        colour_rows(index, 0);
        set->applied[0] = '\0';
        jarkins_log("jarkins hud colours: %s back to the game's own\n", set->label);
        return;
    }

    /* Written when the colour changes, and once a second in case the game put its own
     * rows back (a mode's load uploads its palettes again). A set that owns a bar row is
     * written every frame instead, so the game's own upload never shows for a frame. */
    if (set->applied[0] && strcmp(set->applied, name) == 0 &&
        frame_no - set->applied_at < REASSERT_FRAMES && !set_every_frame(index))
        return;

    const uint32_t gp0 = jarkins_osd_colour_of(name, 0);
    if (!gp0)
        return;                        /* not one of the pack's colours */

    const int changed = strcmp(set->applied, name) != 0;
    colour_rows(index, gp0);
    strncpy(set->applied, name, sizeof set->applied - 1);
    set->applied[sizeof set->applied - 1] = '\0';
    set->applied_at = frame_no;

    /* The rewrite once a second is silent: only a new colour is announced. */
    if (changed)
        jarkins_log("jarkins hud colours: %s %s\n", set->label, name);
}

static void paint(void) {
    for (int s = 0; s < SET_COUNT; s++)
        paint_set(&sets[s], s);
}

/* A fight is on the screen: the HUD routine ran for this frame. */
static void hud_entered(struct CPUState *cpu, unsigned address) {
    (void)cpu;
    (void)address;
    hud_seen++;
}

/* A row drawn outside a fight: painted every frame, because the game uploads it
 * again for each screen that uses it. The words in VRAM are taken as the game's own
 * whenever they are not this mod's, so a fresh upload is followed rather than
 * fought. */
static void paint_outside(void) {
    for (int r = 0; r < ROW_COUNT; r++) {
        hud_row *row = &rows[r];
        if (!row->outside)
            continue;
        const uint32_t gp0 = gp0_of(&sets[row->set]);
        if (!gp0)
            continue;                  /* stock: the game's own words */
        uint16_t here[CLUT_ENTRIES];
        read_row(row, here);
        if (row->have_painted && memcmp(here, row->painted, sizeof here) == 0)
            continue;                  /* this mod's words are in place */
        unsigned top = 0;
        for (int i = 1; i < CLUT_ENTRIES; i++) {
            const unsigned l = luma_of(here[i]);
            if (l > top)
                top = l;
        }
        if (!top)
            continue;                  /* an empty row: nothing to paint */
        memcpy(row->original, here, sizeof here);
        row->have_original = 1;
        paint_row(row, gp0, 0);

    }
}

static void hud_frame(void) {
    if (!on)
        return;
    frame_no++;
    /* Where the game is. A fight takes every row; the versus splash and its load
     * take the two rows painted outside a fight. Any other screen - the main menu
     * above all - gets the game's own words back, because its mode names read the
     * rows this mod writes. */
    const int screen = (int)psx_mod_read_half(SCREEN);
    if (screen != SCREEN_FIGHT) {
        restore_ours();
        if (screen == SCREEN_VS || screen == SCREEN_LOADING)
            paint_outside();           /* the splash's names, after the upload */
        return;
    }

    /* The versus splash is drawn with the fight's own screen word, so its rows are
     * painted here as well: the names come before the first HUD frame, so they
     * cannot wait for the gate below. */
    paint_outside();

    if (ticked == hud_seen)
        return;                        /* no fight this frame: the game's own */
    ticked = hud_seen;

    /* The HUD was gone for a while, so a new fight has started. */
    if (!last_hud_frame || frame_no - last_hud_frame > FIGHT_GAP_FRAMES) {
        int own = 0, counted = 0;
        fight_no++;
        for (int r = 0; r < ROW_COUNT; r++) {
            if (rows[r].outside)
                continue;              /* a row painted outside a fight */
            own += dump_row(&rows[r]);
            counted++;
        }
        jarkins_log("jarkins hud colours: fight %u, %d of %d rows still the game's own\n",
                    fight_no, own, counted);
    }
    last_hud_frame = frame_no;

    paint();
}

/* The colours the pack settings hold for this launch: the launcher saves them in
 * mods/state.toml, and this is what the file gave the mod. */
static void log_settings(void) {
    for (int s = 0; s < SET_COUNT; s++) {
        char value[16] = "";
        option_of(&sets[s], value, sizeof value);
        jarkins_log("jarkins hud colours: saved %s %s\n", sets[s].label,
                    value[0] ? value : "unset");
    }
}

static void activate(void) {
    on = 1;
    log_settings();
}

PSX_MOD_CONSTRUCTOR(jarkins_register_hudcolours) {
    (void)psx_mod_register_activation_plugin("jarkins.hud-colours", activate);
    (void)psx_mod_register_vblank_plugin("jarkins.hud-colours", hud_frame);
    (void)psx_mod_register_function_entry_plugin("jarkins.hud-colours", HUD_ROUTINE, hud_entered);
}
