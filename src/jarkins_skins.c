/*
 * Jarkins skin mods: one L1 gallery card per pack, and choosing a card loads
 * that pack into the fighter's costume slot exactly the way the Expanded's own
 * outfit mods do - so every pack of a fighter stays installed and the gallery
 * picks, instead of the last enabled package overwriting the others.
 *
 * How a pack is drawn. It is a character skin pack in the game's own format:
 * mapping.bin (the costume tiles it replaces) plus the fighter's atlas, e.g.
 * julia.rgba. The renderer loads that pair into the character's slot
 * (gpu_gl_renderer.c, skin_load_slot), and the gallery's own gate paints it
 * for the player who took it (tekken3_outfits_force_skin, since the pack's
 * cards carry no stock skin index). The stock costumes keep their bindings: a
 * stock card paints nothing but its own costume, and choosing one puts back the
 * pack the slot held before this add-on touched it.
 *
 * What a card does. skin.txt names the gallery card and the slot:
 *
 *     card PINK & BLACK   # the card's title, as the gallery shows it
 *     slot 5              # T3_SKIN_JULIA: the costume slot the pack replaces
 *
 * Cards live in the catalog's own file and are listed whether or not the
 * fighter's slot holds a pack, so a slot's stock cards never appear on the
 * strength of a pack of ours.
 *
 * The build stages <pack>/data/ to mods/skins/<pack>/ and generates one
 * activation plugin per pack folder, so a switch in the launcher calls
 * jarkins_skins_activate("<pack>") and only enabled packs are listed. Every
 * vblank the chosen card of either player is matched against the packs, and a
 * change points that slot's folder at the chosen pack and reloads it
 * (gl_renderer_reload_character_texture_pack). One atlas is loaded per slot at
 * a time, which is the game's own rule: two players can wear different cards,
 * but not two different packs of the same fighter at once.
 */
#include "gpu_gl_renderer.h"
#include "mod_plugins.h"
#include "tekken3_outfits.h"
#include "psx_sdl.h"
#include "jarkins_video.h"
#include "sio.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define guest_mkdir(p) _mkdir(p)
#else
#define guest_mkdir(p) mkdir((p), 0755)
#endif

/* Defined below, beside the pack's own skin.txt reader. */
static void trim(char *text);

/* src/tekken3_ttt1_catalog.c: a player's guest costume files changed under
 * mods/ttt1, so the model and its textures are read again. Weak: the setup
 * writes that function only into a game source that declares its hook, so an
 * Expanded left as it is still links. */
extern void tekken3_guest_costume_files_changed(unsigned player) __attribute__((weak));

/* The native id of each slot's fighter, in T3_SKIN_* order. */
static const int skin_characters[T3_SKIN_COUNT] = {5, 7, 18, 11, 8, 10, 13, 9, 3, 4};

#define SKIN_PACKS 128  /* installed packs one build remembers */
#define SKIN_SLOTS T3_SKIN_COUNT
#define SKIN_FOLDER 64
#define SKIN_CARD 40   /* Tekken3OutfitEntry.name is 40 bytes */

typedef struct {
    char folder[SKIN_FOLDER];
    char card[SKIN_CARD];
    int slot;
    int model;      /* the cabinet key whose model the tiles describe, -1 the game's */
    int glow;       /* 1 when skin.txt names the sword glow colours below */
    unsigned glow_dim, glow_bright;   /* 0xRRGGBB, the sword glow's dim and bright quads */
} SkinPack;

static SkinPack s_pack[SKIN_PACKS];
static int s_packs;
static int s_installed[SKIN_SLOTS];               /* a pack of ours replaces that slot */
static char s_stock[SKIN_SLOTS][1024];             /* what the slot held before us */
static int s_stock_saved[SKIN_SLOTS];
static int s_loaded[SKIN_SLOTS];                  /* pack loaded in that slot, -1 stock */
static int s_want[SKIN_SLOTS];                    /* the pack the last chosen card asked for */
static int s_forced[SKIN_SLOTS];                  /* players painted this slot (bits) */
static int s_pick[2];                             /* the pack each player took in the gallery,
                                                   * kept after the gallery closes: the card
                                                   * is gone by the time the fight loads */

/* mods/skins/<folder>, from the game's own folder. */
static int pack_dir(char *out, size_t size, const char *folder) {
    const char *base = SDL_GetBasePath();
    int n;
    if (!base) return 0;
    n = snprintf(out, size, "%smods/skins/%s", base, folder);
#if !defined(PSX_SDL3)
    SDL_free((void *)base);
#endif
    return n > 0 && (size_t)n < size;
}

/* Bytes in a pack file, or -1 when it is not there: the first thing to look at
 * when a card paints nothing. */
static long file_size(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    n = ftell(f);
    fclose(f);
    return n;
}

/* The atlas each slot's pack must carry, named as the game's own skin packs. */
static const char *skin_atlas[SKIN_SLOTS] = {
    "nina", "xiaoyu", "anna", "kuma", "eddy", "julia", "heihachi", "jin", "king", "yoshimitsu" };

/* The pack this player's card asks for in that slot, or -1 (stock). */
static int pack_for_player(int slot, int player) {
    Tekken3OutfitView v = tekken3_outfits_view(player);
    int latched = s_pick[player & 1];
    int i;
    /* A card the player let go takes its pack with it: pressing a stock costume
     * key after a card (or starting a new selection) clears the card, and the
     * latch exists for the fight a card was taken for, not for a costume chosen
     * afterwards - without this the pack kept dressing the fighter's stock
     * costume and forced its own model over it. */
    static int had_card[2];
    int chosen = tekken3_outfits_card_chosen(player);
    if (!chosen && had_card[player & 1]) s_pick[player & 1] = latched = -1;
    had_card[player & 1] = chosen;
    if (latched >= 0 && s_pack[latched].slot != slot) latched = -1;
    /* A card belongs to the fighter it was picked for: never let a card that
     * shares its title (Jin's RED FLAME STORM) load another fighter's slot. */
    if (v.character >= 0 && v.character != skin_characters[slot]) {
        if (latched >= 0) s_pick[player & 1] = -1;
        return -1;
    }
    if (!v.name || !v.name[0]) return latched;
    /* The gallery lists one of the slot's cards under the cursor whether or not
     * it was taken: a costume bind pressed without the gallery draws the stock
     * costume, and must keep the stock pack (King's triangle wore BLACK & RED
     * because its card is the entry the menu shows by default). Only a card the
     * player opened the gallery for and accepted counts - and once accepted, the
     * card is held for the fight: the game clears its own record of the card when
     * the selection ends, so a pack read only while the gallery is up is gone by
     * the time the fight builds the model and dresses the stock costume instead. */
    if (!tekken3_outfits_card_chosen(player)) {
        if (!v.locked) { s_pick[player & 1] = -1; return -1; }   /* a fresh selection, no card */
        return latched;
    }
    for (i = 0; i < s_packs; i++)
        if (s_pack[i].slot == slot && v.character == skin_characters[slot] &&
                !strcmp(s_pack[i].card, v.name)) {
            s_pick[player & 1] = i;
            return i;
        }
    s_pick[player & 1] = -1;            /* a stock card was taken: no pack for this player */
    return -1;
}

/* Whether the launcher has that package switched on.
 *
 * mods/state.toml keeps a [[package]] block (id = "...") for every package it
 * has saved, on or off, and a [[feature]] block beside it (package_id = "...",
 * id = "...", enabled = true|false) - the switch the Mods page draws. The block
 * is there either way, so finding the id is not the answer: the switch is off
 * when its feature block says enabled = false, and that is what this reads. A
 * package the launcher never touched has no feature block and keeps its
 * manifest default, on. No file at all (a first run, the Android build) means
 * nothing is off. */
static int package_enabled(const char *base, const char *id) {
    char path[4096], quoted[320], line[512];
    FILE *f;
    int in_package = 0, in_feature = 0, names_package = 0, on = 1;
    snprintf(path, sizeof path, "%smods/state.toml", base);
    snprintf(quoted, sizeof quoted, "\"%s\"", id);
    f = fopen(path, "rb");
    if (!f) return 1;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "[[package]]", 11)) {
            in_package = 1; in_feature = 0; names_package = 0; continue;
        }
        if (!strncmp(line, "[[feature]]", 11)) {
            in_package = 0; in_feature = 1; names_package = 0; continue;
        }
        if (line[0] == '[') { in_package = in_feature = 0; continue; }  /* [feature.values] */
        if (in_package) {
            if (!strncmp(line, "id =", 4) && strstr(line, quoted)) names_package = 1;
        } else if (in_feature) {
            if (!strncmp(line, "package_id =", 12))
                names_package = strstr(line, quoted) != NULL;
            else if (names_package && !strncmp(line, "enabled =", 9)) {
                on = strstr(line, "true") != NULL;
                names_package = 0;
            }
        }
    }
    fclose(f);
    return on;
}

/* Whether the launcher has saved a guest pack at all: until it has, none of them
 * can be listed in state.toml, so they keep the manifest's default (on) instead
 * of being read as switched off. */
static int guest_state_recorded(const char *base) {
    char path[4096], line[512];
    FILE *f;
    int seen = 0;
    snprintf(path, sizeof path, "%smods/state.toml", base);
    f = fopen(path, "rb");
    if (!f) return 0;
    while (fgets(line, sizeof line, f))
        if (strstr(line, "jarkins.guest.")) { seen = 1; break; }
    fclose(f);
    return seen;
}

