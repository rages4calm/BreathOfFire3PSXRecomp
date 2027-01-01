/* The mouse in the game itself, and which buttons mean yes and back.
 *
 * Every menu of the game draws the same little hand beside the chosen line (UI_CursorDraw). So there is no list of
 * screens here: the hand is watched, and the direction buttons are pressed for the player until it is where the pointer
 * is. A click is the game's own confirm button, a right click its cancel button. On a map, holding the left button walks
 * towards the pointer. All of it goes in where the game reads its controller, so the game cannot tell the difference. */
#include "bof3_where.h"
#include "bof3_options.h"
#include "bof3_touch.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_overlay.h"
#include "mod_plugins.h"
#include "psx_sdl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace {
constexpr uint32_t kPadRead = us(0x801746B8);              /* once every step of the game; low half: controller 1 */
constexpr uint32_t kCursorDraw = us(0x801647C4);           /* UI_CursorDraw(x, y) */
constexpr uint32_t kMasks = us(0x80145AB4);                /* g_InputMasks: what the player chose in the game's own settings */
constexpr uint32_t kGameMode = us(0x80143B90), kMenuStep = us(0x80148650), kLeader = us(0x80145E90);
enum { kSpeak = 0, kRun = 1, kMenu = 2, kConfirm = 7, kCancel = 8 };    /* places in kMasks */
enum : uint32_t { UP = 1 << 12, RIGHT = 1 << 13, DOWN = 1 << 14, LEFT = 1 << 15, CROSS = 1 << 6, CIRCLE = 1 << 5 };

struct Hand { int x = 0, y = 0; uint32_t from = 0; int age = 99; } s_hand;
/* x, y: in the game's picture. at_x, at_y: in the window; those say whether it moved, the picture moves under it when its shape changes. */
struct Pointer { float x = 0, y = 0, at_x = 0, at_y = 0; bool left = false, right = false, there = false; } s_test;
bool s_testing = false;
int s_wheel = 0;
Uint64 s_clicked = 0;                                  /* a quick click or tap is over before the game looks */
bool s_spent = false;                                  /* the press that closed our own menu is not one for the game */
bool s_elsewhere = false;                              /* the pointer was busy in a menu of ours: where it is now says nothing to the game */
std::map<uint32_t, bool> s_columns;                    /* screens where left and right move the hand */

int cursor_draw(CPUState *cpu) {
    s_hand.x = (int16_t)cpu->gpr[4] + 2;               /* the finger's tip */
    s_hand.y = (int16_t)cpu->gpr[5] + 8;
    s_hand.from = cpu->gpr[31];
    s_hand.age = 0;
    return 0;
}

uint32_t button(int place) {
    const uint32_t mask = psx_mod_read_half(kMasks + 2 * place);
    for (const uint32_t liked : {kFaceYes, 1u << 4, 1u << 5, 1u << 6, 1u << 7}) if (mask & liked) return liked;
    return mask & (0u - mask);
}

/* The pointer in the game's own 320 x 240 picture; in a wide picture x goes on past both sides. */
Pointer unspent(Pointer p) {
    s_spent = s_spent && (p.left || p.right);
    if (s_spent) p.left = p.right = false;
    return p;
}
Pointer pointer() {
    if (s_testing) return unspent(s_test);
    Pointer p;
    const bool clicked = s_clicked && SDL_GetTicks() - s_clicked < 250;
    s_clicked = 0;
    SDL_Window *window = SDL_GetMouseFocus();
    PsxHostPicture at;
    if (!window || SDL_GetKeyboardFocus() != window || !psx_host_picture(&at) || at.w < 1 || at.h < 1) return p;
#if defined(PSX_SDL3)
    float mx = 0, my = 0;
#else
    int mx = 0, my = 0;
#endif
    const uint32_t buttons = SDL_GetMouseState(&mx, &my);
    p.x = at.column + (mx - at.x) / at.w * at.columns;
    p.y = at.line + (my - at.y) / at.h * at.lines;
    p.at_x = (float)mx; p.at_y = (float)my;
    p.left = clicked || buttons & SDL_BUTTON(SDL_BUTTON_LEFT);
    p.right = buttons & SDL_BUTTON(SDL_BUTTON_RIGHT);
    p.there = true;
    return unspent(p);
}

