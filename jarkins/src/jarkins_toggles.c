/*
 * Jarkins Lab: the four fight toggles.
 *
 *   toggle-one-hit-ko     every hit that lands ends the round
 *   toggle-damage         a damage multiplier, 1% - 300%, per side
 *   toggle-health         a health multiplier, 1% - 300%, per side
 *   toggle-turbo          the fight runs faster than 60, menus stay at 60
 *
 * Where the numbers come from
 *   The same fighter records the damage readout uses (TMST reads them too):
 *     RECORD + 0x3f4   life, 16.16 fixed point
 *     RECORD + 0x3f8   maximum life
 *     RECORD + 0x188c  the second fighter's record
 *   Life is sampled every frame, so "a hit landed" is a life that fell since
 *   the last frame and its damage is exactly the fall - the same measurement
 *   the readout counts hits with, and it needs no move table.
 *
 * When a toggle does anything
 *   Only while a fight is being drawn: the game's HUD routine has to have run
 *   since the last frame, which is what tells a round (Practice, Versus, Arcade,
 *   Survival, Team Battle, Ball) from a menu, the results, the VS screen or a
 *   movie. Turbo also requires both records to carry a maximum life, so it never
 *   changes the speed of a screen that is not a fight. Nothing is written when a
 *   toggle is off, and with all of them off the file does nothing at all.
 *
 * What each one writes
 *   1-hit K.O.    when a life falls and is not already zero, it is set to zero.
 *                 The game sees life at 0 and runs its own K.O.; a multi-hit
 *                 move cannot end the round twice because the second frame has
 *                 nothing left to fall.
 *   Damage        the fall is what the game charged, so the extra (or the
 *                 rebate, under 100%) is applied to the life word once per hit:
 *                 200% halves what is left by the same fall again, 50% gives
 *                 half the fall back. Clamped to 0 below and to maximum above.
 *                 A side setting keeps one player's hits unscaled.
 *   Health        the same fall, scaled the other way: the bar is worth more
 *                 (or less) than the game's own. Health p% keeps the share of
 *                 the fall that is left after p% of it: 200% takes half the
 *                 damage, 300% a third, 50% takes twice. It is a multiplier on
 *                 how long a life lasts, measured from the same fall, so it
 *                 needs no maximum-life write and the game's own K.O. is what
 *                 ends the round: a hit that takes the bar to zero is left at
 *                 zero and never healed back, or the round could not end.
 *                 Applies to the fighter being hit, so the side setting names
 *                 whose health is scaled.
 *   Turbo         sets the machine's native vblank rate to the chosen speed
 *                 (90, 120 or 180 a second) while a fight is drawn and back to
 *                 60 the moment it is not, so menus, movies and the results
 *                 screen keep the game's own pace. The runtime API is the one
 *                 meant for game-owned frame-rate mods.
 *   (The infinite combo toggle was dropped before release: holding the victim's
 *   reaction is the riskier half of the pack and is not wanted.)
 *
 * Binds
 *   None yet: the options screen that gives the five their hotkey is a later
 *   step, so each is its own switch on the Mods page and reads "Restart after
 *   toggling", like the rest of the lab.
 */
#include "mod_plugins.h"
#include "jarkins_video.h"

#include <stdlib.h>
#include <string.h>

#define PACKAGE   "jarkins.lab"
#define F_OHKO    "toggle-one-hit-ko"
#define F_DAMAGE  "toggle-damage"
#define F_HEALTH  "toggle-health"
#define F_TURBO   "toggle-turbo"

/* --- where things are ----------------------------------------------------- */

enum {
    RECORD        = 0x800a9228,
    RECORD_STRIDE = 0x188c,
    LIFE          = 0x3f4,
    LIFE_MAX      = 0x3f8,
    HUD_ROUTINE   = 0x8003d6b0
};

/* The game's own pace, put back the moment a fight is not being drawn. */
enum { NATIVE_RATE = 60 };

/* --- what the player chose ------------------------------------------------ */

static int option_int(const char *feature, const char *id, int fallback, int lo, int hi) {
    char text[16] = "";
    if (!psx_mod_option_value(PACKAGE, feature, id, text, sizeof text) || !text[0])
        return fallback;
    char *end = NULL;
    const long value = strtol(text, &end, 10);
    if (!end || *end != '\0' || value < lo || value > hi)
        return fallback;
    return (int)value;
}

static int option_is(const char *feature, const char *id, const char *value, int fallback) {
    char text[16] = "";
    if (!psx_mod_option_value(PACKAGE, feature, id, text, sizeof text) || !text[0])
        return fallback;
    return strcmp(text, value) == 0;
}

/* Damage sides: 0 both, 1 player one's hits, 2 player two's. */
enum { SIDE_BOTH, SIDE_P1, SIDE_P2 };
static int damage_side(void) {
    if (option_is(F_DAMAGE, "side", "p1", 0)) return SIDE_P1;
    if (option_is(F_DAMAGE, "side", "p2", 0)) return SIDE_P2;
    return SIDE_BOTH;
}

