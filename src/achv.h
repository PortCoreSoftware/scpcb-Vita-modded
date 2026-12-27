/* Achievements (Achievements.bb): 37 of them, earned per game (kept in the save), a pop-up when one is earned,
 * and their page in the pause menu. */
#ifndef ACHV_H_
#define ACHV_H_

#include "save.h"

enum {
    ACHV_008, ACHV_012, ACHV_035, ACHV_049, ACHV_055, ACHV_079, ACHV_096, ACHV_106, ACHV_148, ACHV_205,
    ACHV_294, ACHV_372, ACHV_420, ACHV_427, ACHV_500, ACHV_513, ACHV_714, ACHV_789, ACHV_860, ACHV_895,
    ACHV_914, ACHV_939, ACHV_966, ACHV_970, ACHV_1025, ACHV_1048, ACHV_1123,
    ACHV_MAYNARD, ACHV_HARP, ACHV_SNAV, ACHV_OMNI, ACHV_CONSOLE, ACHV_TESLA, ACHV_PD, ACHV_1162, ACHV_1499,
    ACHV_KETER, ACHV_COUNT
};

void achv_reset(void);
void achv_give(int id);                  /* GiveAchievement (a pop-up the first time) */
int achv_has(int id);
int achv_count(void);
const char *achv_name(int id);
const char *achv_desc(int id);
void achv_icon(int id, float x, float y, float size);   /* the locked icon when not earned */
void achv_popups_draw(float dt);         /* UpdateAchievementMsg (in a ui_begin pass) */
void achv_save(Buf *b);
void achv_load(Buf *b);                  /* optional section: older saves have none */

void achv_preload(void);
int achv_global(int id);
void achv_global_icon(int id, float x, float y, float size);

#endif
