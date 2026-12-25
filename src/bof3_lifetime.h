/* Lifetime numbers and what happens in the game, for the Stats page and the speedrun timer. */
#pragma once
#include "bof3_guide.h"

#include <cstdint>
#include <string>
#include <vector>

void bof3_lifetime_step();              /* from the vertical sync */
void bof3_lifetime_close();             /* the window goes away: write the file */
bool bof3_stats_page_on();
std::vector<Bof3GuideRow> bof3_stats_rows(int list);    /* 0: the first page, 1: the enemies, 2: the run */

/* what the timer hears (bof3_timer.cpp) */
void bof3_timer_started(bool new_game);
void bof3_timer_event(const char *event);               /* "boss:29", "map:12", "flag:8.13" */
void bof3_timer_frames(uint32_t frames);
void bof3_timer_jump();                                 /* a save state, rewinding, or the page Cheats */
void bof3_timer_apply();
void bof3_timer_close();
bool bof3_timer_on();
std::string bof3_timer_state();
std::vector<Bof3GuideRow> bof3_timer_rows();

struct Bof3TimerLine { std::string text; int tone; };   /* 0 plain, 1 dim, 2 gold, 3 ahead, 4 behind */
std::vector<Bof3TimerLine> bof3_timer_lines();          /* empty: nothing to show */
int bof3_timer_corner();                                /* 0 top right, 1 top left, 2 bottom right, 3 bottom left */
bool bof3_write_file(const std::string &name, const std::string &text);   /* beside the game; the last one becomes .bak */
