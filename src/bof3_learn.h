/* Skills of enemies, for the Field Guide: who uses one that Examine can teach, when, and where they are (bof3_learn.cpp). */
#pragma once
#include <string>
#include <vector>

struct Bof3Teacher {
    int skill, enemy, level, area;
    std::string name, when;             /* the enemy, and a sentence that goes on after its name */
    bool story;                         /* never met by chance: only in a fight of the story */
};
std::vector<Bof3Teacher> bof3_teachers(int area);       /* of one map, as the running game has it */
const std::vector<Bof3Teacher> &bof3_all_teachers();    /* of all maps; reads the disc the first time */
std::string bof3_teacher_places(const Bof3Teacher &t);
std::string bof3_no_place_for_skills(); /* "Ryu has no free place for another skill.": such a one never learns from Examine */
bool bof3_skill_learned(int skill);     /* by watching, or from a master */
std::string bof3_skill_odds(int skill, bool peco = false);      /* "1 in 8" */
int bof3_skills_left(int area, int *all = nullptr);     /* how many different ones this map still teaches */
