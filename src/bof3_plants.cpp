/* Trees, bushes and other plants of the maps. The game shows each as two or three flat pictures that cross in the middle. With the
 * new plants (made for this port, assets/plants) that would show the same detailed tree three times inside itself, so then one
 * picture is drawn, turned to the camera. And wind: the top of a plant sways a little, its foot stays where it is.
 * Nothing of this is written into the game's own tables for longer than one plant takes to draw. */
#include "bof3_options.h"
#include "bof3_plants.h"
#include "bof3_light.h"
#include "bof3_where.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

#include <cmath>
#include <cstring>
#include <iterator>

namespace {
constexpr uint32_t kDraw = us(0x8015642C), kDrawEnd = us(0x8015684C), kThreeCorners = us(0x801794F8), kFourCorners = us(0x80179588);
constexpr uint32_t kCounts = us(0x8017F79C), kCornerX = us(0x8017F7A8), kCornerY = us(0x8017F814), kHeights = us(0x8017F880), kArea = us(0x80143F00);
constexpr uint32_t kCell = 0x1F800000, kVectors = 0x1F800014;      /* scratchpad: the cell's place, four corners of 8 bytes: top and foot of one side, then of the other */

bool s_new, s_wind;
int s_kind = -1;                                       /* the plant being drawn, 0 to 8 */
unsigned s_time;                                       /* pictures */
double s_right[2], s_lean;                             /* to the right on the screen, on the map; how far the top is from its place */

int half(uint32_t at) { return (int16_t)psx_mod_read_half(at); }

/* Things that do not bend: a stump, cacti and the dark giants of the deep wood. */
bool stiff(uint32_t area, int kind) {
    static const struct { uint8_t area, kind; } things[] = {{23, 5}, {151, 2}, {152, 5}, {53, 5}, {90, 5}};
    for (const auto &t : things) if (t.area == area && t.kind == kind) return true;
    return false;
}

/* Gusts wander over the map, so neighbours move nearly together, but never all of them at once. */
double sway(int x, int y, int height) {
    const double t = s_time / 30.0, cx = x / 128.0, cy = y / 128.0, along = cx * 0.35 - cy * 0.22;
    const double gust = 0.55 + 0.45 * std::sin(t * 0.43 - along * 0.6), swing = std::sin(t * 1.9 - along * 2.1) + 0.45 * std::sin(t * 3.3 + cx * 1.7 + cy * 2.9);
    return height * 0.013 * (0.35 + gust * (0.6 + swing));
}

void camera(const CPUState *cpu) {
    const double x = (int16_t)(cpu->gte_ctrl[0] & 0xFFFF), y = (int16_t)(cpu->gte_ctrl[0] >> 16), l = std::hypot(x, y);
    s_right[0] = l > 0 ? x / l : 0.7071;
    s_right[1] = l > 0 ? y / l : -0.7071;
}

void put(int corner, double x, double y) {
    psx_mod_write_half(kVectors + 8 * (uint32_t)corner, (uint16_t)(int16_t)std::lround(x));
    psx_mod_write_half(kVectors + 8 * (uint32_t)corner + 2, (uint16_t)(int16_t)std::lround(y));
}

/* The middle of the plant, top and foot. How far the wind moves the top is only worked out here. The corners go to the GTE as whole
 * steps on the map and come back as whole dots, each by itself: a top moved there jerks, and the plant grows and shrinks with it. So all
 * upper corners are moved together, on the screen, before the list is sent (bof3_light.cpp). */
int three(CPUState *cpu) {
    if (s_kind < 0 || cpu->gpr[31] < kDraw || cpu->gpr[31] >= kDrawEnd) return 0;
    camera(cpu);
    const uint32_t area = psx_mod_read_half(kArea);
    s_lean = s_wind && bof3_open_air(area) && !stiff(area, s_kind) ? sway(half(kCell), half(kCell + 4), half(kHeights + 2 * (uint32_t)s_kind)) : 0;
    return 0;
}

/* The four outer corners of one of the crossing pictures: the only one of a new plant looks at the camera. */
int four(CPUState *cpu) {
    if (!s_new || s_kind < 0 || cpu->gpr[31] < kDraw || cpu->gpr[31] >= kDrawEnd) return 0;
    const uint32_t mine = 12 * (uint32_t)s_kind;
    for (int i = 0; i < 4; ++i) {
        const double wide = std::hypot(half(kCornerX + mine), half(kCornerY + mine)) * (i < 2 ? BOF3_PLANT_FIRST : -BOF3_PLANT_FIRST);
        put(i, half(kCell) + s_right[0] * wide, half(kCell + 4) + s_right[1] * wide);
    }
    return 0;
}

struct Register {
    Register() {
        func_override_add("bof3.plants.middle", kThreeCorners, three, FO_CREDIT_SELF);
        func_override_add("bof3.plants.corners", kFourCorners, four, FO_CREDIT_SELF);
    }
} s_register;
}  // namespace

void bof3_plants_step() {
    static unsigned seen = ~0u;
    if (seen == bof3_options_generation) return;
    seen = bof3_options_generation;
#ifndef __ANDROID__
    s_new = !std::strcmp(bof3_option_get("picture.plants"), "true");
#endif
    s_wind = !std::strcmp(bof3_option_get("picture.wind"), "true");
}

/* The wind goes by the pictures drawn. The game asks for the blank many times in each picture, and a clock there ran nine times too fast. */
void bof3_plants_picture() { ++s_time; }

bool bof3_plants_on() { return s_new || s_wind; }
double bof3_plants_sway() { return s_kind < 0 ? 0 : s_lean; }

/* From bof3_smooth.cpp, round the game's own code for one plant: Area_DrawCellSpritePairs. */
uint32_t bof3_plants_begin(uint32_t record) {
    s_lean = 0;
    s_kind = (int)(psx_mod_read_byte(record + 3) & 15) - 1;
    if (s_kind < 0 || s_kind > 8) { s_kind = -1; return 0; }
    const uint32_t count = psx_mod_read_byte(kCounts + (uint32_t)s_kind);
    if (s_new && count > 1) psx_mod_write_byte(kCounts + (uint32_t)s_kind, 1);
    return count;
}
void bof3_plants_end(uint32_t count) {
    if (s_kind >= 0 && s_new && count > 1) psx_mod_write_byte(kCounts + (uint32_t)s_kind, (uint8_t)count);
    s_kind = -1;
}
