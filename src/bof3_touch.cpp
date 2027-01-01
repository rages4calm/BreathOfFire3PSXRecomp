/* Touch buttons, the game's half (Android). The buttons themselves are launcher/android/java/TouchOverlay.java.
 *
 * In: one word with what is pressed on the screen. It goes in where the game reads its controller (bof3_mouse.cpp), as the
 * button the player has given that job in the game's own settings, so "Menu" opens the menu whatever they chose.
 *
 * Out: what the player is doing, so the screen shows only the buttons that do something there. Where that is not known
 * (the opening, the title, a movie) every button is shown, with the PlayStation's own signs.
 *
 * Compiled everywhere, so the tests can press the same buttons on a computer (command bof3.touch). */
#include "bof3_where.h"
#include "bof3_options.h"
#include "bof3_touch.h"
#include "func_override.h"
#include "host_overlay.h"
#include "mod_plugins.h"
#include "psx_sdl.h"
#include "psx_savestate_menu.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" int psx_rewind_is_open(void);
extern "C" int psx_rewind_enabled(void);
extern "C" void replay_host_set_fast_forward(int enabled);

namespace {
constexpr uint32_t kGameMode = us(0x80143B90), kAreaFlags = us(0x80143F02), kMasks = us(0x80145AB4), kWorldMap = 1;
constexpr uint32_t kChapter = us(0x80146870), kTitleChapter = 16;     /* the demo and the title after it: scenes like any other, but only START gets out */
enum { SPEAK = 0, RUN = 1, MENU = 2, VIEW = 3, CHANGE = 4, ACTION = 6, CONFIRM = 7, CANCEL = 8 };     /* places in kMasks */
enum : uint32_t { A = 1, B = 2, X = 4, Y = 8, L = 16, R = 32, START = 64, SELECT = 128, UP = 256, RIGHT = 512, DOWN = 1024, LEFT = 2048 };
enum State { UNKNOWN = 0, FIELD = 1, DIALOGUE = 2, IN_MENU = 3, BATTLE = 4, PANEL = 5, STATES = 6, WORLD = 7 };
enum { CONTROLLER = 0x100, READY = 0x200, RUN_SHIFT = 10, REWIND = 0x1000, TAPS = 0x2000, STILL = 0x4000, TAKES_OFF = 0x8000, KEEPS = 0x10000 };
/* RUN: 2 bits, 1 hold the button to run, 2 always runs; STILL: the game waits for the page of the buttons; TAKES_OFF, KEEPS: what square does in this menu */

/* The screen's own thread writes and asks here, also while the game ends: nothing below may need more than these. */
std::atomic<uint32_t> s_pressed{0}, s_tapped{0};        /* now, and since the game last looked: a quick tap is over before it looks again */
std::atomic<int> s_state{UNKNOWN}, s_run{1}, s_below{0}, s_square{0};
std::atomic<Uint64> s_seen{0};                          /* when the game last read its controller */

/* Super Combo, the attack that asks for one of the four signs after the other: BMagic_SuperComboUpdate(), once for every step of it. */
constexpr uint32_t kCombo = us(0x801EEC28), kComboSigns = us(0x801F0A98);
int s_combo = 0;
int combo(CPUState *) {
    if (psx_mod_read_word(kComboSigns) == 0x80104020u) s_combo = 3;         /* circle, cross, triangle, square: other magic can lie here too */
    return 0;
}

/* Screens that say by themselves that they are open: each of these runs once for every step of its screen and nowhere else. Another
 * program can lie at the same place at another time, so the first two instructions say whether it is the one meant. */
enum Screen { LETTERS, DIAL, WEAR, WEAR_IN_BATTLE, INK, GENES, SCREENS };
struct Runs { uint32_t at, first, second; };
constexpr Runs kRuns[SCREENS] = {
    {us(0x801DA114), code(0x801DA114, 0, 0x3C048014), code(0x801DA114, 2, 0x27BDFFE0)},      /* Fairy_UpdateNameEntry(): words for the faeries, a name for the village */
    {us(0x801F2D80), code(0x801F2D80, 0, 0x3C031F80), code(0x801F2D80, 2, 0x3C028014)},      /* Area_HeShellsDialInput(): the three dials */
    {us(0x801D5A28), code(0x801D5A28, 0, 0x3C048014), code(0x801D5A28, 2, 0x27BDFFD8)},      /* Menu_EquipChooseSlot(): square takes the piece off */
    {us(0x80099568), code(0x80099568, 0, 0x3C028015), code(0x80099568, 2, 0x27BDFFB8)},      /* Battle_SelectEquipSlot(): the same in a battle */
    {us(0x801E032C), code(0x801E032C, 0, 0x3C038015), code(0x801E032C, 2, 0x3C048015)},      /* Menu_SkillInkSub2Step3(): square takes the skill away */
    {us(0x800A4D3C), code(0x800A4D3C, 0, 0x27BDFFE0), code(0x800A4D3C, 3, 0x2402005B)},      /* Battle_GeneLeftListPick(): square keeps the splice */
};
constexpr int kSecond[SCREENS] = {2, 2, 2, 2, 2, 3};
int s_ran[SCREENS] = {};
template <int screen> int ran(CPUState *) {
    const Runs &r = kRuns[screen];
    if (psx_mod_read_word(r.at) == r.first && psx_mod_read_word(r.at + 4 * kSecond[screen]) == r.second) s_ran[screen] = 3;
    return 0;
}

/* The masters' screens and those of the faeries' village. The game counts them as walking around: they run as an event of the place. */
constexpr uint32_t kSave = us(0x801448D8), kEvent = kSave + 0x13, kEventStep = kSave + 0x14;      /* g_SceneEventMode, g_SceneEventStep */
enum { MASTER = 4, FAERIES = 14, GAMES_AND_WORDS = 23, MUSIC = 24, COPIES = 25, REPORT = 26 };
bool event_menu(int mode) {
    if (mode != 2) return false;
    if (s_ran[DIAL] > 0) return true;
    const int event = psx_mod_read_byte(kEvent);
    return event == MASTER ? psx_mod_read_byte(kEventStep) <= 2 : event == FAERIES || (event >= GAMES_AND_WORDS && event <= REPORT);
}

/* The PlayStation's button for a job; `usual` before the game has made its list. */
uint32_t button(int job, uint32_t usual) {
    const uint32_t mask = psx_mod_read_half(kMasks + 2 * job);
    if (mask & usual || !mask) return usual;
    return mask & (0u - mask);
}
enum : uint32_t { L1 = 1 << 2, R1 = 1 << 3,
                  PS_SELECT = 1 << 8, PS_START = 1 << 11, PS_UP = 1 << 12, PS_RIGHT = 1 << 13, PS_DOWN = 1 << 14, PS_LEFT = 1 << 15 };
}  // namespace

