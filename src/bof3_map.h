/* The map of the Field Guide: what the party has seen of a place, with its chests and doors. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Bof3Found { int all = 0, had = 0; };
struct Bof3MapText { std::string name; Bof3Found chests, bags, cupboards, spots, genes, others, skills; unsigned kinds = 0;      /* one bit for each kind there is, counted or not */
    bool world = false, here = false, empty = true, soon = false; };      /* soon: once the party walks here */

void bof3_map_step();                   /* from the vertical sync */
void bof3_map_close();                  /* write what is new */
void bof3_map_choose(int area);         /* the place to show, all of it; -1: where the party is */
int bof3_map_chosen();
std::vector<int> bof3_map_places();     /* everywhere the party has been */
Bof3MapText bof3_map_text(int area = -2);                /* -2: the chosen one */
const char *bof3_map_name(int area);
/* The chosen place as a picture of w by h dots; the marks are `size` times as large as they are drawn. The pans are kept
 * inside what there is to see. */
void bof3_map_draw(std::vector<uint32_t> &px, int w, int h, int size, bool close, int *pan_x, int *pan_y);

void bof3_map_aim(int x, int y);        /* a point of that picture to look at closer next */

/* what the others know */
/* What the two lists of the game hold, as they look on its maps: things to examine are cupboards, drawers and crates; what the
 * decomp calls search spots are the treasure chests, the sacks, which are gone once taken, and a few that do not show at first.
 * Dragon genes and what only the story puts somewhere are in neither. The numbers are in the files of the maps. */
enum Bof3Kind : uint8_t { BOF3_CUPBOARD, BOF3_CHEST, BOF3_BAG, BOF3_UNSEEN, BOF3_GENE, BOF3_OTHER };
constexpr int kBof3Again = 0xFF;                        /* the flag of a thing that is never marked as taken: it fills up again, or lies somewhere else at the next visit */
struct Bof3Spot { int x, y, flag; Bof3Kind kind; };
std::vector<Bof3Spot> bof3_things();                    /* all there is to find on the map that is loaded (bof3_things.cpp) */
bool bof3_thing_taken(Bof3Kind kind, int flag);
uint32_t bof3_playthrough(bool begin);                  /* a number for this game, kept in its save (bof3_lifetime.cpp) */
