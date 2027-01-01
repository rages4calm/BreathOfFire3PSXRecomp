/* Buttons on a touch screen: see bof3_touch.cpp. */
#pragma once
#include <stdint.h>
uint32_t bof3_touch_pad(void);          /* what is pressed on the screen, as the PlayStation's buttons */
void bof3_speed_step(void);             /* bof3_speed.cpp: how fast the game runs, for the log */
bool bof3_event_menu(void);             /* a master's screen, one of the faeries' village: the game says "walking", but it is a menu */
bool bof3_choosing_buttons(void);       /* bof3_mouse.cpp: the game's page where every button gets its job */
bool bof3_minigame_signs(void);         /* bof3_minigames.cpp: a small game that takes the PlayStation's own buttons */
int bof3_touch_below(void);             /* the phone is upright: the buttons are under the picture, not on it */
/* bof3_menu.cpp */
int bof3_menu_is_open(void);
int bof3_menu_on_saves(void);           /* its page of save states, with no question in front */
int bof3_menu_is_ready(void);