static unsigned long fnv(unsigned long h, const char *text) {
    while (*text) { h ^= (unsigned char)*text++; h *= 16777619u; }
    return h;
}

/* Guest character packs. A guest's costume is loaded from mods/ttt1, a folder
 * the setup moves aside and rebuilds on every update - a pack left there by the
 * build does not survive it. They ship as the add-on's own data instead
 * (addon.cmake stages mods/guest-mods as mods/jarkins-guests) and are put in
 * place here, before anything is drawn. Each pack is its own launcher package
 * under its guest's Skin Mods section: switched on, its files are put in
 * mods/ttt1; switched off, they are taken out again and the guest falls back to
 * the costume it had (a rebuild restores the imported one). The packs that were
 * applied are stamped beside them, so a launch with nothing changed reads one
 * small file and does no copying. */
static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb"), *out;
    char buf[1 << 16];
    size_t n;
    int ok = 0;
    if (!in) return 0;
    out = fopen(to, "wb");
    if (out) {
        ok = 1;
        while ((n = fread(buf, 1, sizeof buf, in)) > 0)
            if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
        if (fclose(out) != 0) ok = 0;
    }
    fclose(in);
    return ok;
}

/* Whether two files hold the same bytes; a missing file is never the same. */
static int file_same(const char *a, const char *b) {
    FILE *fa = fopen(a, "rb"), *fb;
    char ba[4096], bb[4096];
    size_t na, nb;
    int same = 0;
    if (!fa) return 0;
    if (!(fb = fopen(b, "rb"))) { fclose(fa); return 0; }
    do {
        na = fread(ba, 1, sizeof ba, fa);
        nb = fread(bb, 1, sizeof bb, fb);
        same = na == nb && (na == 0 || memcmp(ba, bb, na) == 0);
    } while (same && na > 0);
    fclose(fa);
    fclose(fb);
    return same;
}

/* Every file of a directory that belongs to one costume: its stem is
 * "<prefix>-TTT1-arcade-P<n>" and the name is "<stem>.<ext>" (or the stem). */
static int guest_collect_stem(const char *dir, const char *stem, char names[][96], int max) {
    DIR *d = opendir(dir);
    struct dirent *f;
    size_t len = strlen(stem);
    int n = 0;
    if (!d) return 0;
    while ((f = readdir(d)) != NULL && n < max) {
        if (strncmp(f->d_name, stem, len) != 0) continue;
        if (f->d_name[len] != '.' && f->d_name[len] != '\0') continue;
        snprintf(names[n], 96, "%s", f->d_name);
        n++;
    }
    closedir(d);
    return n;
}

/* The stem of a file a pack names: "<prefix>-TTT1-arcade-P<n>", no extension. */
static int guest_file_stem(const char *name, char *stem) {
    static const char model[] = "-TTT1-arcade-P";
    const char *at = strstr(name, model);
    const char *num;
    size_t len;
    if (!at) return 0;
    num = at + sizeof model - 1;
    if (num[0] < '1' || num[0] > '9') return 0;
    if (num[1] != '.' && num[1] != '\0') return 0;
    len = (size_t)(num + 1 - name);
    if (len >= 96) return 0;
    memcpy(stem, name, len);
    stem[len] = '\0';
    return 1;
}

/* Whether mods/ttt1 holds a pack's files for this costume: the costume's files
 * there all match one pack of it, byte for byte. The costume is compared as a
 * set (.3dm and .tim together): two packs share one .3dm, and a stock .3dm can
 * match a pack's while its .tim does not. */
static int guest_is_pack_stem(const char *base, const char *stem) {
    char dir[4096], root[4096], other[4600], mine[4600], key[128], names[32][96];
    DIR *packs;
    struct dirent *pack;
    int n, i, same_costume = 0;
    snprintf(dir, sizeof dir, "%smods/ttt1", base);
    n = guest_collect_stem(dir, stem, names, 32);
    if (!n) return 0;
    snprintf(key, sizeof key, "%s.3dm", stem);
    snprintf(root, sizeof root, "%smods/jarkins-guests", base);
    if (!(packs = opendir(root))) return 0;
    while (!same_costume && (pack = readdir(packs)) != NULL) {
        char pdir[4096];
        int same = 1;
        if (pack->d_name[0] == '.') continue;
        snprintf(pdir, sizeof pdir, "%s/%s/data", root, pack->d_name);
        snprintf(other, sizeof other, "%s/%s", pdir, key);
        if (file_size(other) < 0) continue;
        for (i = 0; i < n && same; i++) {
            snprintf(mine, sizeof mine, "%s/%s", dir, names[i]);
            snprintf(other, sizeof other, "%s/%s", pdir, names[i]);
            if (!file_same(mine, other)) same = 0;
        }
        if (same) same_costume = 1;
    }
    closedir(packs);
    return same_costume;
}

/* Saves the costume's own file (mods/ttt1/<name>) into mods/jarkins-stock before
 * a pack can replace it, when the folder has no copy of it yet: an install whose
 * build had no stock import still has a copy to put the costume back from.
 * Returns 1 when the file was saved. */
static int guest_save_stock(const char *stock_root, const char *name, const char *path) {
    char stock[4600];
    if (file_size(path) < 0) return 0;
    snprintf(stock, sizeof stock, "%s/%s", stock_root, name);
    if (file_size(stock) >= 0) return 0;            /* already kept */
    guest_mkdir(stock_root);                        /* no harm when it is there */
    if (!copy_file(path, stock)) {
        jarkins_log("jarkins skins: %s: could not be saved to mods/jarkins-stock\n", name);
        return 0;
    }
    jarkins_log("jarkins skins: %s: its own file saved to mods/jarkins-stock "
            "before a pack can replace it\n", name);
    return 1;
}

/* Every file the guest packs name, and the pack whose copy is in place before
 * any card is chosen. Two packs of one costume name the same files, so one of
 * them is named as that costume's default: mods/jarkins-data/guest-defaults.txt
 * (character|costume|pack). That is what the selector shows first, unless the
 * import has a copy of the costume, in which case mods/jarkins-stock puts the
 * imported one back. A costume with no line falls back to the last of its
 * switched-on packs by folder name, so a launch never depends on the order the
 * filesystem lists the folders in - but a rename can move that fallback, which
 * is why a costume of two packs is named. */
#define GUEST_PACK_DIRS 128
#define GUEST_PACK_FILES 512
#define GUEST_DEFAULT_PACKS 64
typedef struct { char name[SKIN_FOLDER]; int on, chosen; } GuestPackDir;
static char s_guest_file[GUEST_PACK_FILES][96];
static char s_guest_owner[GUEST_PACK_FILES][SKIN_FOLDER];
static unsigned char s_guest_owner_on[GUEST_PACK_FILES];  /* that pack's switch */
static char s_guest_default[GUEST_DEFAULT_PACKS][SKIN_FOLDER];
static int s_guest_defaults;
static int s_guest_files;

/* The pack a costume shows first sorts after its other packs: the ownership
 * pass reads them in this order, so the last to name a file keeps it. */
static int guest_pack_dir_cmp(const void *a, const void *b) {
    const GuestPackDir *x = a, *y = b;
    if (x->chosen != y->chosen) return x->chosen - y->chosen;
    return strcmp(x->name, y->name);
}

/* The pack each costume shows before a card is chosen:
 * mods/jarkins-data/guest-defaults.txt
 *
 *     character|costume|pack folder
 *
 * Only the pack names matter here; the two numbers are for the reader and for
 * tools/pack_patches.py check. */
static void guest_defaults_load(const char *base) {
    char path[4096], line[512], pack[SKIN_FOLDER];
    FILE *f;
    s_guest_defaults = 0;
    snprintf(path, sizeof path, "%smods/jarkins-data/guest-defaults.txt", base);
    if (!(f = fopen(path, "r"))) {
        jarkins_log("jarkins skins: no guest default table at %s: a costume of two packs shows the last by name\n",
                path);
        return;
    }
    while (fgets(line, sizeof line, f) && s_guest_defaults < GUEST_DEFAULT_PACKS) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (sscanf(line, "%*d|%*d|%63[^\r\n]", pack) != 1) continue;
        trim(pack);
        if (!pack[0]) continue;
        snprintf(s_guest_default[s_guest_defaults], sizeof s_guest_default[0], "%s", pack);
        s_guest_defaults++;
    }
    fclose(f);
    jarkins_log("jarkins skins: %d guest costume default%s named\n", s_guest_defaults,
            s_guest_defaults == 1 ? "" : "s");
}

static int guest_pack_chosen(const char *name) {
    int i;
    for (i = 0; i < s_guest_defaults; i++)
        if (!strcmp(s_guest_default[i], name)) return 1;
    return 0;
}

