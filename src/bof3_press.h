/* "Press a button..." for the shortcuts of the controller: what was pressed, whether it can be one, what it is called and how
 * bof3.ini keeps it. No SDL in here, so tools/test/press checks it alone; src/bof3_menu.cpp feeds it.
 *
 * A choice of the list is the toolkit's and stays in settings.toml. Anything else is kept in bof3.ini, [shortcuts], and settings.toml
 * says 0 (off), which every launcher knows; then the game listens for it itself. Such a line is "Button C + L2 | joy 17 GUID, pull 4":
 * the part before the bar is for people and for the launcher. */
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

struct Bof3Press {
    enum Kind { PAD, PULL, JOY, KEY } kind = PAD;       /* a button SDL knows, a trigger, one it has no name for, a key */
    int code = 0;                                       /* SDL's number of the button, the axis or the scancode; kRawKey and the system's own number for a key SDL does not know */
    std::string pad;                                    /* JOY: the controller's GUID, because the number means something else on another one */
    bool operator==(const Bof3Press &o) const { return kind == o.kind && code == o.code && pad == o.pad; }
};
using Bof3Presses = std::vector<Bof3Press>;
constexpr int kRawKey = 1 << 16, kPressWait = 6000;
#if defined(__ANDROID__)
constexpr bool kPressAndroid = true;
#else
constexpr bool kPressAndroid = false;
#endif

/* The names a button tester on the phone shows too. */
inline std::string bof3_press_name(const Bof3Press &p, const char *key_name = "", bool android = kPressAndroid) {
    static const char *const kPads[] = {"cross (A)", "circle (B)", "square (X)", "triangle (Y)", "Select", "guide button", "Start", "left stick", "right stick", "L1", "R1",
        "up", "down", "left", "right", "extra button", "back button, upper right", "back button, upper left", "back button, lower right", "back button, lower left", "touchpad"};
    const std::string n = std::to_string(p.code);
    if (p.kind == Bof3Press::PULL) return p.code == 4 ? "L2" : "R2";
    if (p.kind == Bof3Press::PAD) return p.code >= 0 && p.code < 21 ? kPads[p.code] : "extra button " + std::to_string(p.code - 19);
    const int key = p.kind == Bof3Press::KEY && p.code >= kRawKey ? p.code - kRawKey : -1;
    if (android) {                                      /* SDL_sysjoystick.c, keycode_to_SDL: 17 and 18 are C and Z, 20 to 35 the buttons 1 to 16 */
        if (p.kind == Bof3Press::JOY ? p.code == 17 : key == 98) return "Button C";
        if (p.kind == Bof3Press::JOY ? p.code == 18 : key == 101) return "Button Z";
        if (p.kind == Bof3Press::JOY && (p.code == 15 || p.code == 16)) return p.code == 15 ? "L2" : "R2";
        const int numbered = p.kind == Bof3Press::JOY ? p.code - 19 : key - 187;
        if (numbered >= 1 && numbered <= 16) return "Button " + std::to_string(numbered);
    }
    if (p.kind == Bof3Press::JOY) return "Button " + n;
    return key >= 0 ? "Key " + std::to_string(key) : key_name && *key_name ? "Key " + std::string(key_name) : "Key " + n;
}

/* What the toolkit's list calls it (psx_hotkey_pad.h); 0: nothing it knows. */
inline int bof3_press_number(const Bof3Presses &all) {
    uint32_t mask = 0;
    bool back = false;
    int pull = 0;
    for (const auto &p : all) {
        if (p.kind == Bof3Press::PULL) pull = 101 + 2 * p.code;
        else if (p.kind != Bof3Press::PAD || p.code > 25) return 0;
        else { mask |= 1u << p.code; back |= p.code == 4; }
    }
    return pull ? (all.size() == 2 && back ? pull : 0) : mask ? 1000 + (int)mask : 0;
}