/* Health sides: the same three values, naming the fighter whose life is scaled. */
static int health_side(void) {
    if (option_is(F_HEALTH, "side", "p1", 0)) return SIDE_P1;
    if (option_is(F_HEALTH, "side", "p2", 0)) return SIDE_P2;
    return SIDE_BOTH;
}

static int turbo_rate(void) {
    if (option_is(F_TURBO, "speed", "90", 0)) return 90;
    if (option_is(F_TURBO, "speed", "180", 0)) return 180;
    return 120;                       /* 2x, the default */
}

/* --- state ---------------------------------------------------------------- */

static int on_ohko, on_damage, on_health, on_turbo;

static uint32_t prev_life[2];
static int have_prev[2];

/* What this module last wrote to a fighter's life, and how many times: the
 * damage readout asks, so a heal we made ourselves (a health multiplier over
 * 100%, a damage multiplier under it) is not read as the next round starting. */
static uint32_t life_written[2];
static unsigned life_write_seq[2];

uint32_t jarkins_toggles_life_written(int player) {
    return (player == 0 || player == 1) ? life_written[player] : 0;
}

unsigned jarkins_toggles_life_writes(int player) {
    return (player == 0 || player == 1) ? life_write_seq[player] : 0;
}

/* The health a fighter's bar stands for, as the readout should print it: the
 * game's life times the health multiplier, so a bar at 200% reads 200 at full
 * and loses a hit's own damage in the number, which is the health it has. 100
 * when nothing scales that fighter. */
int jarkins_toggles_health_percent(int player) {
    if (!on_health)
        return 100;
    const int hside = health_side();
    if (hside != SIDE_BOTH && hside != (player == 0 ? SIDE_P1 : SIDE_P2))
        return 100;
    return option_int(F_HEALTH, "percent", 200, 1, 300);
}

/* Each hit this module scaled, as the readout needs it: the raw life the hit
 * took, in life points, and a count of hits so the readout counts each one
 * exactly once. The readout puts those points through its own health scale - the
 * same one behind the number under the bar - so the display scale is defined
 * once, there. */
static int hit_fall[2];
static unsigned hit_count[2];

int jarkins_toggles_hit_fall(int player) {
    return (player == 0 || player == 1) ? hit_fall[player] : 0;
}

unsigned jarkins_toggles_hits(int player) {
    return (player == 0 || player == 1) ? hit_count[player] : 0;
}

/* Whether a hit on this fighter is being scaled by one of the five, and so has
 * to be reported to the readout rather than read off the raw life: 1-hit K.O.
 * always, a damage multiplier other than 100% that covers his attacker, or a
 * health multiplier other than 100% that covers him. */
int jarkins_toggles_scaling(int player) {
    if (on_ohko)
        return 1;
    const int attack_side = damage_side();
    const int health_on_side = health_side();
    if (on_damage && option_int(F_DAMAGE, "percent", 200, 1, 300) != 100 &&
        (attack_side == SIDE_BOTH || attack_side == (player == 0 ? SIDE_P2 : SIDE_P1)))
        return 1;
    if (on_health && option_int(F_HEALTH, "percent", 200, 1, 300) != 100 &&
        (health_on_side == SIDE_BOTH || health_on_side == (player == 0 ? SIDE_P1 : SIDE_P2)))
        return 1;
    return 0;
}

static unsigned hud_seen, ticked;
static int rate_now;                  /* the rate we asked for, 0 = the game's own */

static uint32_t record_of(int p) {
    return (uint32_t)RECORD + (uint32_t)p * (uint32_t)RECORD_STRIDE;
}

/* A fight is on the screen: the HUD routine ran for this frame. */
static int fight_drawn(void) {
    return hud_seen != ticked;
}

static int fight_live(void) {
    const uint32_t max0 = psx_mod_read_word(record_of(0) + LIFE_MAX);
    const uint32_t max1 = psx_mod_read_word(record_of(1) + LIFE_MAX);
    return max0 && max1;
}

/* --- turbo ---------------------------------------------------------------- */

static void turbo_set(int rate) {
    if (rate == rate_now)
        return;
    if (psx_mod_set_native_vblank_rate((uint32_t)rate) != 0) {
        jarkins_log("jarkins: turbo - the runtime refused %d vblanks a second\n", rate);
        return;
    }
    rate_now = rate;
    jarkins_log("jarkins: turbo %d vblanks a second%s\n", rate,
                rate == NATIVE_RATE ? " (the game's own pace)" : "");
}

/* --- the four, once a frame ---------------------------------------------- */