static void ensure_guest_models(void) {
    static int done;
    const char *base;
    char root[4096], stock_root[4096], path[4096], from[4096], to[4096];
    char id[128];
    static GuestPackDir dirs[GUEST_PACK_DIRS];
    DIR *packs;
    struct dirent *pack;
    int dir_n = 0, restored = 0, defaulted = 0, cleared = 0, kept = 0, failed = 0, recorded, pass, i;
    if (done) return;
    base = SDL_GetBasePath();
    if (!base) return;
    snprintf(root, sizeof root, "%smods/jarkins-guests", base);
    snprintf(stock_root, sizeof stock_root, "%smods/jarkins-stock", base);
    packs = opendir(root);
    if (!packs) {
#if !defined(PSX_SDL3)
        SDL_free((void *)base);
#endif
        return;
    }
    done = 1;
    recorded = guest_state_recorded(base);
    guest_defaults_load(base);
    while ((pack = readdir(packs)) != NULL && dir_n < GUEST_PACK_DIRS) {
        if (pack->d_name[0] == '.') continue;
        snprintf(dirs[dir_n].name, sizeof dirs[dir_n].name, "%s", pack->d_name);
        snprintf(id, sizeof id, "jarkins.guest.%s", pack->d_name);
        dirs[dir_n].on = !recorded || package_enabled(base, id);
        dirs[dir_n].chosen = guest_pack_chosen(pack->d_name);
        dir_n++;
    }
    closedir(packs);
    qsort(dirs, (size_t)dir_n, sizeof dirs[0], guest_pack_dir_cmp);
    /* Two packs of one costume name the same files, so the last one read owns a
     * costume without a stock copy: the pack guest-defaults.txt names for it
     * (sorted after its costume's others), or the last by folder name when the
     * costume has no line. Pass 1 is the packs that are on: a switch that is off
     * does not put its files in, and only sets a file no switched-on pack has. */
    for (pass = 1; pass >= 0; pass--) {
        for (i = 0; i < dir_n; i++) {
            DIR *data;
            struct dirent *file;
            int known;
            if (pass == 1 && !dirs[i].on) continue;
            snprintf(path, sizeof path, "%s/%s/data", root, dirs[i].name);
            if (!(data = opendir(path))) continue;
            while ((file = readdir(data)) != NULL) {
                if (file->d_name[0] == '.') continue;
                snprintf(from, sizeof from, "%s/%s", path, file->d_name);
                if (file_size(from) < 0) continue;
                for (known = 0; known < s_guest_files; known++)
                    if (!strcmp(s_guest_file[known], file->d_name)) break;
                if (known < s_guest_files) {
                    if (pass == 1) {
                        snprintf(s_guest_owner[known], sizeof s_guest_owner[known], "%s",
                                dirs[i].name);
                        s_guest_owner_on[known] = 1;
                    }
                    continue;
                }
                if (s_guest_files >= GUEST_PACK_FILES) continue;
                snprintf(s_guest_file[s_guest_files], sizeof s_guest_file[0], "%s", file->d_name);
                snprintf(s_guest_owner[s_guest_files], sizeof s_guest_owner[0], "%s", dirs[i].name);
                /* Pass 2 only sets a file no switched-on pack names, so what it
                 * claims belongs to a pack that is off. */
                s_guest_owner_on[s_guest_files] = dirs[i].on ? 1 : 0;
                s_guest_files++;
            }
            closedir(data);
        }
    }
    /* The stock costume back, decided per costume (all its files together).
     * mods/jarkins-stock is the import's own copy of the files these packs name
     * (addon.cmake stages it), so the selector shows the guest as the import has
     * it until a card is chosen. A costume the import does not have (P2 and P3
     * exist only as packs) keeps its own pack while that pack is switched on.
     * A costume in mods/ttt1 that is neither a stock copy nor a pack's own is
     * kept as it is and saved to mods/jarkins-stock first. */
    {
        char done[GUEST_PACK_FILES][96];
        int done_n = 0;
        for (i = 0; i < s_guest_files; i++) {
            char stem[96];
            char names[32][96];
            int nnames = 0, k, j, stock_n = 0, ttt1_n = 0, on_any = 0, is_pack = 0;
            if (!guest_file_stem(s_guest_file[i], stem)) continue;
            for (j = 0; j < done_n; j++)
                if (!strcmp(done[j], stem)) break;
            if (j < done_n) continue;
            snprintf(done[done_n], sizeof done[0], "%s", stem);
            done_n++;
            /* every file of this costume a pack names, in mods/ttt1, or in stock */
            for (j = 0; j < s_guest_files; j++) {
                char other[96];
                if (!guest_file_stem(s_guest_file[j], other) || strcmp(other, stem)) continue;
                for (k = 0; k < nnames; k++)
                    if (!strcmp(names[k], s_guest_file[j])) break;
                if (k == nnames && nnames < 32)
                    snprintf(names[nnames++], sizeof names[0], "%s", s_guest_file[j]);
            }
            for (j = 0; j < 2; j++) {
                char d[4096], extra[32][96];
                int nextra;
                if (j == 0) snprintf(d, sizeof d, "%smods/ttt1", base);
                else snprintf(d, sizeof d, "%s", stock_root);
                nextra = guest_collect_stem(d, stem, extra, 32);
                for (k = 0; k < nextra; k++) {
                    int seen = 0;
                    for (int m = 0; m < nnames; m++)
                        if (!strcmp(names[m], extra[k])) { seen = 1; break; }
                    if (!seen && nnames < 32)
                        snprintf(names[nnames++], sizeof names[0], "%s", extra[k]);
                }
            }
            for (k = 0; k < nnames; k++) {
                snprintf(path, sizeof path, "%s/%s", stock_root, names[k]);
                if (file_size(path) >= 0) stock_n++;
                snprintf(to, sizeof to, "%smods/ttt1/%s", base, names[k]);
                if (file_size(to) >= 0) ttt1_n++;
            }
            is_pack = guest_is_pack_stem(base, stem);
            if (stock_n > 0) {
                /* the import's costume: put every stock file back; pack files left
                 * beside it are not part of it and go */
                for (k = 0; k < nnames; k++) {
                    snprintf(path, sizeof path, "%s/%s", stock_root, names[k]);
                    snprintf(to, sizeof to, "%smods/ttt1/%s", base, names[k]);
                    if (file_size(path) >= 0) {
                        if (copy_file(path, to)) restored++;
                        else failed++;
                    } else if (is_pack && file_size(to) >= 0) {
                        if (remove(to) == 0) cleared++;
                        else failed++;
                    }
                }
                continue;
            }
            if (ttt1_n > 0 && !is_pack) {
                /* mods/ttt1 holds the costume's own files, not a pack's: keep them
                 * as they are and save them as the stock copy. */
                for (k = 0; k < nnames; k++) {
                    snprintf(to, sizeof to, "%smods/ttt1/%s", base, names[k]);
                    if (file_size(to) >= 0 && guest_save_stock(stock_root, names[k], to)) kept++;
                }
                continue;
            }
            for (k = 0; k < s_guest_files; k++) {
                char other[96];
                if (!guest_file_stem(s_guest_file[k], other) || strcmp(other, stem)) continue;
                if (s_guest_owner_on[k]) on_any = 1;
            }
            if (on_any) {
                /* no stock copy: the costume's default pack (the last on pack); a
                 * file only a switched-off pack names leaves mods/ttt1 */
                for (k = 0; k < s_guest_files; k++) {
                    char other[96];
                    if (!guest_file_stem(s_guest_file[k], other) || strcmp(other, stem)) continue;
                    snprintf(to, sizeof to, "%smods/ttt1/%s", base, s_guest_file[k]);
                    if (!s_guest_owner_on[k]) {
                        if (file_size(to) >= 0) {
                            if (remove(to) == 0) cleared++;
                            else failed++;
                        }
                        continue;
                    }
                    snprintf(from, sizeof from, "%s/%s/data/%s", root, s_guest_owner[k], s_guest_file[k]);
                    if (copy_file(from, to)) defaulted++;
                    else failed++;
                }
            } else {
                /* no pack of this costume is on: take its files out */
                for (k = 0; k < nnames; k++) {
                    snprintf(to, sizeof to, "%smods/ttt1/%s", base, names[k]);
                    if (file_size(to) >= 0) {
                        if (remove(to) == 0) cleared++;
                        else failed++;
                    }
                }
            }
        }
    }
    jarkins_log("jarkins skins: guest costumes: %d stock file%s back, %d pack default%s, "
            "%d left out (pack switched off), %d own file%s kept%s\n",
            restored, restored == 1 ? "" : "s", defaulted, defaulted == 1 ? "" : "s",
            cleared, kept, kept == 1 ? "" : "s", failed ? ", some could not be written" : "");
#if !defined(PSX_SDL3)
    SDL_free((void *)base);
#endif
}

/* ---- guest costume cards -------------------------------------------------
 * A guest's costume is one set of model files in mods/ttt1
 * (<Guest>-TTT1-arcade-P<n>.*), so two packs of one costume cannot both be in
 * place. Every pack ships and the L1 card that is chosen installs its own:
 * mods/jarkins-data/guest-cards.txt (written by install_packs.py) says which
 *
 *     character|model prefix|card|costume|pack folder
 *
 * A card is applied once, at the character selector, when the fighter's
 * costume is confirmed and before the fight loads its model. Until a card is
 * chosen the costume holds what the launch put there.
 */
#define GUEST_CARDS 128
typedef struct {
    int character, costume;
    int enabled;                 /* the launcher has its package switched on */
    int skipped;                 /* its card was chosen while switched off */
    char prefix[24], card[SKIN_CARD], pack[SKIN_FOLDER];
} GuestCard;
static GuestCard s_guest_card[GUEST_CARDS];
static int s_guest_cards, s_guest_table;
static struct { int character, costume, row; } s_guest_done[GUEST_CARDS];
static int s_guest_done_n;

/* Whether a file in mods/ttt1 is part of this costume's set. */
static int guest_costume_file(const char *name, const char *prefix, int costume) {
    static const char model[] = "-TTT1-arcade-P";
    size_t n = strlen(prefix);
    if (strncmp(name, prefix, n) != 0 || strncmp(name + n, model, sizeof model - 1) != 0)
        return 0;
    name += n + sizeof model - 1;
    return name[0] == (char)('0' + costume) && (name[1] == '.' || name[1] == '\0');
}

