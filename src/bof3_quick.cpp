/* The option "Transitions": where one only waits, the wait gets shorter. That is the dark at a door and around a menu, the
 * turn of a page in a conversation, the labels at the title, and the dark before a game begins or goes on. A button ends a
 * message in a battle and the night at an inn or a camp. Scenes of the story keep their own time: people, music and pictures belong together there.
 * Names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_quick.h"
#include "bof3_options.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

namespace {

constexpr uint32_t kGameMode = us(0x80143B90);             /* 1: a map is being loaded and set up */
constexpr uint32_t kEffect = us(0x80143C40);               /* g_SysThreads[2].state: a fade is running */
constexpr uint32_t kScript = us(0x80146258);               /* bit 8: a scene is */
constexpr uint32_t kModes = us(0x801971E8), kModesEnd = us(0x801979D4); /* Game_UpdateAreaLoad to Game_MenuReturn: doors and the menu */
constexpr uint32_t kPressed = us(0x80145AA4) + 4;

constexpr uint32_t kPageEnd = us(0x8015102C);              /* UI_MessagePhaseEnd: takes a page away in 13 steps, then waits 8 */
constexpr uint32_t kMessage = us(0x801490A0);              /* g_UIMessageState: state, step, ..., count at 6 */

constexpr uint32_t kHold = us(0x801EA8F4);                 /* Battle_HoldMessagePanel */
constexpr uint32_t kHoldCode[] = {code(0x801EA8F4, 0, 0x27BDFFE8), code(0x801EA8F4, 1, 0xAFBF0010), code(0x801EA8F4, 2, 0x0C07AAAE), code(0x801EA8F4, 3, 0x00000000)};
constexpr uint32_t kMessages = us(0x801EB5B0), kReading = us(0x801EBF04);   /* sixteen of 8 bytes: flags, steps left */
constexpr uint32_t kBanner = us(0x801DE754);               /* Battle_RunBannerEvent */
constexpr uint32_t kBannerCode[] = {code(0x801DE754, 0, 0x27BDFFE8), code(0x801DE754, 1, 0x3C05801F), code(0x801DE754, 2, 0x8CA5B4DC), code(0x801DE754, 3, 0x3C048014)};
constexpr uint32_t kEvent = us(0x801EB4DC);                /* g_BattleCurrentEvent: steps left at 8 */

constexpr uint32_t kInn = us(0x801D43F0), kCamp = us(0x801D65EC);      /* Menu_InnRestWaitJingle, Shop_CampRestWaitJingle */
constexpr uint32_t kNightCode[] = {code(0x801D43F0, 0, 0x27BDFFE8), code(0x801D43F0, 1, 0xAFBF0010), code(0x801D43F0, 2, 0x0C075BA5), code(0x801D43F0, 3, 0x00000000)};
constexpr uint32_t kSceneInn = us(0x801A802C);             /* Scene_RunInn: the same night, asked for in a conversation */
constexpr uint32_t kSceneInnCode[] = {code(0x801A802C, 0, 0x3C038014), code(0x801A802C, 1, 0x806348EC), code(0x801A802C, 2, 0x27BDFFE8), code(0x801A802C, 3, 0x2C620018)};
constexpr uint32_t kSceneStep = us(0x801448EC);            /* g_SaveData.scene_event.step: 2 and 22 wait for the melody */
constexpr uint32_t kAtLeast = us(0x80148654);              /* steps left */
/* g_SndXA.end_sector: the melody ends when the disc has got this far. (The game has a stop_requested as well, which it never
 * uses: once set, its voice player never comes to rest again.) */
constexpr uint32_t kVoiceEnd = us(0x80146810);

/* The start menu: Menu_LoadGameReportStatus says "loaded" for two seconds; SAVE_RunLoadRestore and Menu_StartNewGame wait
 * one second for a fade of half a second. */
