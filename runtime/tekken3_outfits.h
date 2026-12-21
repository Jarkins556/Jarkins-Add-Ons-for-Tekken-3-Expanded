#ifndef TEKKEN3_OUTFITS_H
#define TEKKEN3_OUTFITS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { T3_SKIN_NINA, T3_SKIN_XIAOYU, T3_SKIN_ANNA, T3_SKIN_KUMA,
       T3_SKIN_EDDY, T3_SKIN_JULIA, T3_SKIN_HEIHACHI,
       /* Jin and King have no stock skin of their own: these two slots exist
        * for texture packs a mod loads at run time (the Jarkins add-on), and
        * they sit after the stock seven so every stock index keeps its number
        * and the catalog's rows. */
       T3_SKIN_JIN, T3_SKIN_KING, T3_SKIN_YOSHIMITSU, T3_SKIN_COUNT };
typedef struct Tekken3OutfitEntry {
    char id[48], name[40], art[64];
    int character, skin;
    uint16_t confirm;
    /* 1: a card a mod lists (an extra costume), not one of the game's own;
     * the gallery marks it EXTRA COSTUME. */
    int extra;
} Tekken3OutfitEntry;
typedef struct Tekken3OutfitView {
    int visible, character, custom, locked, has_extra;
    const char *name;
    int index, count, menu;
} Tekken3OutfitView;
void tekken3_outfits_set_available(int skin, int available);
int tekken3_outfits_available(void);
int tekken3_outfits_load_catalog(const char *path);
const Tekken3OutfitEntry *tekken3_outfits_entry(int character, int index);
int tekken3_outfits_count(int character);
void tekken3_outfits_update(int selecting, int character1, int character2);
void tekken3_outfits_sync(void);
void tekken3_outfits_tick(void); /* exactly once per guest VBlank */
void tekken3_outfits_connect(int player, int connected);
uint16_t tekken3_outfits_input(int player, uint16_t buttons);
int tekken3_outfits_open(int player);
int tekken3_outfits_menu_player(void);
/* Whether the layer is an open selector. A mod's key reads this where the mode and
 * the state word cannot say a press is a pick (src/tekken3_native_moves.c, R3). */
int tekken3_outfits_selecting(void);
/* The fighter the layer lists the gallery for (the held-portrait byte
 * 0x80098106 + player), -1 before one is held. */
int tekken3_outfits_character(int player);
int tekken3_outfits_cycle(int player, int direction);
void tekken3_outfits_close(int accept);
Tekken3OutfitView tekken3_outfits_view(int player);
/* The player accepted a card of the gallery for the fighter they hold (chosen
 * in the L1 menu, not the entry the menu would list by default). Cleared when
 * a new selection opens, so a mod that lists cards of its own can tell a card
 * the player picked from a plain costume bind, which names no card at all. */
int tekken3_outfits_card_chosen(int player);
/* A key taken under the fighter binds the mod's card that names that button (the
 * card's mask), the same card the gallery would take: 1 when one was taken. Used
 * from the key's own side where the game turns it into another button first (the
 * sixth slot's R3, src/tekken3_native_moves.c). */
int tekken3_outfits_pick_key(int player, uint16_t key);
/* The same card, taken for a fighter the caller names instead of the layer's
 * held-portrait byte: the sixth slot's R3 on a select the layer does not follow
 * (src/tekken3_native_moves.c passes the fighter the game's own word holds). */
int tekken3_outfits_pick_card(int player, int fighter, uint16_t key);
/* The button the card the player's fighter took names (its mask: 0x8000 punch,
 * 0x4000 kick, 0x0008 Start, 0x0004 R3), 0 while no card is taken. A mod that
 * colours something by the key that picked the fighter (addons/jarkins' name
 * plates) reads this for a bind no pick key was recorded for. */
int tekken3_outfits_card_mask(int player);
/* The fighter the gallery lists for a player, when the held-portrait byte does
 * not name it: every guest shares the stock "guest" portrait (21). The roster
 * sets the cursor's character while its selector is open, -1 goes back to the
 * byte. Only read while the selector is active. */
void tekken3_outfits_set_character(int player, int character);
int tekken3_outfits_skin_enabled(int skin, int clut_y);
/* Paint a slot for these players whether or not a stock card committed it
 * (bit 0 player 1, bit 1 player 2); 0 releases it. A mod that lists gallery
 * cards of its own uses this instead of tekken3_outfits_set_available, so the
 * stock cards of the slot keep the game's own rule. */
void tekken3_outfits_force_skin(int skin, int players);
/* A mod lists L1 gallery cards of its own: the gallery opens for those cards
 * even when no stock pack of the game's own is loaded, which is the only other
 * thing that used to make it open. */
void tekken3_outfits_set_mod_cards(int cards);
/* A mod holds a pack of its own for that slot: the fighter's gallery lists its
 * cards even while none of the game's stock packs for that fighter is loaded.
 * Only the list is opened; the stock cards of the slot keep the game's own rule
 * (tekken3_outfits_set_available), so nothing offers a costume the slot is not
 * painting. */
void tekken3_outfits_set_mod_slot(int skin, int on);
#ifdef __cplusplus
}
#endif
#endif
