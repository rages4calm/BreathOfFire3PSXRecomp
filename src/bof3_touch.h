/* Buttons on a touch screen: see bof3_touch.cpp. */
#pragma once
#include <stdint.h>
uint32_t bof3_touch_pad(void);          /* what is pressed on the screen, as the PlayStation's buttons */
int bof3_touch_paused(void);
int bof3_touch_below(void);             /* the phone is upright: the buttons are under the picture, not on it */
/* bof3_menu.cpp */
int bof3_menu_is_open(void);
int bof3_menu_on_saves(void);           /* its page of save states, with no question in front */
int bof3_menu_is_ready(void);
void bof3_menu_pause(void);             /* the game stops or goes on, as bof3_touch_paused() says now */
