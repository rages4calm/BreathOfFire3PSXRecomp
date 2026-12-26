/* From the start of the program to the title.
 *
 * On the disc the opening movie is a program of its own (LOGO.EXE), which the game fetches, runs and forgets. It reads the
 * controller itself and knows only START, so the mouse and the buttons on a phone's screen got no answer there. Here any
 * button ends the movie, and any button is as good as START at the title. The option "Opening" leaves the movie and the
 * slow pictures before the title out. Names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_loader.h"
#include "bof3_options.h"
#include "bof3_quick.h"
#include "bof3_touch.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"
#include <string>
#include <vector>

bool bof3_mouse_click(void);                           /* bof3_mouse.cpp */

namespace {

constexpr uint32_t kLoadExe = us(0x8014E0FC);              /* SYS_LoadExe(path): only ever the movie */
constexpr uint32_t kExec = us(0x8017ECDC);                 /* Exec(header, 0, 0): runs it */
constexpr uint32_t kHeader = us(0x80143E70), kHeaderSize = 0x88;    /* g_LogoHeader: the first bytes of the file; what Exec wants is at 0x10 */
constexpr uint32_t kMoviePad = us(0x801CEECC);             /* the movie's own PadRead, once for every picture */
constexpr uint32_t kMoviePadCode[] = {code(0x801CEECC, 0, 0x27BDFFE8), code(0x801CEECC, 1, 0xAFBF0010), code(0x801CEECC, 2, 0x0C075E5B), code(0x801CEECC, 3, 0x00000000)};
constexpr uint32_t kTitle = us(0x801D104C);                /* Title_UpdateStartButton: every step of the title */
constexpr uint32_t kTitleCode[] = {code(0x801D104C, 0, 0x27BDFFE8), code(0x801D104C, 1, 0xAFB00010), code(0x801D104C, 2, 0x3C108014), code(0x801D104C, 3, 0x26103C33)};
constexpr uint32_t kLabels = us(0x80143C32), kLabelsShown = us(0x80143C26);    /* 1 while they come up; two shades, up to 128 */
constexpr uint32_t kTitleState = us(0x80143C10), kTitleTimer = us(0x80143C20), kPressed = us(0x80145AA4) + 4;
constexpr uint32_t START = 1 << 11, SELECT = 1 << 8, FACE = 0xF0;    /* the four buttons with signs */

bool skip() {
    static unsigned s_seen = 0;
    static bool s_skip = false;
    if (s_seen != bof3_options_generation) {
        s_seen = bof3_options_generation;
        s_skip = bof3_option_index("comfort.opening") == 1;
    }
    return s_skip;
}

int load_exe(CPUState *cpu) {
    if (skip()) {
        cpu->gpr[2] = 0;
        return 1;
    }
    if (!bof3_loading_fast()) return 0;
    std::string path;                                  /* "\LOGO\LOGO.EXE;1" */
    for (uint32_t i = 0; i < 64; ++i) {
        const char c = (char)psx_mod_read_byte(cpu->gpr[4] + i);
        if (!c || c == ';') break;
        if (c != '\\') path += c;
        else if (!path.empty()) path += '/';
    }
    uint32_t lba = 0, size = 0;
    if (!psx_mod_disc_file_extent(path.c_str(), &lba, &size) || size < 4096 || size > 0x100000) return 0;
    std::vector<uint8_t> file((size + 2047) & ~2047u);
    if (!psx_mod_read_disc_file(path.c_str(), file.data(), (uint32_t)file.size(), &size)) return 0;
    const auto word = [&](uint32_t at) { return (uint32_t)(file[at] | file[at + 1] << 8 | file[at + 2] << 16) | (uint32_t)file[at + 3] << 24; };
    const uint32_t to = word(0x18), bytes = (word(0x1C) + 2047) & ~2047u;
    if (bytes > file.size() - 2048 || !psx_mod_dma_write_ram(to, file.data() + 2048, bytes, (int)lba + 1)) return 0;
    psx_mod_host_write_ram(kHeader, file.data(), kHeaderSize);
    cpu->gpr[2] = 0;
    return 1;
}

int exec(CPUState *cpu) {
    if (!skip() || cpu->gpr[4] != kHeader + 0x10) return 0;
    cpu->gpr[2] = 1;
    return 1;
}

int movie_pad(CPUState *cpu) {
    static bool s_was = true;                          /* a button still down from starting the program does not count */
    func_override_call_original(cpu);
    const bool now = (cpu->gpr[2] & 0xFFFF) || bof3_touch_pad() || bof3_mouse_click();
    if (now && !s_was) cpu->gpr[2] |= START;
    s_was = now;
    return 1;
}

int title(CPUState *cpu) {
    if (skip() && psx_mod_read_half(kTitleState) == 2 && psx_mod_read_half(kTitleTimer) > 1) psx_mod_write_half(kTitleTimer, 1);
    const uint16_t pressed = psx_mod_read_half(kPressed);
    /* START only counts once the labels are all there, two seconds later: a press brings them up, and is kept until then */
    static int s_kept = 0;
    if (s_kept) --s_kept;
    if (pressed & (START | FACE) && bof3_quick() && psx_mod_read_byte(kLabels) == 1) {
        psx_mod_write_half(kLabelsShown, 126);
        psx_mod_write_half(kLabelsShown + 2, 126);
        s_kept = 4;
    }
    if (!(pressed & FACE) && !s_kept) return 0;
    psx_mod_write_half(kPressed, pressed | START);
    func_override_call_original(cpu);
    psx_mod_write_half(kPressed, pressed);
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.opening.load", kLoadExe, load_exe, FO_CREDIT_SELF);
        func_override_add("bof3.opening.run", kExec, exec, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.opening.pad", kMoviePad, movie_pad, kMoviePadCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.opening.title", kTitle, title, kTitleCode, 4, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace
