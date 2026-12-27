/* Title menu, new game / load game / options screens, pause menu, death screen, loading screen. */
#ifndef MENU_H_
#define MENU_H_

enum {
    MENU_NONE = 0,
    MENU_NEW_GAME,               /* start a new game (menu_new_seed / menu_new_intro) */
    MENU_LOAD_GAME,              /* load menu_load_name */
    MENU_RESUME,
    MENU_SAVE,
    MENU_QUIT_TO_TITLE,
    MENU_EXIT_APP,
    MENU_RETRY                   /* death screen: load the last save */
};

enum { SCREEN_TITLE, SCREEN_NEW, SCREEN_LOAD, SCREEN_OPTIONS, SCREEN_PAUSE, SCREEN_DEAD, SCREEN_ACHV, SCREEN_GACHV };

void menu_init(void);
void menu_open(int screen);
int menu_screen(void);
/* runs one frame of the current menu screen (input + drawing); returns a MENU_* action */
int menu_frame(float dt);

extern char menu_new_seed[32];
extern char menu_new_name[32];
extern int menu_new_intro;
extern int menu_new_difficulty;
extern char menu_load_name[64];

/* loading screen (a random one from loadingscreens.ini) */
void loading_pick(void);
void loading_draw(int percent);

void config_load(void);
void config_save(void);

#endif