/* Every step of the game: the buttons on the screen as the game's own. */
uint32_t bof3_touch_pad(void) {
    const int mode = psx_mod_read_half(kGameMode);
    const bool title = psx_mod_read_byte(kChapter) == kTitleChapter;
    const bool menu = !title && event_menu(mode), walking = !title && !menu && (mode == 2 || mode == 6);
    /* all four buttons, each with its sign, and each sends just that */
    const bool signs = (mode == 5 && s_combo > 0) || s_ran[LETTERS] > 0 || bof3_choosing_buttons() || (mode == 2 && bof3_minigame_signs());
    s_square = s_ran[WEAR] > 0 || s_ran[WEAR_IN_BATTLE] > 0 || s_ran[INK] > 0 ? TAKES_OFF : s_ran[GENES] > 0 ? KEEPS : 0;
    if (s_combo > 0) --s_combo;
    for (int &n : s_ran) if (n > 0) --n;
    const int state = title || signs ? UNKNOWN : walking ? (psx_mod_read_byte(kAreaFlags) & kWorldMap ? WORLD : FIELD)
                    : mode == 4 ? DIALOGUE : menu || mode == 3 || mode == 7 || mode == 9 || mode == 10 ? IN_MENU : mode == 5 ? BATTLE : UNKNOWN;
    s_state = state;
    s_run = !std::strcmp(bof3_option_get("comfort.run"), "button") ? 1 : 2;
    const Uint64 now = SDL_GetTicks(), before = s_seen.exchange(now);
    bof3_speed_step();
    const uint32_t tapped = s_tapped.exchange(0), t = s_pressed | (now - before < 250 ? tapped : 0);     /* not one from before a movie */
    if (!t) return 0;
    uint32_t out = 0;
    const auto job = [&](uint32_t pressed, int walk, int menu, uint32_t usual) {
        if (t & pressed) out |= walking ? button(walk, usual) : menu >= 0 ? button(menu, usual) : usual;
    };
    if (signs) out = (t & A ? 1u << 6 : 0) | (t & B ? 1u << 4 : 0) | (t & X ? 1u << 7 : 0) | (t & Y ? 1u << 5 : 0);
    else {
        job(A, SPEAK, CONFIRM, kFaceYes);
        if (t & B) out |= walking ? button(RUN, kFaceRun) : button(CANCEL, kFaceBack);
        if (t & X) out |= walking ? button(MENU, kFaceMenu) : 1u << 7;              /* in a menu square itself */
        if (t & Y) out |= walking ? button(ACTION, kFaceBack) : kFaceRun;
    }
    job(L, CHANGE, -1, L1);
    job(R, VIEW, -1, R1);
    if (t & START) out |= PS_START;
    if (t & SELECT) out |= PS_SELECT;
    if (t & UP) out |= PS_UP;
    if (t & RIGHT) out |= PS_RIGHT;
    if (t & DOWN) out |= PS_DOWN;
    if (t & LEFT) out |= PS_LEFT;
    return out;
}

int bof3_touch_below(void) { return s_below; }
bool bof3_event_menu(void) { return event_menu(psx_mod_read_half(kGameMode)); }