/* The other way round, for the choices of the list that the game listens for itself. */
inline Bof3Presses bof3_press_of(int number) {
    if (number == 109 || number == 111) return {{Bof3Press::PAD, 4, ""}, {Bof3Press::PULL, (number - 101) / 2, ""}};
    Bof3Presses all;
    for (int b = 0; number > 1000 && b < 26; ++b) if ((number - 1000) >> b & 1) all.push_back({Bof3Press::PAD, b, ""});
    return all;
}
inline std::string bof3_press_text(const Bof3Presses &all) {
    static const char *const kKinds[] = {"pad", "pull", "joy", "key"};
    std::string s;
    for (const auto &p : all) s += (s.empty() ? "" : ", ") + std::string(kKinds[p.kind]) + " " + std::to_string(p.code) + (p.pad.empty() ? "" : " " + p.pad);
    return s;
}
/* Empty when it is not a line of ours. A choice of the list can be a key: "key 58", the part behind the bar. */
inline Bof3Presses bof3_press_read(const std::string &line) {
    Bof3Presses all;
    const auto bar = line.rfind('|');
    std::string rest = bar == std::string::npos ? "" : line.substr(bar + 1);
    while (!rest.empty()) {
        const auto comma = rest.find(',');
        const std::string one = rest.substr(0, comma);
        rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
        char kind[8] = "", pad[40] = "";
        Bof3Press p;
        if (std::sscanf(one.c_str(), " %7s %d %39s", kind, &p.code, pad) < 2 || p.code < 0) return {};
        const std::string k = kind;
        if (k != "pad" && k != "pull" && k != "joy" && k != "key") return {};
        p.kind = k == "pad" ? Bof3Press::PAD : k == "pull" ? Bof3Press::PULL : k == "joy" ? Bof3Press::JOY : Bof3Press::KEY;
        p.pad = pad;
        all.push_back(p);
    }
    return all.size() > 2 ? Bof3Presses() : all;
}
inline std::string bof3_press_label(const std::string &line) {
    const auto bar = line.rfind('|');
    std::string s = line.substr(0, bar == std::string::npos ? 0 : bar);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

/* Why it cannot be a shortcut, in a sentence; empty when it can. `names` go with `all`. */
inline std::string bof3_press_refused(const Bof3Presses &all, const std::vector<std::string> &names) {
    const auto pad = [&](int code) { return std::find(all.begin(), all.end(), Bof3Press{Bof3Press::PAD, code, ""}) != all.end(); };
    if (all.size() > 2) return "That was more than two. Press one button, or two together.";
    if (pad(5)) return "The guide button opens this menu. Take another one.";
    if (pad(7) && pad(8)) return "Both sticks together open this menu. Take something else.";
    /* 0 plays, 1 a direction, 2 a shoulder button, 3 free */
    const auto rank = [](const Bof3Press &p) {
        if (p.kind == Bof3Press::PULL) return 2;
        if (p.kind != Bof3Press::PAD) return 3;
        return p.code >= 11 && p.code <= 14 ? 1 : p.code <= 3 || p.code == 6 ? 0 : p.code == 9 || p.code == 10 ? 2 : 3;
    };
    if (all.size() == 1) {
        if (rank(all[0]) == 3 && !pad(4)) return "";
        return "The game needs " + names[0] + " alone. Hold a second button with it. Was it a back button? Then your device makes it a copy of " + names[0] + ": change that in the device's own settings.";
    }
    if (all.size() == 2) {
        const int a = std::min(rank(all[0]), rank(all[1])), b = std::max(rank(all[0]), rank(all[1]));
        if (b == 3 || (b == 2 && a != 1)) return "";
        return "Those two come together while you play. Hold Select, a stick or a back button with one of them.";
    }
    return "";
}

/* Collects from the first press to the first release. What was down before does not count. */
struct Bof3PressCatch {
    struct One { Bof3Press what; uint64_t at; };
    std::vector<One> got;
    void press(const Bof3Press &p, uint64_t now) {
        for (const auto &o : got) if (o.what == p) return;
        got.push_back({p, now});
    }
    bool ends(const Bof3Press &released) const { return std::any_of(got.begin(), got.end(), [&](const One &o) { return o.what == released; }); }
    /* Some controllers send a trigger twice, as a trigger and as a button without a name, at nearly the same time. */
    Bof3Presses result() const {
        Bof3Presses all;
        for (const auto &o : got) {
            const bool twin = o.what.kind == Bof3Press::JOY && std::any_of(got.begin(), got.end(), [&](const One &t) {
                return t.what.kind == Bof3Press::PULL && (t.at > o.at ? t.at - o.at : o.at - t.at) < 60; });
            if (!twin) all.push_back(o.what);
        }
        return all;
    }
};