static void guest_clear_costume(const char *base, const GuestCard *g) {
    char dir[4096], stock_root[4096], path[4096], stem[128];
    DIR *d;
    struct dirent *file;
    int is_pack;
    snprintf(dir, sizeof dir, "%smods/ttt1", base);
    snprintf(stock_root, sizeof stock_root, "%smods/jarkins-stock", base);
    snprintf(stem, sizeof stem, "%s-TTT1-arcade-P%d", g->prefix, g->costume);
    is_pack = guest_is_pack_stem(base, stem);
    if (!(d = opendir(dir))) return;
    while ((file = readdir(d)) != NULL) {
        if (!guest_costume_file(file->d_name, g->prefix, g->costume)) continue;
        snprintf(path, sizeof path, "%s/%s", dir, file->d_name);
        /* The costume's own files are kept before a card's pack takes their place:
         * the whole costume is checked against the packs, not one file. */
        if (!is_pack)
            guest_save_stock(stock_root, file->d_name, path);
        remove(path);
    }
    closedir(d);
}

/* Puts the card's pack where the guest looks its costume up. */
static int guest_install_card(const char *base, const GuestCard *g) {
    char dir[4096], from[4096], to[4096];
    DIR *d;
    struct dirent *file;
    int copied = 0, failed = 0;
    guest_clear_costume(base, g);
    snprintf(dir, sizeof dir, "%smods/jarkins-guests/%s/data", base, g->pack);
    if (!(d = opendir(dir))) {
        jarkins_log("jarkins skins: %s costume %d: %s is not installed; its card does nothing\n",
                g->prefix, g->costume, g->pack);
        return 0;
    }
    while ((file = readdir(d)) != NULL) {
        if (file->d_name[0] == '.') continue;
        snprintf(from, sizeof from, "%s/%s", dir, file->d_name);
        if (file_size(from) < 0) continue;
        snprintf(to, sizeof to, "%smods/ttt1/%s", base, file->d_name);
        if (copy_file(from, to)) copied++;
        else failed++;
    }
    closedir(d);
    jarkins_log("jarkins skins: %s costume %d <- %s (card \"%s\", %d file%s%s)\n",
            g->prefix, g->costume, g->pack, g->card, copied,
            copied == 1 ? "" : "s", failed ? ", some could not be written" : "");
    return copied > 0 && !failed;
}

/* Puts back the files a costume had at launch: the import's own copy, or the
 * costume's own pack for one the import does not have. */
static int guest_restore_costume(const char *base, const GuestCard *g) {
    char stock[4096], from[4096], to[4096];
    int i, restored = 0;
    for (i = 0; i < s_guest_files; i++) {
        if (!guest_costume_file(s_guest_file[i], g->prefix, g->costume)) continue;
        snprintf(to, sizeof to, "%smods/ttt1/%s", base, s_guest_file[i]);
        snprintf(stock, sizeof stock, "%smods/jarkins-stock/%s", base, s_guest_file[i]);
        if (file_size(stock) >= 0) {
            if (copy_file(stock, to)) restored++;
        } else {
            snprintf(from, sizeof from, "%smods/jarkins-guests/%s/data/%s", base,
                    s_guest_owner[i], s_guest_file[i]);
            if (copy_file(from, to)) restored++;
        }
    }
    return restored;
}

static int guest_applied(int character, int costume) {
    int i;
    for (i = 0; i < s_guest_done_n; i++)
        if (s_guest_done[i].character == character && s_guest_done[i].costume == costume)
            return s_guest_done[i].row;
    return -1;
}

static void guest_note(int character, int costume, int row) {
    int i;
    for (i = 0; i < s_guest_done_n; i++)
        if (s_guest_done[i].character == character && s_guest_done[i].costume == costume) {
            s_guest_done[i].row = row;
            return;
        }
    if (s_guest_done_n < GUEST_CARDS) {
        s_guest_done[s_guest_done_n].character = character;
        s_guest_done[s_guest_done_n].costume = costume;
        s_guest_done[s_guest_done_n].row = row;
        s_guest_done_n++;
    }
}

static void guest_cards_load(const char *base) {
    char path[4096], line[512], id[128];
    FILE *f;
    int recorded = guest_state_recorded(base);
    s_guest_table = 1;
    snprintf(path, sizeof path, "%smods/jarkins-data/guest-cards.txt", base);
    if (!(f = fopen(path, "r"))) {
        jarkins_log("jarkins skins: no guest card table at %s\n", path);
        return;
    }
    while (fgets(line, sizeof line, f) && s_guest_cards < GUEST_CARDS) {
        GuestCard *g = &s_guest_card[s_guest_cards];
        int character = -1, costume = 0;
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        memset(g, 0, sizeof *g);
        if (sscanf(line, "%d|%23[^|]|%39[^|]|%d|%63[^\r\n]",
                   &character, g->prefix, g->card, &costume, g->pack) != 5)
            continue;
        trim(g->card); trim(g->pack); trim(g->prefix);
        if (character < 23 || costume < 1 || costume > 3 || !g->card[0] || !g->pack[0])
            continue;
        g->character = character;
        g->costume = costume;
        snprintf(id, sizeof id, "jarkins.guest.%s", g->pack);
        g->enabled = !recorded || package_enabled(base, id);
        s_guest_cards++;
    }
    fclose(f);
    jarkins_log("jarkins skins: %d guest card%s name a costume\n", s_guest_cards,
            s_guest_cards == 1 ? "" : "s");
}

/* ---- a guest's own costume keys ------------------------------------------
 * mods/jarkins-data/guest-keys.txt, one card per key:
 *
 *     character|key|card (a line of guest-cards.txt) or stock N
 *
 * A key pressed under a player's cursor picks that card for that player, and
 * the fight reads the pack itself where the model loads (src/tekken3_ttt1_mod.c,
 * jarkins_guest_key_dir): the card is never installed, so both seats keep a
 * card of one costume, and a stock key keeps the launch files. The press stays
 * the game's own - no button is handed back to the selector, which is what took
 * a pick away when a card sat on punch. The first key pressed for a fighter
 * holds until the cursor names another, so the confirm cannot take it away. */
#define GUEST_KEYS 64
typedef struct { int character, key, costume, row; char prefix[24]; } GuestKey;
static GuestKey s_key[GUEST_KEYS];
static int s_key_n, s_guest_keys, s_key_was_selecting;
static char s_guest_base[4096];
static int s_key_character[2] = { -1, -1 }, s_key_row[2] = { -1, -1 }, s_key_costume[2];
static char s_key_prefix[2][24];
static uint16_t s_key_mask[2];
/* The L1 gallery card each player's fighter was confirmed with, and the pack its
 * files are read from. Installing the card's files in mods/ttt1 is not enough on
 * its own: the fight reads its model at the loading screen, and the tick that
 * installs the card can come after that, so a card that is not the costume's
 * launch default was drawn as the default (CHECKERED SUIT came out as JOKER
 * 2019). The model loader reads a pack directory where it loads the model
 * (jarkins_guest_key_dir), so the card's pack is named here as a key's is. */
static int s_card_character[2] = { -1, -1 };
static char s_card_prefix[2][24], s_card_pack[2][SKIN_FOLDER];
static int s_key_filed[2];
static uint16_t s_key_pad[2] = { 0xffff, 0xffff };

static const struct { const char *name; int key; } guest_key_names[] = {
    { "square", 0x8000 }, { "triangle", 0x1000 }, { "cross", 0x4000 },
    { "circle", 0x2000 }, { "start", 0x0008 }
};

static int guest_key_mask(const char *name) {
    size_t i;
    for (i = 0; i < sizeof guest_key_names / sizeof guest_key_names[0]; i++)
        if (!strcmp(name, guest_key_names[i].name)) return guest_key_names[i].key;
    return 0;
}

static void guest_keys_load(const char *base) {
    char path[4096], line[512], key[32], value[64];
    FILE *f;
    int character, i;
    s_guest_keys = 1;
    snprintf(path, sizeof path, "%smods/jarkins-data/guest-keys.txt", base);
    if (!(f = fopen(path, "r"))) {
        jarkins_log("jarkins skins: no guest key table at %s\n", path);
        return;
    }
    while (fgets(line, sizeof line, f) && s_key_n < GUEST_KEYS) {
        int mask, costume = 0, row = -1, n = 0;
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (sscanf(line, "%d|%31[^|]|%63[^\r\n]%n", &character, key, value, &n) != 3 || !n)
            continue;
        trim(key); trim(value);
        if (character < 23 || !(mask = guest_key_mask(key))) continue;
        if (!strncmp(value, "stock ", 6)) {
            costume = atoi(value + 6);
            if (costume < 1 || costume > 3) continue;
        } else {
            for (i = 0; i < s_guest_cards; i++)
                if (s_guest_card[i].character == character && !strcmp(s_guest_card[i].card, value)) {
                    row = i;
                    costume = s_guest_card[i].costume;
                    break;
                }
            if (row < 0) {
                jarkins_log("jarkins skins: guest key %s names no card \"%s\" for %d\n",
                        key, value, character);
                continue;
            }
        }
        /* The guest's model prefix ("Kazuya" out of "Kazuya-TTT1-arcade-P1"),
         * so a pick names the fighter it is for when the model is read. */
        for (i = 0; i < s_guest_cards; i++)
            if (s_guest_card[i].character == character) {
                snprintf(s_key[s_key_n].prefix, sizeof s_key[s_key_n].prefix, "%s",
                        s_guest_card[i].prefix);
                break;
            }
        if (!s_key[s_key_n].prefix[0]) continue;
        for (i = 0; i < s_key_n; i++)
            if (s_key[i].character == character && s_key[i].key == mask) break;
        if (i < s_key_n) continue;                     /* one card per key */
        s_key[s_key_n].character = character;
        s_key[s_key_n].key = mask;
        s_key[s_key_n].costume = costume;
        s_key[s_key_n].row = row;
        s_key_n++;
    }
    fclose(f);
    jarkins_log("jarkins skins: %d guest costume key%s\n", s_key_n, s_key_n == 1 ? "" : "s");
}

