/* The randomizer's shuffle. No engine in it: the game and tools/rando/check.cpp run the same code.
 *
 * The method: seed text and choices become one 64-bit key (FNV-1a). Every group of things (places, shops, drops, genes,
 * spells) has a random stream of its own made from that key (SplitMix64), so that switching the shops on does not change
 * where the chests' things go. Every group is shuffled within itself: nothing is lost and nothing is doubled. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#define BOF3_RANDO_GENERATOR "BOF3RANDO/1"

struct Bof3Thing { uint8_t type, item; };               /* 0 item, 1 weapon, 2 armour, 3 accessory, 255 money (times 40) */
struct Bof3Place { uint8_t hidden, flag, type, item, map; };
struct Bof3Foe { uint32_t name; Bof3Thing drops[2]; };
struct Bof3Map { uint8_t map; const char *name; };

struct Bof3RandoChoice { bool chests = true, hidden = true, shops = false, drops = false, genes = false, spells = false, masters = false, groups = false, music = false; };

constexpr int kRandoGenes = 18, kRandoShops = 40, kRandoShopSize = 23, kRandoWho = 7, kRandoLevels = 99;

const std::vector<Bof3Place> &bof3_rando_places();      /* the original game's */
const std::vector<Bof3Foe> &bof3_rando_foes();
const char *bof3_rando_map(int map);
uint32_t bof3_rando_foe_name(const uint8_t *nine);

uint64_t bof3_rando_key(const std::string &seed, const Bof3RandoChoice &choice);
std::string bof3_rando_hash(uint64_t key);              /* eight letters and digits, the name of the save folder */

std::vector<Bof3Thing> bof3_rando_things(uint64_t key, const Bof3RandoChoice &choice);          /* by place */
std::vector<Bof3Foe> bof3_rando_drops(uint64_t key, const Bof3RandoChoice &choice);             /* by foe */
std::vector<uint8_t> bof3_rando_genes(uint64_t key, const Bof3RandoChoice &choice);             /* the gene found where gene n was */
bool bof3_rando_gene_moves(int gene);
/* lessons[a]: what a master teaches in place of ability a. */
std::vector<uint8_t> bof3_rando_lessons(uint64_t key, const Bof3RandoChoice &choice);
const std::vector<uint8_t> &bof3_rando_lesson_list();   /* everything masters teach */
/* tracks[t]: what a place plays in place of track t. Only the long songs of places take part. */
std::vector<uint8_t> bof3_rando_tracks(uint64_t key, const Bof3RandoChoice &choice);
const std::vector<uint8_t> &bof3_rando_track_list();
/* The eight groups of nine bytes that a map's random battles are drawn from: eight places and how often. Whoever stands in a
 * group that can be drawn changes places with others of the same map; a group for a scene has 0 in the last byte and stays. */
bool bof3_rando_groups(uint64_t key, const Bof3RandoChoice &choice, int map, uint8_t *groups);
/* What is on sale: 40 shops of 23 bytes, changed in place. */
void bof3_rando_shops(uint64_t key, const Bof3RandoChoice &choice, uint8_t *table);
/* spells[who * 256 + a]: what a character learns in place of ability a. `levels`: 7 * 99 rows of 8 bytes, the abilities in
 * bytes 6 and 7. `kind[a]`: healing, assisting, attacking, skill; a list of each has room for ten. */
std::vector<uint8_t> bof3_rando_spells(uint64_t key, const Bof3RandoChoice &choice, const uint8_t *levels, const uint8_t *kind);
