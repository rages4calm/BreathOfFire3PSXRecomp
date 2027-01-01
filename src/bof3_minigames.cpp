/* The small games the story makes everyone play: a word on how each one works, or the game plays them itself. It only
 * presses the buttons a player would press, so the game's own rules decide. Names and numbers are from bof3-decomp
 * (area068_13.c, area075_13.c, area077_14.c, area128_13.c, scena01, menu/shisu). */
#include "bof3_where.h"
#include "bof3_options.h"
#include "bof3_touch.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"

#include <cstdio>

void bof3_definitive_buttons();                        /* bof3_definitive.cpp */

namespace {

constexpr uint32_t kReadPads = us(0x8014AFC0);             /* SYS_UpdateKeyState(): once for every step of the game */
constexpr uint32_t kPad = us(0x80145AA4);                  /* g_PadStates[0]: held, held before, newly pressed */
constexpr uint32_t kMasks = us(0x80145AB4);               /* the buttons set for each job */
constexpr uint32_t kGameMode = us(0x80143B90), kArea = us(0x80143F00);
constexpr uint32_t kScene = us(0x80146870);                /* g_ScenarioState */
constexpr uint32_t kVars = us(0x80146864), kMenuStep = us(0x80148650);
constexpr uint32_t kRope = us(0x801F58C0), kShisu = us(0x801DA028), kSpawned = us(0x80143FC8), kSpawnedSize = 0x74;
constexpr uint32_t kLower = us(0x801F4DFC), kLift = us(0x801F4E00), kPresses = us(0x801F4E04), kDown = us(0x801F4E08);

enum { FIELD = 2, SHISU_MENU = 10 };
enum { UP = 0x1000, RIGHT = 0x2000, DOWN = 0x4000, LEFT = 0x8000 };
enum { SPEAK = 0, ACTION = 6, CONFIRM = 7 };           /* places in kMasks */
enum Game { NONE, WOOD, NEEDLE, ROPE, ENGINE, WELL, MEAL, GAMES };

#ifdef BOF3_JAPAN
#define TALK_BUTTON "CIRCLE"
#define ACTION_BUTTON "CROSS"
#else
#define TALK_BUTTON "CROSS"
#define ACTION_BUTTON "TRIANGLE"
#endif
const char *const kHow[GAMES] = {        /* the box holds three short lines */
    nullptr,
    "Wood: press " ACTION_BUTTON " while the log is in the air. Sixteen logs in thirty seconds.",
    "Needle: press " TALK_BUTTON " when it stands in the middle and the light is nearest.",
    "Rope: tap " TALK_BUTTON " while the foreman pulls. Stop the moment he rests. Stay level with your partner.",
    "Engine: put in A 2, C 3, D 2, F 1 and H 2, then press " ACTION_BUTTON ".",
    "Well: count your " ACTION_BUTTON " presses to the splash. Tap left and right, then " TALK_BUTTON " exactly as often as " ACTION_BUTTON ".",
    "Shisu: one mackerel and nine shaly seeds. Knead once, then End.",
};

int byte(uint32_t at) { return psx_mod_read_byte(at); }
int button_for(int job) { return psx_mod_read_half(kMasks + 2 * job); }

Game now() {
    const int mode = byte(kGameMode);
    if (mode == SHISU_MENU) return MEAL;
    if (mode != FIELD) return NONE;
    const int area = psx_mod_read_half(kArea), story = byte(kScene), step = byte(kScene + 4), sub = byte(kScene + 5);
    if (area == 8 && story == 1 && step == 6 && (sub == 18 || sub == 19)) return WOOD;
    if (area == 77 && story == 6 && step == 13 && sub >= 2) return NEEDLE;
    if (area == 75 && story == 10 && byte(kRope) == 2) return ROPE;
    if (area == 128 && story == 10 && step == 4 && sub == 4) return ENGINE;
    if (area == 68 && story == 11 && step == 5 && sub == 7) return WELL;
    return NONE;
}

int s_wait = 0, s_done = 0;                            /* steps until the next press; presses made in this game */

int later(int steps, int button) { s_wait = steps; ++s_done; return button; }

int needle(int confirm) {
    for (uint32_t i = 0; i < 20; ++i) {
        const uint32_t at = kSpawned + i * kSpawnedSize;
        const int height = byte(at + 0x2E);
        if (byte(at) && byte(at + 5) == 0x45 && byte(at + 1) == 2 && byte(at + 0x36) == 8 && height >= 28 && height <= 32)
            return later(30, confirm);
    }
    return 0;
}

int rope() {
    const int pose = byte(kRope + 3), own = psx_mod_read_half(kRope + 10), partner = psx_mod_read_half(kRope + 12);
    return (pose == 1 || pose == 2) && (own >= partner - 40 || byte(kRope + 8) > 6) ? later(1, button_for(SPEAK)) : 0;
}

int engine(int confirm) {
    static const int presses[] = {1, 1, 0, 0, 1, 1, 1, 0, 1, 1, 0, 0, 1, 0, 0, 1, 1};
    const int n = s_done;
    if (n < (int)(sizeof presses / sizeof *presses)) return later(6, presses[n] ? confirm : DOWN);
    return later(30, button_for(ACTION));
}

int well() {
    const int down = psx_mod_read_half(kDown), presses = psx_mod_read_half(kPresses);
    if (byte(kLower)) return later(5, button_for(ACTION));             /* the same pace up as down: a pause fails it */
    if (!down) return 0;
    if (presses == down && byte(kLift) && s_done < 1000) return s_done = 1000, s_wait = 10, 0;       /* the splash */
    if (presses == down && s_done >= 1008) return 0;
    if (s_done < 1008) return later(15, s_done & 1 ? RIGHT : LEFT);
    return presses < down && byte(kLift) ? later(5, button_for(SPEAK)) : 0;
}

int meal(int confirm) {
    const int step = byte(kMenuStep), sub = byte(kMenuStep + 1), row = byte(kShisu + 10);
    const bool fish = byte(kShisu + 4) != 0, seeds = byte(kShisu + 5) >= 9;
    if (step != 2 || sub > 1) return 0;
    if (!sub) return later(6, !fish || !seeds ? DOWN : (byte(kShisu + 9) != 0) == (byte(kShisu + 8) != 0) ? confirm : RIGHT);
    if (seeds) return later(6, UP);
    return later(6, row == 0 ? fish ? DOWN : confirm : row == 1 ? confirm : UP);
}

int read_pads(CPUState *cpu) {
    static Game last = NONE;
    const int help = bof3_option_index("fixes.minigames");
    func_override_call_original(cpu);
    bof3_definitive_buttons();
    const Game game = help > 0 ? now() : NONE;
    if (game != last) {
        s_wait = 20;
        s_done = 0;
        if (help == 1 && game != NONE) host_osd_push(kHow[game], 12000);
    }
    last = game;
    if (help != 2 || game == NONE) return 1;
    int button = 0;
    const int confirm = button_for(CONFIRM);
    if (s_wait > 0) --s_wait;
    else switch (game) {
        case WOOD: button = byte(kVars + 2) == 2 && !byte(kVars + 1) ? later(1, button_for(ACTION)) : 0; break;
        case NEEDLE: button = needle(confirm); break;
        case ROPE: button = rope(); break;
        case ENGINE: button = engine(confirm); break;
        case WELL: button = well(); break;
        case MEAL: button = meal(confirm); break;
        default: break;
    }
    psx_mod_write_half(kPad, (uint16_t)button);
    psx_mod_write_half(kPad + 2, 0);
    psx_mod_write_half(kPad + 4, (uint16_t)button);
    return 1;
}

struct Register {
    Register() { func_override_add("bof3.fixes.minigames", kReadPads, read_pads, FO_CREDIT_SELF); }
} s_register;

}  // namespace

/* The needle goes by the jobs of the buttons and the rope by Talk; the others take the buttons themselves. */
bool bof3_minigame_signs(void) { const Game game = now(); return game == WOOD || game == ENGINE || game == WELL; }