/* Every one of the six keys picks whenever a guest is under the cursor, the
 * slot's state included: a key is never refused for having chosen already. The
 * one press that is not a pick is the one that confirms the fighter - square or
 * cross taking the slot out of choosing - and its card must not replace the one
 * another key picked; guest_key_poll reads that press and puts the pick back. */
static int guest_key_take(int player, int character, uint16_t edges) {
    int i;
    for (i = 0; i < s_key_n; i++) {
        GuestKey *k = &s_key[i];
        int changed;
        if (k->character != character || !(edges & (uint16_t)k->key)) continue;
        if (k->row >= 0 && !s_guest_card[k->row].enabled) {
            jarkins_log("jarkins skins: %s is switched off; its key installs nothing\n",
                    s_guest_card[k->row].pack);
            return 1;
        }
        changed = s_key_row[player] != k->row || s_key_costume[player] != k->costume;
        s_key_character[player] = character;
        s_key_row[player] = k->row;
        s_key_costume[player] = k->costume;
        s_key_mask[player] = (uint16_t)k->key;
        s_key_filed[player] = 0;
        snprintf(s_key_prefix[player], sizeof s_key_prefix[player], "%s", k->prefix);
        if (changed)
            jarkins_log("jarkins skins: P%d guest %d: %s (costume %d, %s)\n", player + 1,
                    character, k->row >= 0 ? s_guest_card[k->row].card : "the launch files",
                    k->costume, k->row >= 0 ? s_guest_card[k->row].pack : "read where it fights");
        return 1;
    }
    return 0;
}

/* VS BATTLE SELECT (screen 10: VS, Team Battle, Quick Select's Practice, Tekken
 * Ball) keeps the player blocks at 0x800b8d70 + 172 * player, not at the Arcade
 * grid's 0x8011864c: +0 state (3 choosing, 4 chosen, 12 handicap taken), +8
 * column, +12 row. The fighter under the cursor is the grid's own table
 * (src/tekken3_ttt1_roster.c). */
enum { GUEST_SCREEN = 0x800ae204u, GUEST_VS_BLOCKS = 0x800b8d70u, GUEST_VS_STRIDE = 172,
       GUEST_VS_CHOOSING = 3, GUEST_VS_CHOSEN = 4, GUEST_VS_HANDICAP = 12 };
/* Weak: an Expanded without its TTT1 roster has no grid table. */
extern unsigned tekken3_ttt1_grid_character(unsigned cell) __attribute__((weak));
static int guest_vs_grid(void) { return psx_mod_read_half(GUEST_SCREEN) == 10; }
/* The VS grid block's state of the slot, reported as the Arcade grid reports it
 * (1 choosing, 3 the CPU choosing, anything else has chosen): VS choosing (3) is
 * 1, chosen (4) and the handicap taken (12) are 0. */
static unsigned guest_vs_state(int player) {
    unsigned state = psx_mod_read_word(GUEST_VS_BLOCKS + (unsigned)player * GUEST_VS_STRIDE) & 0xffffu;
    if (state == GUEST_VS_CHOOSING) return 1u;
    if (state == GUEST_VS_CHOSEN || state == GUEST_VS_HANDICAP) return 0u;
    return state;
}
/* The fighter under the VS grid's cursor for that slot, -1 when the block is
 * not choosing or has chosen (the grid is still opening, a team's members, the
 * CPU's quick pick) or the grid table is not in this Expanded. */
static int guest_vs_cursor(int player) {
    uint32_t block = GUEST_VS_BLOCKS + (uint32_t)player * GUEST_VS_STRIDE;
    unsigned state = psx_mod_read_word(block) & 0xffffu;
    unsigned x = psx_mod_read_word(block + 8), y = psx_mod_read_word(block + 12);
    if ((state != GUEST_VS_CHOOSING && state != GUEST_VS_CHOSEN) || x >= 7 || y >= 4 ||
            !tekken3_ttt1_grid_character)
        return -1;
    return (int)tekken3_ttt1_grid_character(y * 7u + x);
}
/* The slot's own state (src/tekken3_native_moves.c, confirmed): 1 choosing,
 * 3 the CPU choosing; anything else has chosen. A press that takes it out of
 * those two is the game's confirm. */
static unsigned guest_slot_state(int player) {
    if (guest_vs_grid()) return guest_vs_state(player);
    return psx_mod_read_word(0x8011864cu + (unsigned)player * 0x7c);
}
static int guest_choosing(unsigned state) { return state == 1 || state == 3; }

/* The pick in hand, kept while a square or cross press may turn out to be the
 * confirm: the game can read the pad before this tick does, so the change of
 * state is sometimes only seen on the next one. */
typedef struct { uint16_t mask; int character, row, costume; char prefix[24]; } GuestPick;
static GuestPick s_key_saved[2];
static unsigned s_key_state[2] = { 0xffffffffu, 0xffffffffu };

static void guest_key_clear(int player) {
    s_key_character[player] = -1;
    s_key_row[player] = -1;
    s_key_costume[player] = 0;
    s_key_mask[player] = 0;
    s_key_filed[player] = 0;
    s_key_prefix[player][0] = 0;
    s_key_saved[player].character = -1;
}

static void guest_key_save(int player) {
    s_key_saved[player].mask = s_key_mask[player];
    s_key_saved[player].character = s_key_character[player];
    s_key_saved[player].row = s_key_row[player];
    s_key_saved[player].costume = s_key_costume[player];
    snprintf(s_key_saved[player].prefix, sizeof s_key_saved[player].prefix, "%s",
            s_key_prefix[player]);
}

static void guest_key_restore(int player) {
    s_key_character[player] = s_key_saved[player].character;
    s_key_row[player] = s_key_saved[player].row;
    s_key_costume[player] = s_key_saved[player].costume;
    s_key_mask[player] = s_key_saved[player].mask;
    s_key_filed[player] = 0;
    snprintf(s_key_prefix[player], sizeof s_key_prefix[player], "%s", s_key_saved[player].prefix);
    jarkins_log("jarkins skins: P%d guest %d: the confirm kept %s (costume %d, %s)\n",
            player + 1, s_key_character[player],
            s_key_row[player] >= 0 ? s_guest_card[s_key_row[player]].card : "the launch files",
            s_key_costume[player],
            s_key_row[player] >= 0 ? s_guest_card[s_key_row[player]].pack : "read where it fights");
}

/* The one place that decides a square or cross press was the confirm: it is the
 * press the slot stops choosing with. Start is a key of its own here and is never
 * read as the confirm. The card in hand is saved when such a press arrives and
 * put back the tick the slot stops choosing - that one when the game read the pad
 * before it, the next when it read it after. A press that leaves the slot
 * choosing was a pick, and its saved card is dropped. Returns 1 when the press in
 * hand is the confirm and so must not take a card. */
static int guest_confirm_press(int player, uint16_t edges, unsigned prev, unsigned state,
        int had) {
    int press = (edges & (0x8000 | 0x4000)) != 0;   /* square or cross */
    int stopped = guest_choosing(prev) && !guest_choosing(state);
    int held = s_key_saved[player].character >= 0;  /* a press is in flight */
    if (had && press && (stopped || guest_choosing(state))) {
        guest_key_save(player);                     /* the card it must not take */
        held = 1;
    } else if (!stopped) {
        s_key_saved[player].character = -1;         /* it was a pick: nothing to put back */
    }
    if (!stopped || !held) return 0;
    s_key_saved[player].character = -1;             /* resolved: the press confirmed */
    guest_key_restore(player);
    return press;
}

/* TMST's Skin Selector reads the pad itself and sets view.visible to 0; the press
 * it makes for the chosen row (square for a LEGACY row, for one) is the row's,
 * not a guest key, so the keys stay quiet while it is on. Weak: an Expanded
 * without that function has no selector to stay quiet for. */
extern int tmst_skins_on(void) __attribute__((weak));

/* Reads the pad itself (sio.h): the keys are the add-on's, so nothing of the
 * game's is taken and nothing is given back. A pick is kept until a new select
 * opens - the model is read after the selector is gone, and the cursor leaving
 * the fighter (or its portrait byte reading the shared guest) must not take the
 * card with it. */
static void guest_key_poll(void) {
    int player;
    if (tmst_skins_on && tmst_skins_on()) return;
    if (!tekken3_outfits_selecting()) {
        s_key_pad[0] = s_key_pad[1] = 0xffff;
        s_key_state[0] = s_key_state[1] = 0xffffffffu;
        s_key_was_selecting = 0;
        return;
    }
    if (!s_key_was_selecting) {                  /* a new select: no picks yet */
        s_key_was_selecting = 1;
        guest_key_clear(0);
        guest_key_clear(1);
        s_key_state[0] = s_key_state[1] = 0xffffffffu;
    }
    for (player = 0; player < 2; player++) {
        Tekken3OutfitView v = tekken3_outfits_view(player);
        uint16_t pad = sio_get_pad_buttons_slot(player);
        uint16_t edges = (uint16_t)(s_key_pad[player] & (uint16_t)~pad);
        unsigned state = guest_slot_state(player), prev = s_key_state[player];
        int character = v.character, live = v.visible;
        s_key_pad[player] = pad;
        s_key_state[player] = state;
        /* On the VS grid the outfits layer does not name the fighter under the
         * cursor: every guest holds the stock "guest" portrait, and a slot whose
         * pad another pad plays (VS+ with no second pad: port 2 reads disconnected
         * every frame) is not visible. The grid's own block names the fighter and
         * its state says whether the slot is choosing or has chosen. */
        if (guest_vs_grid()) {
            character = guest_vs_cursor(player);
            live = character >= 0;
        }
        if (!live || character < 23) continue;
        /* Nothing resets the pick here: it belongs to the fighter it was made
         * for (the model loader asks with that fighter's prefix), so the cursor
         * moving on - which it does the moment the slot chooses - cannot take
         * the card away before the fight reads the model. A new select clears it.
         * The confirm press is the only press that is not a pick: everything else
         * picks whenever a guest is under the cursor, before or after choosing. */
        if (guest_confirm_press(player, edges, prev, state,
                    s_key_row[player] >= 0 && s_key_character[player] == character))
            continue;
        /* The gallery's card is the player's own choice and locks the fighter;
         * L1 is how a player picks by name. */
        if (v.locked || v.menu || tekken3_outfits_card_chosen(player) || !edges) continue;
        if (!guest_key_take(player, character, edges) && (edges & 0xF808))
            jarkins_log("jarkins skins: P%d key edge %04X on guest %d took no card (state %u)\n",
                    player + 1, (unsigned)edges, character, state);
    }
}

/* The costume a guest's key picked for this player (1..3, 0 none), and the pack
 * its files are read from: NULL when the key named the launch files. Weak-linked
 * by the model loader (src/tekken3_ttt1_mod.c), which passes the prefix it is
 * reading ("Kazuya-TTT1"): a pick only applies to the fighter it was made for. */
static int key_prefix_matches(int player, const char *prefix) {
    if (player < 0 || player > 1 || !prefix || !s_key_prefix[player][0]) return 0;
    if (strncmp(prefix, s_key_prefix[player], strlen(s_key_prefix[player]))) return 0;
    s_key_filed[player] = 1;      /* this fight's model is wearing the pick */
    return 1;
}

int jarkins_guest_key_costume(int player, const char *prefix) {
    return key_prefix_matches(player, prefix) ? s_key_costume[player] : 0;
}

const char *jarkins_guest_key_dir(int player, const char *prefix) {
    static char dir[2][4096];
    if (player < 0 || player > 1 || !s_guest_base[0]) return NULL;
    if (s_key_row[player] >= 0 && key_prefix_matches(player, prefix)) {
        snprintf(dir[player], sizeof dir[player], "%smods/jarkins-guests/%s/data",
                s_guest_base, s_guest_card[s_key_row[player]].pack);
        return dir[player];
    }
    /* The card the gallery confirmed, read the same way: the files in mods/ttt1
     * may not be this card's yet when the model is loaded. */
    if (s_card_character[player] < 0 || !prefix || !s_card_prefix[player][0]) return NULL;
    if (strncmp(prefix, s_card_prefix[player], strlen(s_card_prefix[player]))) return NULL;
    snprintf(dir[player], sizeof dir[player], "%smods/jarkins-guests/%s/data",
            s_guest_base, s_card_pack[player]);
    return dir[player];
}

/* The card's pack for this player, or none: read by the model loader from any
 * screen, so it is kept up to date before the loading screen loads the model. */
static void guest_card_note(int player, const GuestCard *g) {
    if (player < 0 || player > 1) return;
    if (!g || !g->enabled) {
        s_card_character[player] = -1;
        s_card_prefix[player][0] = s_card_pack[player][0] = 0;
        return;
    }
    if (s_card_character[player] == g->character && !strcmp(s_card_pack[player], g->pack)) return;
    s_card_character[player] = g->character;
    snprintf(s_card_prefix[player], sizeof s_card_prefix[player], "%s", g->prefix);
    snprintf(s_card_pack[player], sizeof s_card_pack[player], "%s", g->pack);
    /* Its files changed under the guest: without this the model read for the
     * previous card of the costume stays. */
    if (tekken3_guest_costume_files_changed)
        tekken3_guest_costume_files_changed((unsigned)player);
}


/* ---- a guest's triangle plate, drawn in the punch family ------------------
 * A guest wears the game's own costume word (its third slot), so the HUD draws
 * its name plate in the gold CLUT however the key picked it - and writing that
 * word is not an option: the model loader reads it too, which is what turned a
 * keyed Kazuya into stock 1 on Jin's voice lines. The three stock families are
 * resident at once (red 7F10/7F11 at 256/272,508; blue 7F12/7F13 at 288/304;
 * gold 7F14/7F15 at 320/336), so the plate is repointed instead: the prim's CLUT
 * word moves from gold to red and nothing else changes - no palette write, no
 * costume word, no model, no voice. Only a player whose guest key was TRIANGLE
 * is touched, and only on a gold plate of theirs. */
enum { GUEST_PLATE_SITES=8, GUEST_PLATE_SCAN_FROM=0x800C0000, GUEST_PLATE_SCAN_TO=0x800E0000,
       GUEST_PLATE_SLICE=2048 };
static uint32_t guest_plate_site[GUEST_PLATE_SITES];
static unsigned guest_plate_side[GUEST_PLATE_SITES];
static uint32_t guest_plate_sweep=GUEST_PLATE_SCAN_FROM;
static int guest_plate_told[2];

static int guest_plate_wanted(int player) {
    return player >= 0 && player <= 1 && (s_key_mask[player] & 0x1000) != 0;
}
/* A name-plate prim: in the plate's band (y 60..84) and reading one of the six
 * plate CLUTs. The side is whatever its x puts it on, as the HUD draws it. */
static int guest_plate_prim(uint32_t at, unsigned *side) {
    uint32_t xy = psx_mod_read_word(at + 4);
    unsigned y = (xy >> 16) & 0xFFu, x = xy & 0xFFFFu, clut = psx_mod_read_word(at + 8) >> 16;
    if (y < 60u || y > 84u) return 0;
    if (clut < 0x7F10u || clut > 0x7F15u) return 0;
    *side = x < 128u ? 0u : 1u;
    return 1;
}
static void guest_plate_patch(void) {
    unsigned i;
    for (i = 0; i < GUEST_PLATE_SITES; i++) {
        uint32_t at = guest_plate_site[i], w;
        unsigned side = guest_plate_side[i], clut;
        if (!at || !guest_plate_wanted((int)side)) continue;
        if (!guest_plate_prim(at, &side)) continue;
        guest_plate_side[i] = side;
        w = psx_mod_read_word(at + 8);
        clut = w >> 16;
        if (clut == 0x7F12u) {          /* blue: the kick family, left alone */
            continue;
        } else if (clut == 0x7F14u) {
            psx_mod_write_word(at + 8, (0x7F10u << 16) | (w & 0xFFFFu));
            clut = 0x7F10u;
        } else if (clut == 0x7F15u) {
            psx_mod_write_word(at + 8, (0x7F11u << 16) | (w & 0xFFFFu));
            clut = 0x7F11u;
        }
        if (!guest_plate_told[side]) {
            guest_plate_told[side] = 1;
            jarkins_log("jarkins skins: P%u guest triangle plate -> red (clut %04X at %08X)\n",
                    side + 1, clut, at);
        }
    }
}
/* Called from the guest tick (once per guest package a frame): patch the prims
 * already known, then take a slice of the packet area - the plates are rebuilt
 * at the start of a round, and the sweep finds their new address. */
static void guest_plate_tick(void) {
    unsigned i;
    int any = 0;
    for (i = 0; i < 2; i++) if (guest_plate_wanted((int)i)) any = 1;
    if (!any) return;
    if (!psx_mod_game_started()) return;
    guest_plate_patch();
    for (i = 0; i < GUEST_PLATE_SLICE; i++) {
        uint32_t at = guest_plate_sweep;
        unsigned side, s, taken = 0;
        guest_plate_sweep += 4;
        if (guest_plate_sweep >= GUEST_PLATE_SCAN_TO) guest_plate_sweep = GUEST_PLATE_SCAN_FROM;
        if (!guest_plate_prim(at, &side)) continue;
        for (s = 0; s < GUEST_PLATE_SITES; s++)
            if (guest_plate_site[s] == at) { guest_plate_side[s] = side; taken = 1; break; }
        if (taken) continue;
        for (s = 0; s < GUEST_PLATE_SITES; s++)
            if (!guest_plate_site[s]) { guest_plate_site[s] = at; guest_plate_side[s] = side; break; }
    }
    guest_plate_patch();
}

/* The card each confirmed fighter chose in the L1 gallery, at the selector: the
 * costume it names goes into mods/ttt1 before the fight loads it. A costume
 * bind pressed without the gallery chooses no card (the entry the menu would
 * list by default is not one), so the guest keeps the files the launch put
 * there: the stock costume for a costume the import has, its own pack for one
 * it does not. A costume a card put a pack in earlier this session gets those
 * launch files back the next time the fighter is picked without one.
 * Registered per guest package, so it runs while any of them is switched on. */
