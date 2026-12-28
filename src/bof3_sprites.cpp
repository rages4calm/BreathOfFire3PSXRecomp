/* The pictures of the people, on their way to the picture memory. Always on.
 *
 * Whoever takes a new pose puts its picture on a list, and the next step of the game sends the list off. The game does not
 * look whether the list is full (20 places), nor whether what it sends is a picture. One too many overwrites where the
 * first ones go, and anything that is no picture can be as large as the whole picture memory: letters, windows and walls
 * are gone then, and the letters only come back when the game is started again. Here a full list is sent off at once, and
 * what cannot be a picture is left out and named in the log. Names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_loader.h"
#include "bof3_memory.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"
#include <cstdio>

namespace {

constexpr uint32_t kSelect = us(0x8014DC08), kSend = us(0x8014E6D0);           /* Actor_SelectSprite, GFX_UpdateTransferQueue */
constexpr uint32_t kDrawSync = us(0x8017B3CC);
constexpr uint32_t kSelectCode[] = {code(0x8014DC08, 0, 0x3C061F80), code(0x8014DC08, 1, 0x8CC60044)};
constexpr uint32_t kSendCode[] = {code(0x8014E6D0, 2, 0x27BDFFB0), code(0x8014E6D0, 3, 0xAFB00038)};
constexpr uint32_t kCount = us(0x80145A00), kFrom = us(0x80145A04), kTo = us(0x80145A54), kRoom = us(0x801459FC);   /* g_GfxTransfer..., g_GfxUploadCursor */
constexpr uint32_t kPlaces = 20, kLargest = 256;       /* a page of the picture memory is 64 wide and 256 high; the largest picture has four */
constexpr uint32_t kScratch = 0x1F800000, kScratchWords = 128;

uint32_t s_places = kPlaces, s_most, s_early, s_refused;

/* A picture that can be one: it lies in the game's memory and stays inside the picture memory. */
bool real(uint32_t from, uint32_t x, uint32_t y) {
    if (from < 0x80010000 || from > 0x801FFFF0 || from & 3) return false;
    const uint32_t w = psx_mod_read_half(from), h = psx_mod_read_half(from + 2);
    return w && h && w <= kLargest && h <= kLargest && x + w <= 1024 && y + h <= 512;
}

int send(CPUState *) {
    const uint32_t count = psx_mod_read_byte(kCount);
    if (!count || psx_mod_read_word(kSend + 8) != kSendCode[0] || psx_mod_read_word(kSend + 12) != kSendCode[1]) return 0;
    if (count > s_most) s_most = count;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count && i < kPlaces; ++i) {
        const uint32_t from = psx_mod_read_word(kFrom + 4 * i), x = psx_mod_read_half(kTo + 2 * i), y = psx_mod_read_half(kTo + 2 * (kPlaces + i));
        if (!real(from, x, y)) {
            if (s_refused++ < 20) std::fprintf(stderr, "[sprites] no picture at %08X (%08X), wanted at %u, %u\n", from, from >= 0x80010000 && from < 0x80200000 ? psx_mod_read_word(from & ~3u) : 0, x, y);
            continue;
        }
        if (kept != i) {
            psx_mod_write_word(kFrom + 4 * kept, from);
            psx_mod_write_half(kTo + 2 * kept, (uint16_t)x);
            psx_mod_write_half(kTo + 2 * (kPlaces + kept), (uint16_t)y);
        }
        ++kept;
    }
    if (kept != count) psx_mod_write_byte(kCount, (uint8_t)kept);
    return 0;
}

/* The list is full: it goes now, once the picture before is drawn. The game's small threads have little room, so this has its own.
 * Unpacking works in the first half of the scratchpad, where the game also keeps whose turn it is: that half is put back. */
int select(CPUState *cpu) {
    if (psx_mod_read_byte(kCount) < s_places || psx_mod_read_word(kSelect) != kSelectCode[0] || psx_mod_read_word(kSelect + 4) != kSelectCode[1]) return 0;
    const uint32_t ours = bof3_memory(MEMORY_KEPT);
    if (!ours) return 0;
    const uint32_t stack = cpu->gpr[29], room = psx_mod_read_word(kRoom), number = cpu->gpr[4], back = cpu->gpr[31];
    uint32_t scratch[kScratchWords];
    for (uint32_t i = 0; i < kScratchWords; ++i) scratch[i] = psx_mod_read_word(kScratch + 4 * i);
    cpu->gpr[29] = ours + 0x4000;
    psx_mod_call_guest(cpu, kDrawSync, kSelect, 0, 0, 0, 0);
    psx_mod_call_guest(cpu, kSend, kSelect, 0, 0, 0, 0);
    psx_mod_call_guest(cpu, kDrawSync, kSelect, 0, 0, 0, 0);
    psx_mod_write_word(kRoom, room);
    for (uint32_t i = 0; i < kScratchWords; ++i) psx_mod_write_word(kScratch + 4 * i, scratch[i]);
    cpu->gpr[29] = stack; cpu->gpr[4] = number; cpu->gpr[31] = back;
    ++s_early;
    return 0;
}

/* For the test robot: "places N" makes the list shorter; the answer is the longest list, how many went early, how many were refused. */
int command(const char *args, char *reply, int cap) {
    unsigned n = 0;
    if (std::sscanf(args ? args : "", "places %u", &n) == 1 && n && n <= kPlaces) s_places = n;
    std::snprintf(reply, (size_t)cap, "%u %u %u", s_most, s_early, s_refused);
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.sprites.select", kSelect, select, FO_CREDIT_SELF);
        func_override_add("bof3.sprites.send", kSend, send, FO_CREDIT_SELF);
        psx_mod_register_command("bof3.sprites", command);
    }
} s_register;

}  // namespace

void bof3_sprites_say(void) {
    if (s_early || s_refused) std::fprintf(stderr, "[sprites] the list was full %u times, %u were no pictures\n", s_early, s_refused);
    s_early = s_refused = 0;
}