/* Moving the hand: one press, a look at what it did, the next press. */
struct Chase {
    bool on = false;
    int wait = 0, tries = 0;
    int stage = 0;                                     /* 0 up and down, 1 left and right, 2 there */
    uint32_t pressed = 0;
    int x = 0, y = 0;
} s_chase;
uint32_t opposite(uint32_t way) { return way == UP ? DOWN : way == DOWN ? UP : way == LEFT ? RIGHT : LEFT; }
uint32_t screen_key() {
    return s_hand.from * 31 ^ psx_mod_read_word(kMenuStep) << 8 ^ psx_mod_read_half(kGameMode);
}

uint32_t chase(const Pointer &p) {
    Chase &c = s_chase;
    if (!c.on || s_hand.age > 2) return 0;
    if (c.wait > 0) { --c.wait; return 0; }
    const auto press = [&c](uint32_t way) {
        c.pressed = way; c.x = s_hand.x; c.y = s_hand.y; c.wait = 3;
        return way;
    };
    if (++c.tries > 40) { c.on = false; return 0; }
    if (c.stage == 0) {
        const float off = p.y - s_hand.y;
        if (c.pressed) {
            const float before = p.y - c.y;
            const bool moved = s_hand.y != c.y;
            if (moved && std::fabs(off) >= std::fabs(before)) {    /* past it, or round to the other end */
                c.stage = 1;
                const uint32_t back = opposite(c.pressed);
                press(back); c.pressed = 0;
                return back;
            }
            if (!moved) { c.stage = 1; c.pressed = 0; }
        }
        if (c.stage == 0) {
            if (std::fabs(off) > 7) return press(off > 0 ? DOWN : UP);
            c.stage = 1; c.pressed = 0;
        }
    }
    const uint32_t key = screen_key();
    const auto known = s_columns.find(key);
    if (c.pressed) {
        const bool moved = s_hand.x != c.x;
        if (known == s_columns.end()) s_columns[key] = moved;
        const bool past = moved && (c.pressed == RIGHT ? s_hand.x > p.x + 8 || s_hand.x <= c.x : s_hand.x >= c.x);
        if (!moved || past) {                          /* undo: it may have turned a page instead */
            c.on = false;
            return opposite(c.pressed);
        }
    }
    if (known != s_columns.end() && !known->second) { c.on = false; return 0; }
    if (p.x < s_hand.x - 10) return press(LEFT);
    if (p.x > s_hand.x + 26) return press(RIGHT);
    c.on = false;
    return 0;
}

/* Three places have no hand: the row of pictures at the top of the main menu, the cross of commands in a battle, and
 * choosing who a command is for. For those the game's own numbers say what is chosen and where it is on the screen. */
constexpr uint32_t kPanel = us(0x80148648), kPanels = us(0x80148330), kPanelSize = 0x24;
constexpr uint32_t kBattle = us(0x801462E0), kTurn = us(0x801EB4D8), kEnemies = us(0x801EB630), kEnemySize = 0x118, kMemberSize = 0x140;
enum Place { NOWHERE, PICTURES, COMMANDS, WHO_ENEMY, WHO_PARTY };
struct { Place place = NOWHERE; int age = 99; int wait = 0, tries = 0; uint32_t panel = 0; } s_other;
template <Place place> int seen(CPUState *) { s_other.place = place; s_other.age = 0; s_other.panel = psx_mod_read_word(kPanel); return 0; }
int signed_half(uint32_t at) { return (int16_t)psx_mod_read_half(at); }