void jarkins_guest_tick(void) {
    uint32_t state;
    int player, i, wanted[2];
    if (!s_guest_base[0]) {
        const char *path = SDL_GetBasePath();
        if (!path) return;
        snprintf(s_guest_base, sizeof s_guest_base, "%s", path);
#if !defined(PSX_SDL3)
        SDL_free((void *)path);
#endif
    }
    if (!s_guest_table) guest_cards_load(s_guest_base);
    if (!s_guest_keys) guest_keys_load(s_guest_base);
    /* Runs in every mode, and keeps to itself unless the selector is open. */
    guest_key_poll();
    /* A guest keyed on TRIANGLE keeps the gold word but draws red (see above). */
    guest_plate_tick();
    state = psx_mod_read_word(0x800ae204u);
    if (!s_guest_cards) return;
    for (player = 0; player < 2; player++) wanted[player] = -1;
    for (player = 1; player >= 0; player--) {
        Tekken3OutfitView v = tekken3_outfits_view(player);
        if (v.character < 23 || !v.name || !v.locked ||
                !tekken3_outfits_card_chosen(player)) continue;
        for (i = 0; i < s_guest_cards; i++)
            if (s_guest_card[i].character == v.character && !strcmp(s_guest_card[i].card, v.name)) {
                wanted[player] = i;
                break;
            }
    }
    /* From the moment the card is chosen, not only at the loading screen: the
     * model is read there, and the pack must be named before it is. */
    for (player = 0; player < 2; player++)
        guest_card_note(player, wanted[player] >= 0 ? &s_guest_card[wanted[player]] : NULL);
    if (state != 9 && state != 10) return;
    for (player = 1; player >= 0; player--) {
        Tekken3OutfitView v = tekken3_outfits_view(player);
        GuestCard *g;
        if (v.character < 23 || !v.name || !v.locked) continue;
        if (wanted[player] >= 0) {
            g = &s_guest_card[wanted[player]];
            if (!g->enabled) {
                if (!g->skipped)
                    jarkins_log("jarkins skins: %s is switched off; its card installs nothing\n",
                            g->pack);
                g->skipped = 1;
                continue;
            }
            if (guest_applied(g->character, g->costume) != wanted[player] && guest_install_card(s_guest_base, g)) {
                guest_note(g->character, g->costume, wanted[player]);
                /* Its files changed under the guest: without this the fight keeps
                 * the costume it loaded for that slot, so two cards of one costume
                 * show the first one whatever was chosen. */
                if (tekken3_guest_costume_files_changed)
                    tekken3_guest_costume_files_changed((unsigned)player);
            }
            continue;
        }
        for (i = 0; i < s_guest_done_n; i++) {
            int other, taken = 0;
            if (s_guest_done[i].row < 0 || s_guest_done[i].character != v.character) continue;
            for (other = 0; other < 2; other++)
                if (wanted[other] >= 0 && s_guest_card[wanted[other]].character == v.character &&
                        s_guest_card[wanted[other]].costume == s_guest_done[i].costume)
                    taken = 1;
            if (taken) continue;
            g = &s_guest_card[s_guest_done[i].row];
            s_guest_done[i].row = -1;
            if (guest_restore_costume(s_guest_base, g) > 0) {
                jarkins_log("jarkins skins: %s costume %d <- the launch files back (no card chosen)\n",
                        g->prefix, g->costume);
                if (tekken3_guest_costume_files_changed)
                    tekken3_guest_costume_files_changed((unsigned)player);
            }
        }
    }
}

/* Per vblank, for each slot that has packs: load the pack the chosen card asks
 * for, and paint the slot for the players whose card is one of ours. The stock
 * cards of the slot keep the game's own rule - they are listed only while the
 * slot really holds a pack (the renderer sets that), so nothing here touches
 * availability. */
static void jarkins_skins_tick(void) {
    int slot;

    ensure_guest_models();
    /* Also from here, not only from the guest packages' own plugins: the
     * launcher's state.toml does not list them until it saves, and then no
     * guest plugin is in the plan at all. */
    jarkins_guest_tick();

    for (slot = 0; slot < SKIN_SLOTS; slot++) {
        int first, second, want, conflict, forced_mask;
        char dir[1024];

        if (!s_installed[slot]) continue;
        first = pack_for_player(slot, 0);
        second = pack_for_player(slot, 1);
        if (first < 0 && second < 0) {
            /* No card is named at all - menus, round transitions, the attract
             * demo. That is not a card being un-chosen: keep the pack the last
             * chosen card asked for, or the slot swaps back to stock between
             * rounds and the fight draws stock clothes. */
            want = s_want[slot];
            /* A selection that never took one of this slot's cards names no pack
             * (pack_for_player has already dropped a latch the player replaced),
             * so the stock costume is drawn and no pack dresses it. In a fresh
             * selection for another fighter, a pack from the last fight must not
             * stay in this slot either. */
            int selecting = 0, this_fighter = 0;
            for (int p = 0; p < 2; p++) {
                Tekken3OutfitView v = tekken3_outfits_view(p);
                if (!v.visible) continue;
                selecting = 1;
                if (v.character != skin_characters[slot]) continue;
                this_fighter = 1;
                if (!tekken3_outfits_card_chosen(p) && !v.locked) { want = -1; break; }
            }
            if (selecting && !this_fighter) want = -1;
        } else {
            want = first >= 0 ? first : second;
        }
        s_want[slot] = want;
        conflict = first >= 0 && second >= 0 && first != second;
        /* One atlas per slot: when the two ask for different packs only
         * player 1's is loaded, so only player 1 wears it. */
        forced_mask = (first >= 0 && first == want ? 1 : 0) |
                      (second >= 0 && second == want ? 2 : 0);
        if (forced_mask != s_forced[slot]) {
            tekken3_outfits_force_skin(slot, forced_mask);
            s_forced[slot] = forced_mask;
        }
        if (!s_stock_saved[slot]) {
            snprintf(s_stock[slot], sizeof s_stock[slot], "%s", gl_renderer_character_texture_pack(slot));
            s_stock_saved[slot] = 1;
        }
        if (want >= 0) {
            if (!pack_dir(dir, sizeof dir, s_pack[want].folder)) continue;
        } else {
            snprintf(dir, sizeof dir, "%s", s_stock[slot]);
        }
        /* The game's own outfit code points the slot back at nothing whenever it
         * rebuilds the stock card list - with every stock pack switched off, that
         * is often, and the pack ends up loaded into nothing. Hold our folder in
         * the slot every vblank instead of trusting the bookkeeping. */
        if (want == s_loaded[slot] &&
                !strcmp(gl_renderer_character_texture_pack(slot), dir)) continue;
        gl_renderer_set_character_texture_pack(slot, dir);
        /* 0 while the GL context is not current: the next vblank retries. */
        if (!gl_renderer_reload_character_texture_pack(slot)) continue;
        s_loaded[slot] = want;
        if (want >= 0)
            jarkins_log("jarkins skins: slot %d <- %s (card \"%s\")%s\n", slot,
                    s_pack[want].folder, s_pack[want].card,
                    conflict ? "; both players asked for different packs of this fighter, player 1's is loaded"
                             : "");
        else
            jarkins_log("jarkins skins: slot %d <- the stock pack again (%s)\n", slot, s_stock[slot]);
    }
    /* Every five seconds, what the loaded packs actually painted. A pack whose
     * tile records do not describe this game's textures loads without an error
     * and then draws nothing, which looks exactly like the card doing nothing. */
    {
        static uint32_t last_ms, seen[SKIN_SLOTS];
        uint32_t now = (uint32_t)SDL_GetTicks();
        if (!last_ms) last_ms = now ? now : 1;
        if (now - last_ms >= 5000) {
            for (slot = 0; slot < SKIN_SLOTS; slot++) {
                uint32_t draws;
                if (s_loaded[slot] < 0) continue;
                draws = gl_renderer_character_texture_pack_draws(slot);
                if (draws < seen[slot]) seen[slot] = 0;
                jarkins_log("jarkins skins: slot %d %s: %d costume tiles loaded, %u piece%s drawn "
                        "in the last %u ms\n", slot, s_pack[s_loaded[slot]].folder,
                        gl_renderer_character_texture_pack_tiles(slot), draws - seen[slot],
                        draws - seen[slot] == 1 ? "" : "s", now - last_ms);
                seen[slot] = draws;
            }
            last_ms = now;
        }
    }
}

/* Whether the card this player chose is one of the packs, for that fighter. The engine's
 * native models read it (src/tekken3_native_moves.c, start_model): a costume whose stock
 * model a pack cannot paint draws its TTT1 model instead, and a stock card keeps the
 * stock one. */
int jarkins_skins_pack_card(int player, int character) {
    int slot, asked;
    for (slot = 0; slot < SKIN_SLOTS; slot++) {
        if (skin_characters[slot] != character) continue;
        asked = pack_for_player(slot, player) >= 0;
        /* The card the gallery showed is gone by the time the fight loads its model (its
         * view reads ORIGINAL then): the pack the slot was last given stands for it. */
        if (!asked) asked = s_want[slot] >= 0 && (s_forced[slot] & (1 << (player & 1))) != 0;
        {
            static int said[2] = {-1, -1};
            if (said[player & 1] != asked) {
                said[player & 1] = asked;
                jarkins_log("jarkins skins: %s the pack card of fighter %d, player %d (slot %d, want %d, "
                        "loaded %d)\n", asked ? "yes" : "no", character, player, slot, s_want[slot],
                        s_loaded[slot]);
            }
        }
        return asked;
    }
    return 0;
}

/* The cabinet key a pack's tiles describe (skin.txt's `model`), for the card this player
 * chose on that fighter: 3 is circle, whose TTT1 model is not the one the game's costume
 * word alone draws. The engine gives the fight that key so it builds the model the pack's
 * mapping.bin was cut for (src/tekken3_native_moves.c, pack_card_costume); -1 keeps the
 * game's own choice. */
