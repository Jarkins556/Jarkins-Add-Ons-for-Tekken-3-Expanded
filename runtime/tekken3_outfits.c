/* Host gallery: stock punch/kick/Start costume paths, per-player cosmetics. */
#include "tekken3_outfits.h"
#include "mod_plugins.h"
#include "gpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
static const Tekken3OutfitEntry defaults[] = {
 {"nina-purple","PURPLE ASSASSIN","nina-purple",5,-1,0x8000},
 {"nina-crimson","CRIMSON LEATHER","nina-crimson",5,-1,0x4000},
 {"nina-white","WHITE SATIN","nina-white",5,T3_SKIN_NINA,0x4000},
 {"xiaoyu-red","RED & GOLD","xiaoyu-red",7,-1,0x8000},
 {"xiaoyu-blue","BLUE RIBBON","xiaoyu-blue",7,-1,0x4000},
 {"xiaoyu-school","SCHOOL UNIFORM","xiaoyu-school",7,-1,0x0008},
 {"xiaoyu-pink","CHERRY BLOSSOM","xiaoyu-pink",7,T3_SKIN_XIAOYU,0x8000},
 {"anna-red","SCARLET SILK","anna-red",18,-1,0x8000},
 {"anna-blue","MIDNIGHT SILK","anna-blue",18,-1,0x4000},
 {"anna-tiger","WHITE TIGER","anna-tiger",18,-1,0x0008},
 {"anna-jessica","JESSICA RABBIT","anna-jessica",18,T3_SKIN_ANNA,0x8000},
 {"kuma-brown","BROWN BEAR","kuma-brown",11,-1,0x8000},
 {"kuma-panda","PANDA","kuma-panda",11,-1,0x4000},
 {"kuma-polar","POLAR BEAR","kuma-polar",11,T3_SKIN_KUMA,0x8000},
 {"eddy-original-1","ORIGINAL OUTFIT 1","eddy-original-1",8,-1,0x8000},
 {"eddy-original-2","ORIGINAL OUTFIT 2","eddy-original-2",8,-1,0x4000},
 {"eddy-tiger","TIGER JACKSON","eddy-tiger",8,-1,0x0008},
 {"eddy-monochrome","MONOCHROME","eddy-monochrome",8,T3_SKIN_EDDY,0x8000},
 {"julia-original-1","ORIGINAL OUTFIT 1","julia-original-1",10,-1,0x8000},
 {"julia-original-2","ORIGINAL OUTFIT 2","julia-original-2",10,-1,0x4000},
 {"julia-blue","BLUE TURQUOISE","julia-blue",10,T3_SKIN_JULIA,0x8000},
 {"heihachi-original-1","ORIGINAL OUTFIT 1","heihachi-original-1",13,-1,0x8000},
 {"heihachi-original-2","ORIGINAL OUTFIT 2","heihachi-original-2",13,-1,0x4000},
 {"heihachi-tiger-coat","TIGER COAT","heihachi-tiger-coat",13,T3_SKIN_HEIHACHI,0x4000}
};
static Tekken3OutfitEntry *catalog;
static int catalog_count,available[T3_SKIN_COUNT];
/* Slots a mod holds a pack of its own for: their gallery is listed without a
 * stock pack of the fighter's (jarkins_skins.c, tekken3_outfits_set_mod_slot). */
static int mod_slot[T3_SKIN_COUNT];
/* Players a mod paints this slot for, whether or not a card was committed to
 * it: bit 0 player 1, bit 1 player 2 (tekken3_outfits_force_skin). */
static uint8_t forced[T3_SKIN_COUNT];
static const int skin_characters[T3_SKIN_COUNT]={5,7,18,11,8,10,13,9,3,4};
static int selecting,character[2]={-1,-1},connected[2],locked[2];
/* Character IDs the catalog may name: the stock 24 and the guests after them
 * (a guest is 23 + its line in the TTT1 roster, 23..37 today). */
enum { OUTFIT_CHARACTERS=64 };
/* The fighter a screen really holds for each player, when the held-portrait
 * byte cannot say it: every guest shares the stock "guest" portrait (21). -1
 * reads the byte, which is what stock screens keep doing. */
static int override_character[2]={-1,-1};
static int choice[2][OUTFIT_CHARACTERS],committed[2]={-1,-1},pending[2];
/* A card was accepted in the L1 gallery for that player's fighter: a choice of
 * theirs, not the entry the menu lists before anything is picked. */