struct Answer { uint32_t buttons = 0; bool ready = true, useful = true; };
Answer elsewhere(const Pointer &p) {
    Answer a;
    const auto press = [&a](uint32_t way) {
        a.ready = false;
        if (s_other.wait > 0) { --s_other.wait; return; }
        if (++s_other.tries > 14) { a.ready = true; return; }
        s_other.wait = 3;
        a.buttons = way;
    };
    if (s_other.place == PICTURES) {
        const uint32_t panel = s_other.panel;
        const float x = p.x - signed_half(panel + 4), y = p.y - signed_half(panel + 6);
        const int now = psx_mod_read_byte(panel + 10), wish = (int)std::floor(x / 16);
        if (y < -6 || y > 24 || wish < 0 || wish > 6) a.useful = false;
        else if (wish != now) press(wish > now ? RIGHT : LEFT);
    } else if (s_other.place == COMMANDS) {
        const uint32_t cross = kPanels + 2 * kPanelSize;
        const float x = p.x - (signed_half(cross + 4) + 23), y = p.y - (signed_half(cross + 6) + 22);
        if (std::fabs(x) < 30 && std::fabs(y) < 30 && std::max(std::fabs(x), std::fabs(y)) > 9) {
            a.buttons = std::fabs(x) > std::fabs(y) ? (x > 0 ? RIGHT : LEFT) : (y > 0 ? DOWN : UP);
            a.ready = ++s_other.tries > 5;             /* the cross turns a moment later; a tap at once was always "attack" */
        } else if (std::fabs(x) > 30 || std::fabs(y) > 30) a.useful = false;
    } else {
        const int enemies = std::min<int>(8, psx_mod_read_byte(kBattle + 0x12)), party = std::min<int>(3, psx_mod_read_byte(kBattle + 0x10));
        int wish = -1;
        float best = 60;
        for (int i = 0; i < party + enemies; ++i) {
            const bool foe = i >= party;
            const uint32_t at = foe ? kEnemies + (i - party) * kEnemySize : kLeader + i * kMemberSize;
            if (!psx_mod_read_byte(at)) continue;
            const float dx = p.x - signed_half(at + 0x2E), dy = p.y - (signed_half(at + 0x30) - 16), far = std::sqrt(dx * dx + dy * dy);
            if (far < best) { best = far; wish = foe ? i - party + 3 : i; }
        }
        const uint32_t turn = psx_mod_read_word(kTurn);
        const int now = psx_mod_read_byte(turn);
        if (wish < 0) a.useful = false;
        else if (now != 0xFF && wish != (now & 0x7F)) {
            if ((wish >= 3) != (s_other.place == WHO_ENEMY)) press(UP);
            else press(wish > now ? RIGHT : LEFT);
        }
    }
    return a;
}

/* Towards the pointer, seen from the leader; far away is running. */
uint32_t walk(const Pointer &p) {
    const float dx = p.x - (int16_t)psx_mod_read_half(kLeader + 0x2E), dy = p.y - (int16_t)psx_mod_read_half(kLeader + 0x30) + 12;
    const float far = std::sqrt(dx * dx + dy * dy);
    if (far < 10) return 0;
    uint32_t buttons = far > 60 ? psx_mod_read_half(kMasks + 2 * kRun) : 0;
    if (std::fabs(dx) > far * 0.38f) buttons |= dx > 0 ? RIGHT : LEFT;
    if (std::fabs(dy) > far * 0.38f) buttons |= dy > 0 ? DOWN : UP;
    return buttons;
}