/* The pack index for a slot's card this player chose, or the pack the slot was last given when
 * the gallery's card is already gone (the fight loads after the selection ends). */
static int card_pack(int slot, int player) {
    int want = pack_for_player(slot, player);
    if (want < 0 && (s_forced[slot] & (1 << (player & 1)))) want = s_want[slot];
    return want;
}

int jarkins_skins_pack_model(int player, int character) {
    int slot, want;
    for (slot = 0; slot < SKIN_SLOTS; slot++) {
        if (skin_characters[slot] != character) continue;
        want = card_pack(slot, player);
        return want >= 0 ? s_pack[want].model : -1;
    }
    return -1;
}

/* The sword glow colours a pack names (skin.txt `glow <dim> <bright>`, 0xRRGGBB), for the
 * card this player chose on that fighter: 1 and the two colours (r, g, b) when the pack
 * names a glow, 0 when it names none and the engine keeps its own. The engine's sword
 * glow reads it (src/tekken3_ttt1_mod.c, sword_glow_costume_colour). */
int jarkins_skins_pack_glow(int player, int character, uint8_t dim[3], uint8_t bright[3]) {
    int slot, want;
    for (slot = 0; slot < SKIN_SLOTS; slot++) {
        if (skin_characters[slot] != character) continue;
        want = card_pack(slot, player);
        if (want < 0 || !s_pack[want].glow) return 0;
        dim[0] = (uint8_t)(s_pack[want].glow_dim >> 16);
        dim[1] = (uint8_t)(s_pack[want].glow_dim >> 8);
        dim[2] = (uint8_t)s_pack[want].glow_dim;
        bright[0] = (uint8_t)(s_pack[want].glow_bright >> 16);
        bright[1] = (uint8_t)(s_pack[want].glow_bright >> 8);
        bright[2] = (uint8_t)s_pack[want].glow_bright;
        return 1;
    }
    return 0;
}

/* Whether a pack's card is in the gallery for that fighter at all, enabled or not: the
 * gallery lists a card as soon as its folder is installed, and its costume is the one the
 * game builds the fight's model from. A fighter whose stock model that costume has none of
 * (King's Start) needs the engine's native-model code to move him (src/tekken3_native_moves.c,
 * pack_card_costume) whether or not the paint is on - otherwise the fight starts on a model
 * the game never built and the emulator fails fast. */
int jarkins_skins_card_known(int player, int character) {
    int slot;
    (void)player;
    for (slot = 0; slot < SKIN_SLOTS; slot++)
        if (skin_characters[slot] == character) return 1;
    return 0;
}

/* Trims the end of a skin.txt value. */
static void trim(char *text) {
    size_t n = strlen(text);
    while (n && (text[n - 1] == '\r' || text[n - 1] == '\n' || text[n - 1] == ' ' ||
                 text[n - 1] == '\t'))
        text[--n] = '\0';
}

/* Called once at launch by the generated registration (addon.cmake), before
 * anything the packs do: the guest models are needed as soon as a guest is
 * drawn and the tick only runs once a fight is under way. */
void jarkins_skins_launch(void) {
    ensure_guest_models();
}

/* Reads one pack's skin.txt and remembers it. Called by the activation plugin
 * addon.cmake generates for that folder, so only an enabled pack runs. */
void jarkins_skins_activate(const char *folder) {
    char path[1200], text[512];
    SkinPack *k;
    int slot = -1, character = -1, line = 0;
    FILE *f;

    if (!pack_dir(path, sizeof path, folder) || strlen(path) + 10 >= sizeof path)
        return;
    strcat(path, "/skin.txt");
    if (!(f = fopen(path, "r"))) {
        jarkins_log("jarkins skins: %s: no mods/skins/%s/skin.txt; no card of its own\n", folder,
                folder);
        return;
    }
    if (s_packs >= SKIN_PACKS) {
        jarkins_log("jarkins skins: %s: left out, %d packs are the most one build remembers\n",
                folder, SKIN_PACKS);
        fclose(f);
        return;
    }

    k = &s_pack[s_packs];
    memset(k, 0, sizeof *k);
    k->model = -1;
    snprintf(k->folder, sizeof k->folder, "%s", folder);

    while (fgets(text, sizeof text, f)) {
        char key[16];
        int iv = 0;
        line++;
        if (sscanf(text, " %15s", key) != 1 || key[0] == '#') continue;
        if (!strcmp(key, "card")) {
            if (sscanf(text, " card %39[^\r\n]", k->card) != 1) k->card[0] = '\0';
            trim(k->card);
        } else if (!strcmp(key, "slot") && sscanf(text, " slot %i", &iv) == 1) {
            slot = iv;
        } else if (!strcmp(key, "character") && sscanf(text, " character %i", &iv) == 1) {
            character = iv;
        } else if (!strcmp(key, "model") && sscanf(text, " model %i", &iv) == 1) {
            k->model = iv;
        } else if (!strcmp(key, "glow")) {
            unsigned d, b;
            if (sscanf(text, " glow %x %x", &d, &b) == 2) {
                k->glow = 1;
                k->glow_dim = d & 0xFFFFFFu;
                k->glow_bright = b & 0xFFFFFFu;
            } else {
                jarkins_log("jarkins skins: %s: line %d: glow wants two hex colours (dim bright)\n",
                        folder, line);
            }
        } else {
            jarkins_log("jarkins skins: %s: line %d: \"%s\" is not a skin setting\n", folder, line,
                    key);
        }
    }
    fclose(f);

    if (slot < 0 && character >= 0)
        for (slot = 0; slot < SKIN_SLOTS; slot++)
            if (skin_characters[slot] == character) break;
    if (slot < 0 || slot >= SKIN_SLOTS) {
        jarkins_log("jarkins skins: %s: no slot (or character) the gallery can paint; left out\n", folder);
        return;
    }
    if (!k->card[0])
        jarkins_log("jarkins skins: %s: no card line, so the gallery cannot choose it\n", folder);
    if (k->model >= 0)
        jarkins_log("jarkins skins: %s: its tiles are the cabinet's key %d model\n", folder, k->model);
    if (k->glow)
        jarkins_log("jarkins skins: %s: sword glow dim %06X bright %06X\n", folder, k->glow_dim,
                k->glow_bright);
    k->slot = slot;
    s_packs++;
    s_installed[slot] = 1;
    /* The fighter's gallery is the mod's while the slot holds a pack of ours.
     * The game's own gate counts only a stock pack (tekken3_outfits_set_available,
     * set by the renderer when it loads one), so Julia with every stock skin
     * switched off listed no card at all - these ones included, and with no card
     * listed there is no way to choose a pack. This says the slot is painted,
     * without offering a stock costume it is not. */
    tekken3_outfits_set_mod_slot(slot, 1);
    {
        char dir[900], file[1000];
        long map_bytes = -1, atlas_bytes = -1;
        if (pack_dir(dir, sizeof dir, folder)) {
            snprintf(file, sizeof file, "%s/mapping.bin", dir);
            map_bytes = file_size(file);
            snprintf(file, sizeof file, "%s/%s.rgba", dir, skin_atlas[slot]);
            atlas_bytes = file_size(file);
        }
        jarkins_log("jarkins skins: %s: mapping.bin %ld bytes, %s.rgba %ld bytes\n",
                folder, map_bytes, skin_atlas[slot], atlas_bytes);
    }
    jarkins_log("jarkins skins: %s: card \"%s\" on slot %d (%s)\n", folder, k->card, slot,
            slot == T3_SKIN_NINA ? "Nina" :
            slot == T3_SKIN_XIAOYU ? "Xiaoyu" :
            slot == T3_SKIN_ANNA ? "Anna" :
            slot == T3_SKIN_KUMA ? "Kuma/Panda" :
            slot == T3_SKIN_EDDY ? "Eddy/Tiger" :
            slot == T3_SKIN_JULIA ? "Julia" :
            slot == T3_SKIN_JIN ? "Jin" :
            slot == T3_SKIN_KING ? "King" :
            slot == T3_SKIN_YOSHIMITSU ? "Yoshimitsu" : "Heihachi");
    /* The card is chosen every vblank: this pack's own plugin id ticks it. */
    (void)psx_mod_register_vblank_plugin(folder, jarkins_skins_tick);
}

/* The per-pack activation plugins (jarkins.skin.<pack>) are generated by
 * addons/jarkins/addon.cmake from the folders in mods/jarkins.skin.mods. */
extern int jarkins_skins_register(void);

extern int jarkins_guests_register(void);
extern void jarkins_guest_tick(void);

PSX_MOD_CONSTRUCTOR(jarkins_register_skins) {
    int n, i;
    /* Every slot starts as the stock pack the game loaded at startup. */
    for (i = 0; i < SKIN_SLOTS; i++) { s_loaded[i] = -1; s_want[i] = -1; }
    s_pick[0] = s_pick[1] = -1;
    n = jarkins_skins_register();
    /* Guest cards install their costume at the selector; the tick rides the
     * guest packages' switches so no skin pack has to be on for them. */
    jarkins_guests_register();
    /* Our cards are catalog entries of their own: they must be able to open the
     * L1 gallery with every stock pack of the game's switched off. */
    if (n > 0) tekken3_outfits_set_mod_cards(1);
    jarkins_log("jarkins skins: %d pack plugin%s registered, %d slots to fill\n", n,
            n == 1 ? "" : "s", SKIN_SLOTS);
}