static void toggles_frame(void) {
    if (!fight_drawn())
        return;
    ticked = hud_seen;

    const int live = fight_live();
    uint32_t life[2] = {
        psx_mod_read_word(record_of(0) + LIFE),
        psx_mod_read_word(record_of(1) + LIFE)
    };

    if (on_turbo)
        turbo_set(live ? turbo_rate() : NATIVE_RATE);
    else if (rate_now)
        turbo_set(NATIVE_RATE);

    if (!live) {
        have_prev[0] = have_prev[1] = 0;
        return;
    }

    const int side = damage_side();
    const int pct  = option_int(F_DAMAGE, "percent", 200, 1, 300);
    const int hpct = option_int(F_HEALTH, "percent", 200, 1, 300);
    const int hside = health_side();

    for (int p = 0; p < 2; p++) {
        if (!have_prev[p]) {
            prev_life[p] = life[p];
            have_prev[p] = 1;
            continue;
        }
        const uint32_t before = prev_life[p], now = life[p];
        prev_life[p] = now;

        if (now >= before)
            continue;                  /* no hit: a rise is a new round or a heal */

        const uint32_t dmg = before - now;
        uint32_t after = now;

        /* A hit that emptied the bar is the game's own K.O. and is never given
         * anything back, or the round could not end. */
        if (on_damage && !(on_ohko) && now != 0 &&
            (side == SIDE_BOTH || side == (p == 0 ? SIDE_P2 : SIDE_P1))) {
            if (pct > 100) {
                const uint32_t extra =
                    (uint32_t)((uint64_t)dmg * (uint64_t)(pct - 100) / 100u);
                after = now > extra ? now - extra : 0;
            } else if (pct < 100) {
                const uint32_t back =
                    (uint32_t)((uint64_t)dmg * (uint64_t)(100 - pct) / 100u);
                const uint32_t max = psx_mod_read_word(record_of(p) + LIFE_MAX);
                const uint32_t sum = now + back;
                after = (max && sum > max) ? max : sum;
            }
        }
        /* Health: the fall that is left is scaled again, so a bar at 200% costs
         * half the damage and one at 50% costs twice. A heal cannot overshoot
         * the maximum because `after + back` never passes `before`. */
        if (on_health && now != 0 && after != 0 && after < before &&
            (hside == SIDE_BOTH || hside == (p == 0 ? SIDE_P1 : SIDE_P2))) {
            const uint32_t taken = before - after;
            if (hpct > 100) {
                const uint32_t back =
                    (uint32_t)((uint64_t)taken * (uint64_t)(hpct - 100) / (uint64_t)hpct);
                after += back;
            } else if (hpct < 100) {
                const uint32_t extra =
                    (uint32_t)((uint64_t)taken * (uint64_t)(100 - hpct) / (uint64_t)hpct);
                after = after > extra ? after - extra : 0;
            }
        }
        if (on_ohko)
            after = 0;                 /* the hit that lands ends the round */

        /* The hit's cost before the health scale, kept for the readout: the fall
         * that is left after the damage and health multipliers, in life points.
         * Reported whether or not a write was needed. */
        if (jarkins_toggles_scaling(p)) {
            int points = (int)(((before - after) + 0x8000u) >> 16);
            if (points < 1)
                points = 1;            /* a hit always costs something */
            hit_fall[p] = points;
            hit_count[p]++;
        }

        if (after != now) {
            psx_mod_write_word(record_of(p) + LIFE, after);
            prev_life[p] = after;      /* our own write is not a second hit */
            life_written[p] = after;
            life_write_seq[p]++;
        }

    }
}

/* --- registration --------------------------------------------------------- */

static void hud_entered(struct CPUState *cpu, unsigned address) {
    (void)cpu;
    (void)address;
    hud_seen++;
}

static void activate_ohko(void)    { on_ohko = 1; }
static void activate_damage(void)  { on_damage = 1; }
static void activate_health(void)  { on_health = 1; }
static void activate_turbo(void)   { on_turbo = 1; }

PSX_MOD_CONSTRUCTOR(jarkins_register_toggles) {
    /* One vblank entry per feature: any one of them being on is enough for the
     * shared frame, which runs once because `ticked` follows `hud_seen`. */
    (void)psx_mod_register_activation_plugin("tekken3.toggle-ohko", activate_ohko);
    (void)psx_mod_register_activation_plugin("tekken3.toggle-damage", activate_damage);
    (void)psx_mod_register_activation_plugin("tekken3.toggle-health", activate_health);
    (void)psx_mod_register_activation_plugin("tekken3.toggle-turbo", activate_turbo);

    (void)psx_mod_register_vblank_plugin("tekken3.toggle-ohko", toggles_frame);
    (void)psx_mod_register_vblank_plugin("tekken3.toggle-damage", toggles_frame);
    (void)psx_mod_register_vblank_plugin("tekken3.toggle-health", toggles_frame);
    (void)psx_mod_register_vblank_plugin("tekken3.toggle-turbo", toggles_frame);

    /* "A fight is being drawn": the same HUD routine the readouts gate on. */
    (void)psx_mod_register_function_entry_plugin("tekken3.toggle-ohko", HUD_ROUTINE, hud_entered);
    (void)psx_mod_register_function_entry_plugin("tekken3.toggle-damage", HUD_ROUTINE, hud_entered);
    (void)psx_mod_register_function_entry_plugin("tekken3.toggle-health", HUD_ROUTINE, hud_entered);
    (void)psx_mod_register_function_entry_plugin("tekken3.toggle-turbo", HUD_ROUTINE, hud_entered);
}