static uint8_t card_chosen[2];
static uint16_t confirmation[2],previous[2]={0xffff,0xffff},suppress[2];
static int menu=-1,before_menu;
static uint32_t borrowed_flags;
static int valid_entry(const Tekken3OutfitEntry *e) {
 if(e->character<0 || e->character>=OUTFIT_CHARACTERS || e->skin < -1 || e->skin>=T3_SKIN_COUNT)return 0;
 if(e->skin>=0 && skin_characters[e->skin]!=e->character)return 0;
 /* punch, kick, Start - and R3, the sixth costume a mod's own key reaches
  * (addons/jarkins: the 6 Costume Slots patch reads R3). */
 if(e->confirm!=0x8000 && e->confirm!=0x4000 && e->confirm!=8 && e->confirm!=4)return 0;
 if(e->extra<0 || e->extra>1)return 0;
 if(!e->id[0] || !e->name[0])return 0;
 for(const char *p=e->id;*p;p++)if(!isalnum((unsigned char)*p) && *p!='-' && *p!='_')return 0;
 for(const char *p=e->art;*p;p++)if(!isalnum((unsigned char)*p) && *p!='-' && *p!='_')return 0;
 for(const char *p=e->name;*p;p++)if(!isalnum((unsigned char)*p) && !strchr(" -&'.",*p))return 0;
 return 1;
}
int tekken3_outfits_load_catalog(const char *path) {
 if(selecting || menu>=0)return 0;
 FILE *f=path?fopen(path,"r"):NULL;Tekken3OutfitEntry *rows=NULL;int count=0;
 if(f) {
  char line[512];
  while(fgets(line,sizeof line,f)) {
   Tekken3OutfitEntry e={0};unsigned mask=0;int end=0;
   if(line[0]=='#' || line[0]=='\n' || line[0]=='\r')continue;
   if(sscanf(line,"%47[^|]|%d|%39[^|]|%x|%d|%63[^|\r\n]%n",e.id,&e.character,e.name,&mask,&e.skin,e.art,&end)!=6 || !end || mask>65535)continue;
   /* Optional seventh field: extra|1 marks a card a mod lists, which the
    * gallery draws as an extra costume rather than the game's own. */
   {const char *tail=line+end;int n=0;if(*tail=='|'){int extra=0;if(sscanf(tail,"|%d%n",&extra,&n)!=1)continue;e.extra=extra;tail+=n;}if(*tail && *tail!='\r' && *tail!='\n')continue;}
   e.confirm=(uint16_t)mask;if(!valid_entry(&e))continue;
   int duplicate=0;for(int i=0;i<count;i++)if(!strcmp(rows[i].id,e.id))duplicate=1;
   if(duplicate)continue;
   Tekken3OutfitEntry *next=(Tekken3OutfitEntry*)realloc(rows,(size_t)(count+1)*sizeof *rows);
   if(!next)break;rows=next;rows[count++]=e;
  }
  fclose(f);
 }
 free(catalog);catalog=rows;catalog_count=count;memset(choice,0,sizeof choice);return count;
}
/* The seven fighters a stock skin pack dresses (slots 0..6). Their gallery is
 * the mod's: while the fighter's pack is switched off it lists no cards at all,
 * the stock costumes' own included, so a disabled skin mod leaves no card that
 * would offer a costume its gallery is not showing. A pack another mod holds
 * for the slot counts as its pack (mod_slot): Julia with every stock skin
 * switched off still lists the cards of her own packs. Jin, King and the guests
 * have no stock pack, so their cards are listed as before. */
static int stock_skin_slot(int cid) {
 for(int i=0;i<=T3_SKIN_HEIHACHI;i++)if(skin_characters[i]==cid)return i;
 return -1;
}
const Tekken3OutfitEntry *tekken3_outfits_entry(int cid,int index) {
 const Tekken3OutfitEntry *rows=catalog_count?catalog:defaults;
 int n=catalog_count?catalog_count:(int)(sizeof defaults/sizeof *defaults);
 if(index<0)return NULL;
 int stock_slot=stock_skin_slot(cid);
 if(stock_slot>=0 && !available[stock_slot] && !mod_slot[stock_slot])return NULL;
 for(int i=0;i<n;i++)if(rows[i].character==cid && (rows[i].skin<0 || available[rows[i].skin]))if(!index--)return &rows[i];
 return NULL;
}
int tekken3_outfits_count(int cid) {int n=0;while(tekken3_outfits_entry(cid,n))n++;return n;}
void tekken3_outfits_set_available(int skin,int on) {if(skin>=0 && skin<T3_SKIN_COUNT)available[skin]=!!on;}
/* Cards of a mod's own are listed by the catalog like the game's, and they need
 * the gallery to open even with every stock pack switched off. */
