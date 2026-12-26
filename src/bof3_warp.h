/* The option Warp: from the world map to a town the party has been to (bof3_definitive.cpp, beside Nina's magic). */
#pragma once
#include <vector>

struct Bof3Town { int number; const char *name; };

bool bof3_warp_on();
bool bof3_warp_ready();                 /* the party stands on the world map and nothing goes on */
std::vector<Bof3Town> bof3_warp_towns();                /* where one can go at this point of the story */
void bof3_warp_go(int town);            /* once the menu is closed */