constexpr uint32_t kLoaded = us(0x801E5C68), kGoOn = us(0x801E5FD4), kNewGame = us(0x801E2584);
constexpr uint32_t kLoadedCode[] = {code(0x801E5C68, 0, 0x3C048014), code(0x801E5C68, 1, 0x90844953), code(0x801E5C68, 2, 0x27BDFFE0), code(0x801E5C68, 3, 0xAFB00018)};
constexpr uint32_t kGoOnCode[] = {code(0x801E5FD4, 0, 0x3C03801F), code(0x801E5FD4, 1, 0x9063D7F0), code(0x801E5FD4, 2, 0x27BDFFE0), code(0x801E5FD4, 3, 0xAFBF0018)};
constexpr uint32_t kNewGameCode[] = {code(0x801E2584, 0, 0x27BDFFE0), code(0x801E2584, 1, 0x3C028015), code(0x801E2584, 2, 0x2442865F), code(0x801E2584, 3, 0xAFBF001C)};
constexpr uint32_t kCardStatus = us(0x8018E228), kGoOnLeft = us(0x801ED7F0), kNewGameLeft = us(0x8014865F);

bool s_door = false;                                   /* the fade that runs belongs to a door or the menu */
int s_calm = 0;

int page_end(CPUState *cpu) {
    if (!bof3_quick()) return 0;
    for (int i = 0; i < 4; ++i) {
        func_override_call_original(cpu);
        if (psx_mod_read_byte(kMessage + 1)) continue;
        if (psx_mod_read_byte(kMessage) == 1 && psx_mod_read_byte(kMessage + 6) == 8) psx_mod_write_byte(kMessage + 6, 1);
        break;
    }
    return 1;
}

int hold(CPUState *) {
    const uint32_t message = kMessages + 8 * (psx_mod_read_byte(kReading) & 15u);
    if (bof3_quick() && psx_mod_read_half(kPressed) && psx_mod_read_byte(message) & 2 && psx_mod_read_byte(message + 1) != 0xFF)
        psx_mod_write_byte(message + 1, 1);
    return 0;
}

int banner(CPUState *) {
    const uint32_t left = psx_mod_read_word(kEvent) + 8;
    if (bof3_quick() && psx_mod_read_half(kPressed) && psx_mod_read_half(left) > 1 && psx_mod_read_half(left) != 0xFF)
        psx_mod_write_half(left, 1);
    return 0;
}

int night(CPUState *) {
    if (bof3_quick() && psx_mod_read_half(kPressed)) {
        psx_mod_write_word(kVoiceEnd, 0);
        psx_mod_write_byte(kAtLeast, 1);
    }
    return 0;
}

int scene_inn(CPUState *) {
    const uint8_t step = psx_mod_read_byte(kSceneStep);
    if ((step == 2 || step == 22) && bof3_quick() && psx_mod_read_half(kPressed)) psx_mod_write_word(kVoiceEnd, 0);
    return 0;
}

int at_most(uint32_t left, uint8_t steps) {
    if (bof3_quick() && psx_mod_read_byte(left) > steps) psx_mod_write_byte(left, steps);
    return 0;
}
int loaded(CPUState *) { return psx_mod_read_byte(kCardStatus) == 5 ? at_most(kAtLeast, 20) : 0; }
int go_on(CPUState *) { return at_most(kGoOnLeft, 17); }
int new_game(CPUState *) { return at_most(kNewGameLeft, 17); }

struct Register {
    Register() {
        func_override_add("bof3.quick.page", kPageEnd, page_end, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.message", kHold, hold, kHoldCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.banner", kBanner, banner, kBannerCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.inn", kInn, night, kNightCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.camp", kCamp, night, kNightCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.scene_inn", kSceneInn, scene_inn, kSceneInnCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.loaded", kLoaded, loaded, kLoadedCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.go_on", kGoOn, go_on, kGoOnCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.quick.new_game", kNewGame, new_game, kNewGameCode, 4, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace

bool bof3_quick() {
    static unsigned s_seen = 0;
    static bool s_quick = false;
    if (s_seen != bof3_options_generation) {
        s_seen = bof3_options_generation;
        s_quick = bof3_option_index("comfort.transitions") == 1;
    }
    return s_quick;
}

void bof3_quick_fade(uint32_t from) {
    s_door = bof3_quick() && from >= kModes && from < kModesEnd && !(psx_mod_read_half(kScript) & 0x100);
    s_calm = 0;
}

bool bof3_quick_hurry() {
    if (!s_door) return false;
    if (psx_mod_read_half(kScript) & 0x100) s_door = false;
    else if (psx_mod_read_half(kEffect) || psx_mod_read_byte(kGameMode) == 1) s_calm = 0;
    else if (++s_calm > 4) s_door = false;
    return s_door && !s_calm;
}