static int mod_cards;
void tekken3_outfits_set_mod_cards(int cards) {mod_cards=!!cards;}
void tekken3_outfits_set_mod_slot(int skin,int on) {if(skin>=0 && skin<T3_SKIN_COUNT)mod_slot[skin]=!!on;}
int tekken3_outfits_available(void) {
 if(mod_cards)return 1;
 for(int i=0;i<T3_SKIN_COUNT;i++)if(available[i])return 1;
 return 0;
}
void tekken3_outfits_update(int active,int c1,int c2) {
 active=!!active && tekken3_outfits_available();
 if(active && !selecting)for(int p=0;p<2;p++){locked[p]=0;committed[p]=-1;pending[p]=0;card_chosen[p]=0;}
 if(!active){menu=-1;pending[0]=pending[1]=0;}selecting=active;
 if(active) {
  int ids[2]={c1,c2};
  for(int p=0;p<2;p++) {
   if(ids[p]!=character[p]){locked[p]=0;pending[p]=0;if(menu==p)menu=-1;}
   character[p]=ids[p];
   if(ids[p]>=0 && ids[p]<OUTFIT_CHARACTERS && choice[p][ids[p]]>=tekken3_outfits_count(ids[p]))choice[p][ids[p]]=0;
  }
 }
}
void tekken3_outfits_set_character(int p,int c) {
 if(p<0 || p>1)return;
 override_character[p]=c>=0 && c<OUTFIT_CHARACTERS?c:-1;
}
void tekken3_outfits_sync(void) {
 if(!tekken3_outfits_available())return;
 int active=gpu_tekken3_selector_active();
 int c1=psx_mod_read_byte(0x80098106u),c2=psx_mod_read_byte(0x80098107u);
 if(active) {
  if(override_character[0]>=0)c1=override_character[0];
  if(override_character[1]>=0)c2=override_character[1];
 }
 tekken3_outfits_update(active,c1,c2);
 /* SLUS-00402 selector 8010DAE0 tests bit(character) at 80097EF4 for
  * Start/costume 2. Borrow just that bit and restore it after selection. */
 uint32_t flags=psx_mod_read_word(0x80097ef4u);
 if(selecting) {
  for(int p=0;p<2;p++)if(pending[p] && confirmation[p]==8 && character[p]>=0 && character[p]<24){uint32_t bit=1u<<character[p];borrowed_flags|=bit & ~flags;flags|=bit;}
  if(flags!=psx_mod_read_word(0x80097ef4u))psx_mod_write_word(0x80097ef4u,flags);
 }else if(borrowed_flags){psx_mod_write_word(0x80097ef4u,flags & ~borrowed_flags);borrowed_flags=0;}
}
void tekken3_outfits_connect(int p,int on) {
 if(p<0 || p>1)return;connected[p]=!!on;
 if(!on){previous[p]=0xffff;if(menu==p)tekken3_outfits_close(0);}
}
void tekken3_outfits_tick(void) {
 for(int p=0;p<2;p++)if(pending[p]>0)pending[p]--;
}
int tekken3_outfits_open(int p) {
 if(p<0 || p>1 || menu>=0 || !selecting || !connected[p] || locked[p] || !tekken3_outfits_count(character[p]))return 0;
 menu=p;before_menu=choice[p][character[p]];return 1;
}
int tekken3_outfits_menu_player(void){return menu;}
/* The layer is an open selector: a mod's key reads this to tell a select it cannot
 * name from MODE or the state word (an Expanded whose select screen holds neither). */
int tekken3_outfits_selecting(void){return selecting;}
int tekken3_outfits_character(int player){return player>=0 && player<2?character[player]:-1;}
int tekken3_outfits_cycle(int p,int direction) {
 if(p!=menu || p<0 || !direction)return 0;
 int n=tekken3_outfits_count(character[p]);if(!n)return 0;
 int *c=&choice[p][character[p]];*c=(*c+(direction>0?1:n-1))%n;return 1;
}
/* A key that binds one of a mod's cards: the card names the button (its mask),
 * so a press of that button under the fighter takes the card the way the gallery
 * would - no L1, the bind a player makes. Only a mod's card is taken (extra, no
 * stock skin): a plain bind on the game's own cards stays a stock costume. The
 * first card taken holds until a new selection, so a key the game or a mod turns
 * into another button afterwards (the sixth slot's R3 press reaches it as a
 * square) cannot take a second card for the same fighter. */
