/* The options of options/options.json, and bof3.ini, where the game keeps its own ones. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

typedef struct Bof3Option {
    const char *id, *label, *help;
    int page;                       /* index in bof3_page_* */
    int own;                        /* 1: kept in bof3.ini, 0: the toolkit's settings.toml */
    int bare;                       /* written without quotes in settings.toml */
    const char *def;
    const char *const *values, *const *labels;
    int count;                      /* 0: free text, up to 64 characters */
    const char *when, *when_values; /* only of use while option `when` has one of these values ("a|b") */
    int clash;                      /* stays at its default while playing: 1 a hack, 2 any hack or translation, 3 a translation */
    const char *folder;             /* the folders in this one, beside the program, are choices too */
    const char *list;               /* "voices": the voices of this computer are choices too */
    int desktop;                    /* 1: of no use on a phone, so not shown there */
    int stick;                      /* 1: the stick's dead zone, see bof3_deadzone() */
} Bof3Option;

int bof3_option_count(void);
const Bof3Option *bof3_option(int index);
const Bof3Option *bof3_option_find(const char *id);
int bof3_page_count(void);
const char *bof3_page_label(int page);
const char *bof3_page_about(int page);

/* The game's own options (own == 1). The value is the text in bof3.ini, or the default. */
const char *bof3_option_get(const char *id);
int bof3_option_set(const char *id, const char *value);  /* saved at once; 0 = not a value of this option */
/* The place of the value in the option's list of choices: 0 is off for a bool. For the game's code, which
 * asks every frame: `generation` changes whenever any value does. */
int bof3_option_index(const char *id);
extern volatile unsigned bof3_options_generation;

/* The dead zone of the stick, 0 to 32767, as settings.toml keeps it. The toolkit's menu settings do not have it, so it is written
 * here, with the toolkit's own reader and writer; the game takes it at its next start. Save on the main thread only: the toolkit
 * reads and writes the same file there. */
int bof3_deadzone(void);            /* what was saved in this run, or what the game is using */
int bof3_deadzone_save(int raw);    /* 0: not written */

/* The hack or translation the launcher switched on (mods/state.toml), or "" for the original game. */
const char *bof3_hack_name(void);
int bof3_hack_blocks(const Bof3Option *option);

/* Called every step of the game: see bof3_descriptions.cpp. */
void bof3_descriptions_step(void);
void bof3_screen_step(void);
void bof3_mouse_wheel(int steps);
void bof3_pictures_step(void);
void bof3_fixes_step(void);
void bof3_notices_step(void);
void bof3_definitive_step(void);

/* Whether health, AP, stats or enemies on the page Cheats are changed: achievements rest and a speedrun is practice. */
int bof3_cheats_on(void);

/* The folder the program is in, with a slash at the end. */
const char *bof3_folder(void);

#ifdef __cplusplus
}
#endif
