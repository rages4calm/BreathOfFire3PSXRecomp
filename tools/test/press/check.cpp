/* What can be a shortcut, what it is called and how it is kept: python tools/test/press/check.py builds and runs this. */
#include "../../../src/bof3_press.h"

static int s_checks = 0, s_wrong = 0;
static void check(bool right, const char *what) { ++s_checks; if (!right) { ++s_wrong; std::printf("WRONG: %s\n", what); } }

static const std::string kPad = "05000000aabb0000ccdd000000000000";
static Bof3Press pad(int c) { return {Bof3Press::PAD, c, ""}; }
static Bof3Press pull(int c) { return {Bof3Press::PULL, c, ""}; }
static Bof3Press joy(int c) { return {Bof3Press::JOY, c, kPad}; }
static Bof3Press key(int c) { return {Bof3Press::KEY, c, ""}; }
static bool fine(const Bof3Presses &all) {
    std::vector<std::string> names;
    for (const auto &p : all) names.push_back(bof3_press_name(p));
    const std::string why = bof3_press_refused(all, names);
    check(why.empty() || why.back() == '.', "a refusal is a sentence");
    return why.empty();
}

int main() {
    /* the numbers of options.json */
    check(bof3_press_number({pad(4), pad(9)}) == 1528 && bof3_press_number({pad(10), pad(4)}) == 2040, "Select + L1, Select + R1");
    check(bof3_press_number({pad(4), pull(4)}) == 109 && bof3_press_number({pull(5), pad(4)}) == 111, "Select + L2, Select + R2");
    check(bof3_press_number({pad(7)}) == 1128 && bof3_press_number({pad(20)}) == 1049576 && bof3_press_number({pad(16)}) == 66536, "left stick, touchpad, back button");
    check(!bof3_press_number({joy(17)}) && !bof3_press_number({key(104)}) && !bof3_press_number({pull(4)}) && !bof3_press_number({pad(9), pull(4)}) && !bof3_press_number({pad(4), joy(17)}), "what the list cannot say");
    for (int n : {1528, 2040, 109, 111, 1144, 1272, 1024, 1020, 1128, 1256, 1049576, 66536, 132072, 263144, 525288}) check(bof3_press_number(bof3_press_of(n)) == n, "a number of the list and back");
    check(bof3_press_read("|key 58") == Bof3Presses{key(58)} && bof3_press_text({key(58)}) == "key 58", "a key of the list and back");
    check(bof3_press_of(0).empty() && bof3_press_of(1000).empty() && bof3_press_of(-5).empty() && bof3_press_of(77).empty(), "Off is none");
    /* what is refused */
    for (int c : {0, 1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 14}) check(!fine({pad(c)}), "a button the game needs, alone");
    check(!fine({pull(4)}) && !fine({pull(5)}), "a trigger alone");
    for (int c : {7, 8, 15, 16, 19, 20, 25}) check(fine({pad(c)}), "a stick, the touchpad, a back button");
    check(fine({joy(17)}) && fine({key(104)}) && fine({joy(17), joy(18)}) && fine({pad(0), joy(17)}) && fine({pad(11), joy(17)}), "a button without a name, alone or with any other");
    check(!fine({pad(7), pad(8)}) && !fine({pad(5), joy(17)}), "what opens the menu");
    check(!fine({pad(0), pad(1)}) && !fine({pad(0), pad(11)}) && !fine({pad(11), pad(13)}) && !fine({pad(11), pad(9)}) && !fine({pad(12), pull(5)}), "two that meet while playing");
    check(fine({pad(4), pad(0)}) && fine({pad(4), pad(6)}) && fine({pad(9), pad(10)}) && fine({pad(3), pull(4)}) && fine({pad(8), pad(11)}), "two that do not");
    check(!fine({pad(4), pad(9), pad(10)}), "three");
    /* kept and read back */
    for (const Bof3Presses &all : {Bof3Presses{joy(17)}, Bof3Presses{pull(4), joy(18)}, Bof3Presses{key(kRawKey + 188)}, Bof3Presses{pad(9), pad(10)}}) check(bof3_press_read("A | b | " + bof3_press_text(all)) == all, "the line in bof3.ini");
    check(bof3_press_label("Key | + L2 | key 49, pull 4") == "Key | + L2" && bof3_press_label("") == "" && bof3_press_label("joy 17") == "", "its name");
    for (const char *line : {"", "|", "x |", "x | joy", "x | foo 3", "x | joy -1", "x | pad 1, pad 2, pad 3", "joy 17"}) check(bof3_press_read(line).empty(), "a broken line is none");
    check(bof3_press_text({joy(17)}).size() < 64, "short");
    /* names */
    check(bof3_press_name(joy(17), "", true) == "Button C" && bof3_press_name(joy(18), "", true) == "Button Z" && bof3_press_name(joy(20), "", true) == "Button 1" && bof3_press_name(joy(35), "", true) == "Button 16", "Android's numbers in SDL");
    check(bof3_press_name(key(kRawKey + 98), "", true) == "Button C" && bof3_press_name(key(kRawKey + 101), "", true) == "Button Z" && bof3_press_name(key(kRawKey + 188), "", true) == "Button 1" && bof3_press_name(key(kRawKey + 300), "", true) == "Key 300", "Android's own numbers");
    check(bof3_press_name(joy(17), "", false) == "Button 17" && bof3_press_name(key(104), "F13", false) == "Key F13", "elsewhere");
    check(bof3_press_name(pad(16)) == "back button, upper right" && bof3_press_name(pad(20)) == "touchpad" && bof3_press_name(pad(21)) == "extra button 2" && bof3_press_name(pull(5)) == "R2", "SDL's names");
    /* catching */
    {
        Bof3PressCatch c;
        check(!c.ends(pad(0)), "the button that opened this does not end it");
        c.press(joy(17), 1000); c.press(joy(17), 1500);
        check(c.got.size() == 1 && c.ends(joy(17)) && !c.ends(joy(18)) && c.result() == Bof3Presses{joy(17)}, "one button");
        c.press(pull(4), 2000);
        check(c.result() == (Bof3Presses{joy(17), pull(4)}), "two together");
        c = {}; c.press(joy(6), 1000); c.press(pull(4), 1030);
        check(c.result() == Bof3Presses{pull(4)}, "a trigger that comes twice");
    }
    std::printf("%d checks, %d wrong\n", s_checks, s_wrong);
    return s_wrong != 0;
}