/* own: the directions the player holds on the controller or on the touch pad. */
uint32_t mouse(uint32_t own) {
    static Pointer was;
    /* Whether the pointer still has something to say. After a tap it stays where the finger was; without this the hand was pulled
     * back there whenever somebody chose with the direction buttons, in this menu and in the next one. */
    static bool wish = false;
    static int chosen = 0;                             /* the cross of commands looks at the direction a while longer than at the click */
    static int held = 0, click = 0, click_age = 0, shown = 0;
    if (s_hand.age < 99) ++s_hand.age;
    if (s_other.age < 99) ++s_other.age;
    if (s_spent) { was.left = was.right = false; held = click = 0; }
    const Pointer p = pointer();
    uint32_t out = 0;
    if (p.there) {
        bool moved = std::fabs(p.at_x - was.at_x) + std::fabs(p.at_y - was.at_y) > 0.6f && !s_elsewhere;
#if defined(__ANDROID__)
        moved = moved && p.left;                       /* a finger that is not there does not point */
#endif
        if (moved) { s_chase = Chase{}; s_chase.on = true; s_other.wait = s_other.tries = 0; }
        if (moved || (p.left && !was.left)) {
            if (!wish) s_other.wait = s_other.tries = 0;
            wish = true; chosen = 0;
        }
        if (moved && !s_testing) {
#if defined(PSX_SDL3)
            SDL_ShowCursor();
#else
            SDL_ShowCursor(SDL_ENABLE);
#endif
            shown = 90;
        }
        const bool map = psx_mod_read_half(kGameMode) == 2 && s_hand.age > 2 && !bof3_event_menu();
        const bool other = s_other.age <= 2 && s_hand.age > 2;
        if (own && !map) { wish = s_chase.on = false; click = 0; }             /* the player chooses with the buttons */
        const bool commands = other && s_other.place == COMMANDS;
        if (chosen && (!commands || !--chosen)) { wish = false; chosen = 0; }
        const Answer answer = other && wish ? elsewhere(p) : Answer{};
        out |= answer.buttons;
        held = p.left ? held + 1 : 0;
        if (map) {
            if (held > 5) out |= walk(p);
            else if (!p.left && was.left && click == 0) click = 1;
        } else if (p.left && !was.left) click = 1;
        if (p.right && !was.right) click = 2;
        if (click == 0) click_age = 0;
        else if (click == 2) { out |= button(map ? kMenu : kCancel); click = 0; }
        else if (other && !answer.useful) click = 0;
        else if (other ? answer.ready : !s_chase.on || s_hand.age > 2 || ++click_age > 45) {
            out |= button(map ? kSpeak : kConfirm);
            click = 0;
            wish = commands;
            chosen = commands ? 30 : 0;
            s_chase.on = false;
        }
        if (s_wheel && s_hand.age <= 2) {
            static int beat = 0;
            if (++beat % 3 == 0) { out |= s_wheel > 0 ? UP : DOWN; s_wheel += s_wheel > 0 ? -1 : 1; s_chase.on = false; }
        } else s_wheel = 0;
        if (!out) out = chase(p);
    } else { held = click = chosen = 0; wish = false; }
    if (shown && !--shown && !s_testing && p.there) {
#if defined(PSX_SDL3)
        SDL_HideCursor();
#else
        SDL_ShowCursor(SDL_DISABLE);
#endif
    }
    was = p;
    s_elsewhere = false;
    return out;
}