/* The button the game is given for an accepted card. A pack card of a stock fighter
 * never confirms with Start (or R3, which the game is handed as Start): Start is that
 * fighter's third costume, and on a fighter whose third costume has no model (King's
 * TTT1 files stop at P4) the fight is built on a model with no parts - the actor then
 * jumps through pointers that were never filled and the emulator freezes at address 0.
 * A pack card asks for its model by the pack (skin.txt's `model`, or start_model's own
 * rule), never by the button, so the card is confirmed with kick instead: a costume
 * every stock fighter has. A guest's card (23 and up) keeps its button - a guest
 * brings its own model, third costume included. */
static uint16_t card_button(const Tekken3OutfitEntry *e) {
 if(!e)return 0;
 if(e->extra && e->skin<0 && (e->confirm==0x0008 || e->confirm==0x0004) &&
    e->character>=0 && e->character<23)return 0x4000;
 return e->confirm;
}
static int take_card(int p,uint16_t key) {
 if(p<0 || p>1 || card_chosen[p] || !key)return 0;
 /* Only the two keys the stock selector does NOT use as its own confirm/costume
  * keys bind a card from a plain press: Start and R3. Punch and kick are how a
  * player confirms a fighter, so a card bound to them took the choice away (a
  * cross press on the way in loaded PINK & BLACK instead of the card the player
  * meant). Those cards are chosen in the L1 gallery, as they were before. */
 if(key!=0x0008 && key!=0x0004)return 0;
 int c=character[p];
 if(c<0 || c>=OUTFIT_CHARACTERS)return 0;
 /* A guest's costume keys are the add-on's own (mods/jarkins-data/guest-keys.txt):
  * they pick a card where the fight reads the model and hand the selector no
  * button at all. A card taken here would confirm the fighter with a press the
  * player did not make. */
 if(c>=23)return 0;
 int n=tekken3_outfits_count(c);
 for(int i=0;i<n;i++) {
  const Tekken3OutfitEntry *e=tekken3_outfits_entry(c,i);
  if(e && e->extra && e->skin<0 && e->confirm==key) {
   choice[p][c]=i;card_chosen[p]=1;committed[p]=-1;confirmation[p]=card_button(e);
   return 1;
  }
 }
 return 0;
}
/* The key a mod's card names can be taken from its own side too (the sixth
 * slot's R3: tekken3_native_moves.c hands the press on as a square). */
int tekken3_outfits_pick_key(int player,uint16_t key) {return take_card(player,key);}
/* The same card, for a fighter the caller names. take_card() reads the fighter from
 * character[player] - the held-portrait byte - and only a screen the layer treats as
 * its selector keeps that byte up to date: on the Arcade grid the game names its
 * fighter in its own word, so a card bound to R3 had no fighter to be taken for and
 * the sixth slot recorded the key as its own, which the fight then drew in a stock
 * costume. The sixth slot knows the fighter the game holds (src/tekken3_native_moves.c,
 * named_under) and passes it in here: the card is taken for that fighter, and the layer
 * lists it from then on, which is what the packs read (jarkins_skins.c,
 * pack_for_player). */
int tekken3_outfits_pick_card(int player,int fighter,uint16_t key) {
 if(player<0 || player>1 || card_chosen[player] || !key)return 0;
 if(key!=0x0008 && key!=0x0004)return 0;
 if(fighter<0 || fighter>=OUTFIT_CHARACTERS)return 0;
 int n=tekken3_outfits_count(fighter);
 for(int i=0;i<n;i++) {
  const Tekken3OutfitEntry *e=tekken3_outfits_entry(fighter,i);
  if(e && e->extra && e->skin<0 && e->confirm==key) {
   character[player]=fighter;              /* the fighter this press is about */
   choice[player][fighter]=i;
   card_chosen[player]=1;committed[player]=-1;confirmation[player]=card_button(e);
   return 1;
  }
 }
 return 0;
}
int tekken3_outfits_card_mask(int player) {
 return player>=0 && player<2 && card_chosen[player]?(int)confirmation[player]:0;
}
/* A press the native-move card (src/tekken3_native_moves.c) injected for the
 * game is not the player's own: it must not take a card bound to that button. */
extern int tekken3_native_moves_injecting(int player) __attribute__((weak));

/* The button the game is given for an accepted card. R3 is the sixth costume a
 * mod's own key reaches, and the stock selector has no costume for it: a card
 * bound to R3 therefore confirms with Start, which is a costume the game builds
 * (the pack's own model is forced either way by the add-on's card code). */
