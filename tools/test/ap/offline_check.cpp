/* Proves that a game begun before the server ever answered is still there afterwards: python tools/test/ap/offline_check.py
 * builds and runs this. The game's side of Archipelago is the real one; the server's answers and the console's memory are
 * made up here. */
#include "../../../src/bof3_ap.h"
#include "../../../src/bof3_ap_net.h"
#include "../../../src/bof3_options.h"
#include "../../../src/bof3_rando.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>

static std::string s_folder, s_slot, s_room;
static int s_state;

extern "C" {
const char *bof3_folder(void) { return s_folder.c_str(); }
const Bof3Option *bof3_option_find(const char *) { return nullptr; }
int bof3_hack_blocks(const Bof3Option *) { return 0; }
int bof3_option_index(const char *) { return 0; }
int bof3_option_set(const char *, const char *) { return 1; }
int func_override_add(const char *, uint32_t, FuncOverrideFn, int32_t) { return 0; }
void func_override_call_original(CPUState *) {}
void host_osd_push(const char *, int) {}
static std::map<uint32_t, uint8_t> s_memory;
uint8_t psx_mod_read_byte(uint32_t a) { const auto it = s_memory.find(a); return it == s_memory.end() ? 0 : it->second; }
void psx_mod_write_byte(uint32_t a, uint8_t v) { s_memory[a] = v; }
uint16_t psx_mod_read_half(uint32_t a) { return (uint16_t)(psx_mod_read_byte(a) | psx_mod_read_byte(a + 1) << 8); }
uint32_t psx_mod_read_word(uint32_t a) { return psx_mod_read_half(a) | (uint32_t)psx_mod_read_half(a + 2) << 16; }
void psx_mod_write_word(uint32_t a, uint32_t v) { for (uint32_t i = 0; i < 4; ++i) s_memory[a + i] = (uint8_t)(v >> 8 * i); }
uint32_t psx_mod_call_guest(CPUState *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) { return 0; }

void Bof3ApNetStart(const Bof3ApNetConfig *) {}
int Bof3ApNetStatus(char *text, size_t cap) { if (text && cap) text[0] = 0; return s_state; }
int Bof3ApNetWaitRoom(int, char *seed, size_t cap) { if (s_room.empty()) return 0; std::snprintf(seed, cap, "%s", s_room.c_str()); return 1; }
int Bof3ApNetSlot(void) { return 1; }
int Bof3ApNetReceivedCount(void) { return 0; }
int Bof3ApNetReceived(int, Bof3ApNetItem *) { return 0; }
int Bof3ApNetScout(int64_t, Bof3ApNetItem *) { return 0; }
int Bof3ApNetItemName(int64_t, int, char *, size_t) { return 0; }
int Bof3ApNetLocationName(int64_t, int, char *, size_t) { return 0; }
int Bof3ApNetTakeHint(Bof3ApNetHint *) { return 0; }
int Bof3ApNetPlayerName(int, char *, size_t) { return 0; }
int Bof3ApNetPlayerGameIs(int, const char *) { return 0; }
void Bof3ApNetCheckLocations(const int64_t *, int) {}
void Bof3ApNetGoal(void) {}
void Bof3ApNetSetScoutList(const int64_t *, int) {}
int Bof3ApNetLocationInRoom(int64_t) { return -1; }
int Bof3ApNetSlotDeathLink(void) { return -1; }
void Bof3ApNetSetDeathLink(int) {}
int Bof3ApNetDeathLink(void) { return 0; }
void Bof3ApNetSendDeath(const char *) {}
int Bof3ApNetTakeDeath(char *, size_t, char *, size_t) { return 0; }
}
std::string bof3_ini_row(const char *id) { return !std::strcmp(id, "archipelago.enabled") ? "true" : !std::strcmp(id, "archipelago.slot") ? s_slot : ""; }
std::string bof3_rando_name(const Bof3Thing &) { return "?"; }
const char *bof3_guide_gene(int) { return "?"; }

/* One start of the game: program FOLDER SLOT ROOM-AT-THE-START ROOM-LATER ("-": no answer). Prints the folder for the saves. */
int main(int, char **argv) {
    const auto answer = [](const char *text) { return std::string(std::strcmp(text, "-") ? text : ""); };
    s_folder = std::string(argv[1]) + "/";
    s_slot = argv[2];
    s_room = answer(argv[3]);
    const std::string saves = bof3_ap_start();
    std::filesystem::create_directories(std::filesystem::u8path(s_folder + "saves/" + saves));      /* as bof3_rando_start() does */
    s_state = s_room.empty() ? kBof3ApNet_Connecting : kBof3ApNet_Connected;
    bof3_ap_step();
    if (s_room.empty() && !(s_room = answer(argv[4])).empty()) { s_state = kBof3ApNet_Connected; bof3_ap_step(); }
    std::printf("%s\n", saves.c_str());
    return 0;
}
