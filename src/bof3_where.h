/* The addresses in this source are those of the American game. The Japanese one is the same program with everything a
 * little further along: us(...) says where a thing lies in the game this is built for, and code(...) what an instruction
 * there reads. Both are looked up while compiling, in src/japan_where.inc; one that is not in it does not compile. After
 * adding one, run tools/make_japan_map.py. */
#pragma once
#include <cstdint>

/* A thing, a weapon, an ability: the name comes first, 12 letters here and 8 there, and the rest follows. */
#ifdef BOF3_JAPAN
inline constexpr uint32_t kNameBytes = 8;
#else
inline constexpr uint32_t kNameBytes = 12;
#endif

#ifdef BOF3_JAPAN
inline constexpr bool kJapan = true;
/* Which face button says yes, runs, opens the menu and goes back, as long as the player has not moved them. */
inline constexpr uint32_t kFaceYes = 1 << 5, kFaceRun = 1 << 7, kFaceMenu = 1 << 4, kFaceBack = 1 << 6;
namespace bof3_where {
struct Place { uint32_t american, japanese; };
struct Instruction { uint32_t at; int index; uint32_t japanese; };
inline constexpr Place kPlaces[] = {
#include "japan_where.inc"
};
inline constexpr Instruction kInstructions[] = {
#include "japan_code.inc"
};
}  // namespace bof3_where

consteval uint32_t us(uint32_t american) {
    for (const auto &p : bof3_where::kPlaces) if (p.american == american) return p.japanese;
    throw "not in src/japan_where.inc";
}
consteval uint32_t code(uint32_t american, int index, uint32_t) {
    for (const auto &i : bof3_where::kInstructions) if (i.at == american && i.index == index) return i.japanese;
    throw "not in src/japan_code.inc";
}
#else
inline constexpr bool kJapan = false;
inline constexpr uint32_t kFaceYes = 1 << 6, kFaceRun = 1 << 5, kFaceMenu = 1 << 7, kFaceBack = 1 << 4;
consteval uint32_t us(uint32_t american) { return american; }
consteval uint32_t code(uint32_t, int, uint32_t american) { return american; }
#endif