static uint16_t game_button(uint16_t confirm) {return confirm==0x0004?0x0008:confirm;}
void tekken3_outfits_close(int accept) {
 int p=menu;if(p<0)return;
 if(accept){const Tekken3OutfitEntry *e=tekken3_outfits_entry(character[p],choice[p][character[p]]);if(e){committed[p]=e->skin;confirmation[p]=card_button(e);pending[p]=24;locked[p]=1;card_chosen[p]=1;}}
 else choice[p][character[p]]=before_menu;
 suppress[p]|=(uint16_t)~previous[p];menu=-1;
}
uint16_t tekken3_outfits_input(int p,uint16_t buttons) {
 if(p<0 || p>1)return buttons;
 uint16_t pressed=(uint16_t)~buttons,edges=previous[p]&pressed;previous[p]=buttons;suppress[p]&=pressed;
 if(!selecting || !connected[p])return buttons;
 if(menu>=0){
  if(menu==p){
   if(edges & (0x0400|0x2000))tekken3_outfits_close(0);
   else if(edges & (0x8000|0x4000|0x0008|0x0004))tekken3_outfits_close(1);
   else if((edges & 0x00a0)==0x0080)tekken3_outfits_cycle(p,-1);
   else if((edges & 0x00a0)==0x0020)tekken3_outfits_cycle(p,1);
  }
  return 0xffff;
 }
 if(pending[p]>0)return (uint16_t)~game_button(confirmation[p]);
 buttons|=suppress[p];
 if(!locked[p] && (edges & 0x0400) && !(suppress[p]&0x0400) && tekken3_outfits_open(p))return 0xffff;
 if(tekken3_outfits_count(character[p])){
  uint16_t pressed=(uint16_t)~buttons;
  uint16_t key=(uint16_t)(pressed & 0xf00c);
  /* A press of a costume key is either a card of a mod's bound to it (Start,
   * R3 - taken as the gallery takes it) or the game's own binding, which the
   * card had taken over: letting the card go leaves the game to build the
   * costume that key gives, and the pack gives back the pick key it wrote
   * (src/tekken3_native_moves.c, pack_card_costume). */
  if(!locked[p] && (key || (pressed & 0x3000))){
   if(tekken3_native_moves_injecting && tekken3_native_moves_injecting(p)){
    committed[p]=-1;locked[p]=1;              /* the game's own move, not a card */
   } else if(key && take_card(p,(uint16_t)(key&-key)))
    /* The card is confirmed the way the gallery's own accept confirms it: the
     * game is handed that button again (Start's third costume with the unlock
     * bit borrowed in tekken3_outfits_sync), so a bind whose key the game would
     * not take on its own still brings the costume in. */
    pending[p]=24;
   else {committed[p]=-1;card_chosen[p]=0;}    /* a stock costume's own bind */
  }
  buttons|=0x0400;
 }
 return buttons;
}
Tekken3OutfitView tekken3_outfits_view(int p) {
 Tekken3OutfitView v={0,-1,0,0,0,"ORIGINAL",0,0,0};if(p<0 || p>1)return v;
 v.character=character[p];v.visible=selecting && connected[p];v.locked=locked[p];v.menu=menu==p;
 v.count=tekken3_outfits_count(v.character);v.has_extra=v.count>0;
 if(v.character>=0 && v.character<OUTFIT_CHARACTERS)v.index=choice[p][v.character];
 const Tekken3OutfitEntry *e=tekken3_outfits_entry(v.character,v.index);if(e){v.name=e->name;v.custom=e->skin>=0;}return v;
}
int tekken3_outfits_card_chosen(int p) {return p>=0 && p<2 && card_chosen[p];}
void tekken3_outfits_force_skin(int skin,int players) {
 if(skin<0 || skin>=T3_SKIN_COUNT)return;
 forced[skin]=(uint8_t)(players & 3);
}
int tekken3_outfits_skin_enabled(int skin,int cy) {
 if(skin<0 || skin>=T3_SKIN_COUNT)return 0;
 /* Each fighter owns four CLUT rows; some costumes use more than two. */
 int p=cy>=504 && cy<=507?0:cy>=508 && cy<=511?1:-1;
 /* A card of a mod's own may ask for the slot without committing it: the
  * gallery cards it lists carry no skin index of the stock kind. */
 if(p>=0 && (forced[skin]>>p&1))return 1;
 if(!available[skin])return 0;
 return p>=0 && committed[p]==skin;
}
