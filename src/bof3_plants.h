#pragma once
#include <cstdint>

/* The new plants and the wind in them (bof3_plants.cpp). */
#define BOF3_PLANT_FIRST 1                             /* the first corners the game gives lie on the right of the screen */
void bof3_plants_step();
void bof3_plants_picture();                                /* at every picture drawn */
bool bof3_plants_on();
double bof3_plants_sway();                                /* how far to the right the top of the plant being drawn is now, on the map */
uint32_t bof3_plants_begin(uint32_t record);
void bof3_plants_end(uint32_t count);
