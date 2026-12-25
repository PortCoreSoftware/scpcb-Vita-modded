/* Items: templates (data/items.txt), items lying in the facility (roomitems.txt), the inventory. */
#ifndef ITEMS_H_
#define ITEMS_H_

#include "model.h"
#include "save.h"
#include "util.h"

typedef struct {
    char name[64];
    char temp[24];               /* tempname: what it does */
    char model[32];
    char inv[40];
    char doc[32];
    float scale;
    char tex[40];
    int sound;                   /* pick up sound 0..3 */
    Model *mdl;
    const Tex *override;
    const Tex *invimg;
    int found;                   /* picked up at some point (the ending's statistics) */
} ItemTemplate;

typedef struct {
    int tmpl;
    vec3 pos;
    float yaw;
    float drop_speed;
    int picked;                  /* in the inventory (slot) or gone */
    int slot;                    /* inventory slot or -1 */
    float state, state2;         /* batteries, timers */
    int room;
    int alive;
    float dist;
    /* SCP-294's cups: the drink's colour and alpha (CreateItem r, g, b, a; a < 0: glowing) */
    unsigned char rgb[3];
    float alpha;
    /* the clipboard and the wallet (invSlots, SecondInv): what is inside (item index + 1, 0 empty); an item
     * inside one has in = that one's index + 1 (picked, in no inventory slot) */
    int slots;
    short sub[20];
    short in;
} Item;

#define MAX_ITEMS 512

extern ItemTemplate g_itpl[160];
extern int g_nitpl;
extern Item g_items[MAX_ITEMS];
extern int g_nitems;
extern int g_inv[10];
struct Sound;
void items_radio_mtf(struct Sound *s);  /* PlayMTFSound: the radio on the emergency channel repeats what the MTF say */            /* item index per slot, -1 empty */

void items_init(void);           /* templates (once) */
void items_reset(void);          /* new game: no items */
void items_place_rooms(void);    /* roomitems.txt for every room of the world */
void items_preload(void);        /* the placed items' models and inventory pictures, at the loading screen */
int item_template(const char *name, const char *temp);
int item_create(const char *name, const char *temp, vec3 pos);
void items_debug_give(const char *spec);      /* PC tests */
const char *item_name(const Item *it);
int item_create_tmpl(int tmpl, vec3 pos);
int item_give(int idx);          /* put into the inventory; 0 when full */
void item_remove(int idx);
int inv_find(const char *temp);  /* slot of the first item with that tempname */
int inv_count(void);
int inv_has_name(const char *name);

void items_update(void);         /* falling items, pick up */
void items_draw(void);
/* inventory and the held / worn items */
void inventory_update(void);
void inventory_draw(void);
void items_overlays_draw(void);  /* gas mask, night vision, documents, navigator, radio */
const Tex *items_fog_tex(void);   /* the vignette (Fog) drawn this frame, or NULL */
void items_fog_composited(void);  /* the screen's last copy multiplied the vignette in this frame */
int inventory_open(void);
int items_circle_busy(void);

void items_save(Buf *b);
void items_load(Buf *b);
void items_save2(Buf *b);        /* the cups' colours and the clipboards' / wallets' contents (section ITM2) */
void items_load2(Buf *b);        /* (optional: older saves end before it) */
int item_other_open(void);       /* a clipboard / wallet is open (OtherOpen) */
int items_nav_held(void);        /* the S-NAV is in the hand (the view darkens) */
void item_put_inside(int box, int idx);    /* puts an item into a clipboard / wallet's first free slot */

#endif