namespace {
void press(uint32_t buttons) { s_tapped |= buttons; s_pressed = buttons; }
int state_word() {
    int s = s_state;
    const Uint64 seen = s_seen;                                                /* before the clock: the game may look in between */
    if (SDL_GetTicks() - seen > 1000) s = UNKNOWN;                            /* a movie, or the game is starting */
    /* A finger can do everything in our own settings (bof3_menu.cpp), in the toolkit's two screens it cannot. */
    const bool taps = bof3_menu_is_open() && !psx_savestate_menu_is_open() && !psx_rewind_is_open();
    if (psx_savestate_menu_is_open() || bof3_menu_on_saves()) s = STATES;
    else if (bof3_menu_is_open() || psx_rewind_is_open()) s = PANEL;
#if defined(PSX_SDL3)
    const bool pad = SDL_HasGamepad();
#else
    const bool pad = false;
#endif
    /* The settings menu needs the graphics chip. Where that does not start, the game is drawn without it, and still needs its buttons. */
    return s | s_square | (pad ? CONTROLLER : 0) | (bof3_menu_is_ready() || seen ? READY : 0) | s_run << RUN_SHIFT | (psx_rewind_enabled() ? REWIND : 0) | (taps ? TAPS : 0)
           | (psx_host_pause_request_held() ? STILL : 0);
}

/* For the test robot: a word in hex presses the buttons; answers the state. */
int command(const char *text, char *reply, int cap) {
    if (text && *text) press((uint32_t)std::strtoul(text, nullptr, 16));
    std::snprintf(reply, (size_t)cap, "%x", state_word());
    return 0;
}
struct Register {
    Register() {
        psx_mod_register_command("bof3.touch", command);
        func_override_add("bof3.touch.combo", kCombo, combo, FO_CREDIT_SELF);
        func_override_add("bof3.touch.letters", kRuns[LETTERS].at, ran<LETTERS>, FO_CREDIT_SELF);
        func_override_add("bof3.touch.dial", kRuns[DIAL].at, ran<DIAL>, FO_CREDIT_SELF);
        func_override_add("bof3.touch.wear", kRuns[WEAR].at, ran<WEAR>, FO_CREDIT_SELF);
        func_override_add("bof3.touch.wear_battle", kRuns[WEAR_IN_BATTLE].at, ran<WEAR_IN_BATTLE>, FO_CREDIT_SELF);
        func_override_add("bof3.touch.ink", kRuns[INK].at, ran<INK>, FO_CREDIT_SELF);
        func_override_add("bof3.touch.genes", kRuns[GENES].at, ran<GENES>, FO_CREDIT_SELF);
    }
} s_register;
}  // namespace

#if defined(__ANDROID__)
#include <jni.h>
#include <unistd.h>
extern "C" const char *gl_renderer_failure(void);
const char *bof3_menu_missing(void);
#define JAVA(ret, name) extern "C" JNIEXPORT ret JNICALL Java_org_breathoffire3_companion_GameActivity_##name
/* The game ends with exit(). That also takes apart the C++ objects of every library in the process, Android's own among them, while
 * Android's threads still draw the touch buttons and call us: one that locks a mutex that is gone ends the app as a crash (#27).
 * What the game asks for at exit is asked for later than this, so it has already run: saves, settings, the run report. */
static void leave() { std::fflush(nullptr); _exit(0); }
/* What Android does by itself for a library that shows its JNI_OnLoad; ours is hidden (CMakeLists.txt). */
extern "C" jint JNI_OnLoad(JavaVM *vm, void *reserved);
JAVA(void, nativeLoaded)(JNIEnv *env, jclass) {
    JavaVM *vm = nullptr;
    if (!env->GetJavaVM(&vm)) JNI_OnLoad(vm, nullptr);
    std::atexit(leave);
}
JAVA(void, nativeButtons)(JNIEnv *, jclass, jint buttons) { press((uint32_t)buttons); }
JAVA(jint, nativeState)(JNIEnv *, jclass) { return state_word(); }
/* Why the settings menu cannot open, one line; empty when it can, "starting" when it only has to wait. */
JAVA(jstring, nativeNoMenu)(JNIEnv *env, jclass) {
    char why[200] = "";
    if (!bof3_menu_is_ready()) {
        const char *said = gl_renderer_failure();
        if (!said || !*said) said = bof3_menu_missing();
        size_t n = 0;
        for (; said && *said && *said != '\n' && n + 1 < sizeof why; ++said) why[n++] = *said >= ' ' && *said < 127 ? *said : ' ';
        why[n] = 0;
        if (!n) std::snprintf(why, sizeof why, "starting");
    }
    return env->NewStringUTF(why);
}
JAVA(void, nativePause)(JNIEnv *, jclass, jboolean paused) { psx_host_pause_request(paused); }
JAVA(void, nativeBelow)(JNIEnv *, jclass, jboolean below) { s_below = below ? 1 : 0; }
JAVA(void, nativeFast)(JNIEnv *, jclass, jboolean on) { replay_host_set_fast_forward(on ? 1 : 0); }
#endif
