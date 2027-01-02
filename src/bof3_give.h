/* The option "Add items and skills": lists on the page Cheats of the in-game settings that put things into the bag and the Skill Notes. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

inline constexpr int kGiveKinds = 5;    /* things, weapons, armour, accessories, skills */
struct Bof3Gift { int number; std::string name; int has; };

bool bof3_give_on();
bool bof3_give_ready();                 /* the party walks around: nothing holds a place in the bag */
const char *bof3_give_label(int kind);
std::vector<Bof3Gift> bof3_gifts(int kind);
std::string bof3_give(int kind, int number);            /* and says what happened */

std::string bof3_skill_name(int number);
std::string bof3_plain(const uint8_t *letters, int most);        /* a name of the game in the letters our font has */
