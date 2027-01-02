/* The Guide page of the settings menu: what to do next and what is still to be found, read from the player's own game. */
#pragma once
#include <string>
#include <vector>

constexpr int kGuidePlaces = 5, kGuidePlace = 1000;     /* the list of places, and what a place in it opens: this and its number */
constexpr int kGuideSkills = 7, kGuideSkill = 100;      /* the same for the skills of enemies */

struct Bof3GuideRow {
    std::string label, value, help;
    bool live = true;
    int open = 0;                       /* the list behind this row, 0: none */
    std::string middle;                 /* a second value, left of the first */
};

bool bof3_guide_on();
std::vector<Bof3GuideRow> bof3_guide_rows(int list);    /* 0: the first page */
const char *bof3_guide_gene(int gene);   /* its name */
std::string bof3_guide_next();          /* what the story wants, "" when no game is running */
int bof3_things_left();                 /* chests and hiding places on this map, -1: nobody walks around (bof3_notices.cpp) */
