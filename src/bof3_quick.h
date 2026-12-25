#pragma once
#include <cstdint>

/* The option "Transitions" is on "Quick" (see bof3_quick.cpp). */
bool bof3_quick();

/* UI_ModeSet was called from this place: is it a door, or the menu? */
void bof3_quick_fade(uint32_t from);

/* Asked before every step: the screen is dark or getting there at a door, and this step may take half the time. The game
 * takes the same steps as ever, so nothing in it changes. */
bool bof3_quick_hurry();
