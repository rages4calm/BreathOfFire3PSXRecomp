/* The addresses in this source are those of the American game. The Japanese, French, German and British ones are the same program with
 * everything a little further along: us(...) says where a thing lies in the game this is built for, and code(...) what an
 * instruction there reads. Both are looked up while compiling, in src/japan_where.inc and the files like it; one that is
 * not in it does not compile. After adding one, run tools/make_region_map.py for each. */
#pragma once
#include <cstdint>

/* A thing, a weapon, an ability: the name comes first, 12 letters here and 8 there, and the rest follows. */
#ifdef BOF3_JAPAN
inline constexpr uint32_t kNameBytes = 8;
#else
inline constexpr uint32_t kNameBytes = 12;
#endif

enum : int { GAME_USA = 1, GAME_JAPAN = 2, GAME_FRANCE = 4, GAME_GERMANY = 8, GAME_BRITAIN = 16 };       /* Bof3Option::not_in */
#if defined(BOF3_JAPAN)
inline constexpr int kGame = GAME_JAPAN;
#define BOF3_REGION "japan"             /* the folder of its saves */
#define BOF3_SERIAL "SLPS-00990"
#elif defined(BOF3_FRANCE)
inline constexpr int kGame = GAME_FRANCE;
#define BOF3_REGION "france"
#define BOF3_SERIAL "SLES-01319"
#define BOF3_EUROPE
#elif defined(BOF3_GERMANY)
inline constexpr int kGame = GAME_GERMANY;
#define BOF3_REGION "germany"
#define BOF3_SERIAL "SLES-01320"
#define BOF3_EUROPE
#elif defined(BOF3_BRITAIN)
inline constexpr int kGame = GAME_BRITAIN;
#define BOF3_REGION "britain"
#define BOF3_SERIAL "SLES-01304"
#define BOF3_EUROPE
#else
inline constexpr int kGame = GAME_USA;
#define BOF3_REGION ""
#define BOF3_SERIAL "SLUS-00422"
#endif
inline constexpr bool kJapan = kGame == GAME_JAPAN, kEurope = kGame == GAME_FRANCE || kGame == GAME_GERMANY || kGame == GAME_BRITAIN;

#ifdef BOF3_JAPAN
/* Which face button says yes, runs, opens the menu and goes back, as long as the player has not moved them. */
inline constexpr uint32_t kFaceYes = 1 << 5, kFaceRun = 1 << 7, kFaceMenu = 1 << 4, kFaceBack = 1 << 6;
#else
inline constexpr uint32_t kFaceYes = 1 << 6, kFaceRun = 1 << 5, kFaceMenu = 1 << 7, kFaceBack = 1 << 4;
#endif

#if defined(BOF3_JAPAN) || defined(BOF3_EUROPE)
namespace bof3_where {
struct Place { uint32_t american, here; };
struct Instruction { uint32_t at; int index; uint32_t here; };
inline constexpr Place kPlaces[] = {
#ifdef BOF3_JAPAN
#include "japan_where.inc"
#elif defined(BOF3_FRANCE)
#include "france_where.inc"
#elif defined(BOF3_GERMANY)
#include "germany_where.inc"
#else
#include "britain_where.inc"
#endif
};
inline constexpr Instruction kInstructions[] = {
#ifdef BOF3_JAPAN
#include "japan_code.inc"
#elif defined(BOF3_FRANCE)
#include "france_code.inc"
#elif defined(BOF3_GERMANY)
#include "germany_code.inc"
#else
#include "britain_code.inc"
#endif
};
}  // namespace bof3_where

consteval uint32_t us(uint32_t american) {
    for (const auto &p : bof3_where::kPlaces) if (p.american == american) return p.here;
    throw "not in the list of this game's addresses";
}
consteval uint32_t code(uint32_t american, int index, uint32_t) {
    for (const auto &i : bof3_where::kInstructions) if (i.at == american && i.index == index) return i.here;
    throw "not in the list of this game's instructions";
}
#else
consteval uint32_t us(uint32_t american) { return american; }
consteval uint32_t code(uint32_t, int, uint32_t american) { return american; }
#endif
