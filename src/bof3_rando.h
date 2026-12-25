/* The randomizer: this start's seed, and what the other files need of it. docs/RANDOMIZER.md is for players. */
#pragma once
#include "bof3_rando_gen.h"

struct CPUState;

void bof3_rando_start();                                /* before main(): settles the seed and the save folder */
bool bof3_rando_on();
std::string bof3_ini_row(const char *id);               /* a row of bof3.ini, before main() */
std::string bof3_rando_name(const Bof3Thing &thing);    /* from the game's own tables */
const std::string &bof3_rando_seed();
std::string bof3_rando_new_seed();                      /* a fresh one for the next start, written to bof3.ini */
void bof3_rando_step();                                 /* every step of the game */
void bof3_rando_spot(uint32_t record);                  /* a hiding place is about to be put on the map */
int bof3_rando_lesson(int ability);                      /* what a master teaches in place of it */
int bof3_rando_track(int track);                         /* the song a place plays in place of it */
bool bof3_rando_map_groups(int map, uint8_t *groups);
int bof3_rando_gene(int gene);                          /* the gene that lies where `gene` lies in the original */
/* A copy of a table of the disc's, changed as this seed says; for bof3_definitive.cpp, which writes them. */
bool bof3_rando_table_shops(std::vector<uint8_t> &table);
bool bof3_rando_table_spells(const std::vector<uint8_t> &levels, const std::vector<uint8_t> &abilities, std::vector<uint8_t> &swap);
bool bof3_rando_foe(const uint8_t *nine, Bof3Thing (&drops)[2]);