int pad_read(CPUState *cpu) {
    static unsigned seen = ~0u;
    static bool mouse_on = false;
    static int buttons = 0;                            /* 1: circle also goes back; 2: circle is yes, cross is back */
    if (seen != bof3_options_generation) {
        seen = bof3_options_generation;
#if defined(__ANDROID__)
        mouse_on = true;                               /* a finger on the picture; TouchOverlay.java decides whether it gets here */
#else
        mouse_on = !std::strcmp(bof3_option_get("game.mouse"), "on");
#endif
        const char *wish = bof3_option_get("game.buttons");
        buttons = !std::strcmp(wish, "circle_back") ? 1 : !std::strcmp(wish, "circle_yes") ? 2 : 0;
    }
    const uint32_t touch = bof3_touch_pad();
    if (!mouse_on && !buttons && !touch) return 0;
    func_override_call_original(cpu);
    const int mode = psx_mod_read_half(kGameMode);
    uint32_t &pad = cpu->gpr[2];
    const bool menus = mode == 3 || mode == 5 || mode == 7;
    if (buttons && menus && !bof3_choosing_buttons()) {
        const uint32_t was = pad;
        if (buttons == 1 && !kJapan) { if (was & CIRCLE) pad |= button(kCancel); }
        else {
            const uint32_t yes = buttons == 1 ? CROSS : CIRCLE;
            pad &= ~(CROSS | CIRCLE);
            if (was & yes) pad |= button(kConfirm);
            if (was & (CROSS | CIRCLE) & ~yes) pad |= button(kCancel);
        }
    } else if (buttons && mode == 4 && pad & (buttons == 1 ? CROSS : CIRCLE)) pad |= button(kConfirm);
    if (mouse_on) cpu->gpr[2] |= mouse((cpu->gpr[2] | touch) & (UP | RIGHT | DOWN | LEFT));
    cpu->gpr[2] |= touch;
    return 1;
}

/* For the test robot: "x y buttons" (and its place in the window) puts the pointer somewhere, "off" gives it back; answers where the hand is. */
int command(const char *text, char *reply, int cap) {
    int buttons = 0;
    float x, y, at_x, at_y;
    const int given = text ? std::sscanf(text, "%f %f %d %f %f", &x, &y, &buttons, &at_x, &at_y) : 0;
    if (given >= 2) {
        s_testing = true;
        s_test.x = x; s_test.y = y; s_test.at_x = given == 5 ? at_x : x; s_test.at_y = given == 5 ? at_y : y; s_test.left = buttons & 1; s_test.right = buttons & 2; s_test.there = true;
    } else if (text && !std::strcmp(text, "off")) s_testing = false;
    std::snprintf(reply, (size_t)cap, "%d %d %x %x %d place %d %d", s_hand.x, s_hand.y, s_hand.from, screen_key(), s_hand.age, s_other.place, s_other.age);
    return 0;
}

struct Register {
    Register() {
        func_override_add("bof3.mouse.pad", kPadRead, pad_read, FO_CREDIT_SELF);
        func_override_add("bof3.mouse.pictures", us(0x801E9350), seen<PICTURES>, FO_CREDIT_SELF);
        func_override_add("bof3.mouse.commands", us(0x801D1E8C), seen<COMMANDS>, FO_CREDIT_SELF);
        for (const uint32_t at : {us(0x80096B7C), us(0x80097844), us(0x80098144), us(0x80098C18), us(0x8009A0A4)})
            func_override_add("bof3.mouse.enemy", at, seen<WHO_ENEMY>, FO_CREDIT_SELF);
        for (const uint32_t at : {us(0x80096CC8), us(0x800979E4), us(0x80098DC4), us(0x8009A254)})
            func_override_add("bof3.mouse.friend", at, seen<WHO_PARTY>, FO_CREDIT_SELF);
        func_override_add("bof3.mouse.hand", kCursorDraw, cursor_draw, FO_CREDIT_SELF);
        psx_mod_register_command("bof3.mouse", command);
    }
} s_register;
}  // namespace

/* The page where buttons are given their jobs has to see the real button. */
bool bof3_choosing_buttons(void) {
    return psx_mod_read_half(kGameMode) == 3 && s_hand.age <= 2 && s_hand.from >= us(0x801E206C) && s_hand.from < us(0x801E2408);
}

/* Whether the mouse button, or a finger on the picture, is down. The opening movie asks, whatever the option Mouse says. */
bool bof3_mouse_click(void) { return pointer().left; }

void bof3_mouse_clicked() { s_clicked = SDL_GetTicks(); }
void bof3_mouse_spent() { s_spent = s_elsewhere = true; }
void bof3_mouse_elsewhere() { s_elsewhere = true; }
void bof3_mouse_wheel(int steps) { s_wheel = std::clamp(s_wheel + steps, -12, 12); }
