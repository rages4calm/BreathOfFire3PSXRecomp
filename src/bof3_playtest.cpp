/* Marking bugs while playing, after Breath of Fire II's src/bof2_playtest.c.
 *
 * Off unless a file "diagnostics/on.txt" is in the game's folder. No release has that file or folder (tools/package.py
 * refuses them) and nothing in the game or the launcher makes it. When on:
 *
 *   B          a mark: mark-<id>.pst (a save state of this moment), mark-<id>-before.pst (one from up to a minute
 *              earlier), mark-<id>.png (the window), mark-<id>-motion/f000.png ... (the 3 seconds before it) and a
 *              MARK line in the session log. "MARK 3" shows for a moment; play goes on. Works over the settings menu too.
 *   N          a one-line note for the last mark: mark-<id>.txt
 *   , (comma)  "copy for agent": mark-<id>-prompt.md, also on the clipboard
 *
 *   session-<t>.txt   the version, the settings, then a line for every map, battle, mark and jump (state load, rewinding)
 *   buttons-<t>.txt   controller 1 as the game read it, whenever it changes
 *   check-<t>-<n>.pst every 10 minutes of play
 *
 * The keys are taken before anything else sees them, so they never reach the game while this is on. Vulkan never calls
 * our drawing, so there a mark has no pictures. */
#include "bof3_where.h"
#include "bof3_playtest.h"
#include "bof3_options.h"
#include "boot_state.h"
#include "mod_plugins.h"
#include "psx_sdl.h"
#include "savestate.h"
#if defined(PSX_SDL3)
#include <SDL3/SDL_opengl.h>
#else
#include <SDL_opengl.h>
#endif

#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
namespace fs = std::filesystem;

constexpr uint32_t kBlanks = us(0x801856C4), kGameMode = us(0x80143B90), kArea = us(0x80143F00), kFight = us(0x801462EA);
constexpr uint32_t kLeader = us(0x80145E90);               /* its place: halves at +0x36 and +0x3A */
constexpr uint32_t kPad = us(0x80145AA4);                  /* what is held on controller 1 */
constexpr int kBattle = 5;
constexpr uint32_t kHalfMinute = 1800, kTenMinutes = 36000;
constexpr int kClipFrames = 90, kClipHeight = 360;

struct Picture { int w = 0, h = 0; std::vector<uint8_t> rgb; };
struct State { uint8_t *data = nullptr; size_t size = 0; };

std::recursive_mutex p_lock;
fs::path p_dir;
long long p_session = 0;
FILE *p_log = nullptr, *p_buttons = nullptr;
/* The last mark. */
unsigned p_id = 0, p_number = 0;
int p_where[5];                                        /* frame, map, x, y, mode */
bool p_picture_due = false;
Uint64 p_banner_until = 0;
/* States to be written at the next moment the machine can be saved. */
std::vector<fs::path> p_due;
bool p_keep_due = false;
State p_kept[2];                                       /* the older one is a mark's "before" */
std::deque<std::shared_ptr<Picture>> p_clip;
std::vector<std::thread> p_writers;

std::string text(const fs::path &p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
FILE *open_file(const fs::path &p, const char *mode) {
#ifdef _WIN32
    return _wfopen(p.c_str(), std::wstring(mode, mode + std::strlen(mode)).c_str());
#else
    return std::fopen(p.c_str(), mode);
#endif
}
std::string named(const char *format, ...) {
    char out[160];
    va_list args;
    va_start(args, format); std::vsnprintf(out, sizeof out, format, args); va_end(args);
    return out;
}
uint32_t frame() { return psx_mod_read_word(kBlanks); }
int half(uint32_t at) { return psx_mod_read_half(at); }
int here_x() { return half(kLeader + 0x36); }
int here_y() { return half(kLeader + 0x3A); }
void line(const char *format, ...) {
    if (!p_log) return;
    va_list args;
    va_start(args, format); std::vfprintf(p_log, format, args); va_end(args);
    std::fputc('\n', p_log);
    std::fflush(p_log);
}

/* ---- the session file ---- */
void copy_settings(const char *name) {
    std::ifstream in(fs::u8path(std::string(bof3_folder()) + name));
    if (!in) { line("# %s: none", name); return; }
    for (std::string s; std::getline(in, s);) {
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;
        std::string low = s;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (low.find("password") != std::string::npos || low.find("token") != std::string::npos) s = s.substr(0, s.find('=')) + "= (left out)";
        line("# %s: %s", name, s.c_str());
    }
}
bool start() {
    p_dir = fs::u8path(std::string(bof3_folder()) + "diagnostics");
    std::error_code error;
    if (!fs::exists(p_dir / "on.txt", error)) return false;
    p_session = (long long)std::time(nullptr);
    p_log = open_file(p_dir / named("session-%lld.txt", p_session), "w");
    p_buttons = open_file(p_dir / named("buttons-%lld.txt", p_session), "w");
    if (p_buttons) std::fputs("# frame, and what is held on controller 1 from there on\n", p_buttons);
    const std::time_t now = (std::time_t)p_session;
    char when[64];
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    line("# session %lld, started %s", p_session, when);
#ifdef _WIN32
    wchar_t exe[2048];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    SYSTEMTIME st;
    if (GetModuleFileNameW(nullptr, exe, 2048) && GetFileAttributesExW(exe, GetFileExInfoStandard, &fa) && FileTimeToSystemTime(&fa.ftLastWriteTime, &st))
        line("# version %s, program of %lu bytes, written %04u-%02u-%02u %02u:%02u:%02u UTC", BOF3_VERSION, (unsigned long)fa.nFileSizeLow,
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    else
#endif
    line("# version %s", BOF3_VERSION);
    for (const char *name : {"settings.toml", "bof3.ini", "input.ini", "controller-mappings.txt", "keybinds.ini", "mods/state.toml"}) copy_settings(name);
    line("# hack or translation: %s", *bof3_hack_name() ? bof3_hack_name() : "none");
    line("# frame event map x y");
    std::fprintf(stderr, "[playtest] marking is on: %s\n", text(p_dir).c_str());
    return true;
}

/* ---- save states ---- */
void capture(const CPUState *cpu, uint32_t bios, uint32_t entry) {
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    /* A state made inside the console's BIOS loads in this version only, and such calls are short: wait up to half a second. */
    static Uint64 waited = 0;
    if (!p_due.empty() && !boot_state_resume_pc_portable(cpu->pc)) {
        if (!waited) waited = SDL_GetTicks();
        if (SDL_GetTicks() - waited < 500 && savestate_request_checkpoint(capture)) return;
    }
    waited = 0;
    for (const auto &path : p_due)
        if (!boot_state_save(cpu, bios, entry, text(path).c_str())) line("%u STATE NOT WRITTEN %s", frame(), text(path.filename()).c_str());
    p_due.clear();
    if (!p_keep_due) return;
    p_keep_due = false;
    State now;
    if (!boot_state_save_buffer_raw(cpu, bios, entry, &now.data, &now.size)) return;
    std::free(p_kept[0].data);
    p_kept[0] = p_kept[1];
    p_kept[1] = now;
}

/* ---- pictures ---- */
void put32(std::vector<uint8_t> &o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back((uint8_t)(v >> s)); }
void chunk(FILE *f, const char *type, const std::vector<uint8_t> &data) {
    std::vector<uint8_t> o;
    put32(o, (uint32_t)data.size());
    o.insert(o.end(), type, type + 4);
    o.insert(o.end(), data.begin(), data.end());
    put32(o, (uint32_t)crc32(0, o.data() + 4, (uInt)(o.size() - 4)));
    std::fwrite(o.data(), 1, o.size(), f);
}
/* The rows come from OpenGL, so the last one is the top. */
void write_png(const fs::path &path, const Picture &p) {
    const size_t row = (size_t)p.w * 3;
    std::vector<uint8_t> raw;
    raw.reserve((row + 1) * p.h);
    for (int y = p.h - 1; y >= 0; --y) {
        const uint8_t *now = &p.rgb[y * row], *up = y + 1 < p.h ? now + row : nullptr;
        raw.push_back(2);                              /* each row as the difference from the one above */
        for (size_t x = 0; x < row; ++x) raw.push_back((uint8_t)(now[x] - (up ? up[x] : 0)));
    }
    uLongf size = compressBound((uLong)raw.size());
    std::vector<uint8_t> packed(size), head;
    if (compress2(packed.data(), &size, raw.data(), (uLong)raw.size(), 4) != Z_OK) return;
    packed.resize(size);
    FILE *f = open_file(path, "wb");
    if (!f) return;
    std::fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    put32(head, (uint32_t)p.w); put32(head, (uint32_t)p.h);
    for (const int b : {8, 2, 0, 0, 0}) head.push_back((uint8_t)b);
    chunk(f, "IHDR", head); chunk(f, "IDAT", packed); chunk(f, "IEND", {});
    std::fclose(f);
}

#define GL_FUNCTIONS(X) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage) X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLBUFFERDATAPROC, glBufferData) \
    X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange) X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer)
#define DECLARE(type, name) type p_##name = nullptr;
GL_FUNCTIONS(DECLARE)

struct Small {                                         /* the clip: a small copy, read two pictures later so nothing waits */
    GLuint frame = 0, store = 0, pack[2] = {};
    int w = 0, h = 0, turn = 0, filled = 0;
} g_small;
bool g_failed = false;

bool gl_ready() {
    if (g_failed) return false;
    if (p_glUnmapBuffer) return true;
#define LOAD(type, name) p_##name = (type)SDL_GL_GetProcAddress(#name); g_failed = g_failed || !p_##name;
    GL_FUNCTIONS(LOAD)
    return !g_failed;
}
/* What reading pictures changes, put back at the end. */
struct Keep {
    GLint read, draw, render, pack, row, align;
    GLboolean cut;
    Keep() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &render); glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &row); glGetIntegerv(GL_PACK_ALIGNMENT, &align);
        cut = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0); glPixelStorei(GL_PACK_ALIGNMENT, 4);
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)draw);
    }
    ~Keep() {
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read); p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
        p_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)render); p_glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
        glPixelStorei(GL_PACK_ROW_LENGTH, row); glPixelStorei(GL_PACK_ALIGNMENT, align);
        if (cut) glEnable(GL_SCISSOR_TEST);
    }
};
std::shared_ptr<Picture> without_alpha(const uint8_t *rgba, int w, int h) {
    auto p = std::make_shared<Picture>();
    p->w = w; p->h = h;
    p->rgb.resize((size_t)w * h * 3);
    for (size_t i = 0, n = (size_t)w * h; i < n; ++i) std::memcpy(&p->rgb[3 * i], rgba + 4 * i, 3);
    return p;
}
void clip_frame(int w, int h) {
    const Keep keep;
    const int sh = std::min(kClipHeight, h), sw = std::max(1, (int)((long long)w * sh / h));
    const size_t bytes = (size_t)sw * sh * 4;
    if (!g_small.frame) {
        p_glGenFramebuffers(1, &g_small.frame); p_glGenRenderbuffers(1, &g_small.store); p_glGenBuffers(2, g_small.pack);
    }
    if (sw != g_small.w || sh != g_small.h) {
        g_small.w = sw; g_small.h = sh; g_small.filled = 0;
        p_glBindRenderbuffer(GL_RENDERBUFFER, g_small.store);
        p_glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, sw, sh);
        p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_small.frame);
        p_glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, g_small.store);
        for (const GLuint b : g_small.pack) { p_glBindBuffer(GL_PIXEL_PACK_BUFFER, b); p_glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)bytes, nullptr, GL_STREAM_READ); }
    }
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_small.frame);
    p_glBlitFramebuffer(0, 0, w, h, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, g_small.frame);
    p_glBindBuffer(GL_PIXEL_PACK_BUFFER, g_small.pack[g_small.turn]);
    if (g_small.filled == 2)
        if (const void *at = p_glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, (GLsizeiptr)bytes, GL_MAP_READ_BIT)) {
            p_clip.push_back(without_alpha(static_cast<const uint8_t *>(at), sw, sh));
            if (p_clip.size() > (size_t)kClipFrames) p_clip.pop_front();
            p_glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        }
    glReadPixels(0, 0, sw, sh, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    g_small.turn ^= 1;
    g_small.filled = std::min(2, g_small.filled + 1);
}
void picture(int w, int h) {
    std::shared_ptr<Picture> whole;
    {
        const Keep keep;
        std::vector<uint8_t> rgba((size_t)w * h * 4);
        p_glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        whole = without_alpha(rgba.data(), w, h);
    }
    const fs::path file = p_dir / named("mark-%u.png", p_id), folder = p_dir / named("mark-%u-motion", p_id);
    p_writers.emplace_back([whole, file, folder, clip = p_clip] {
        write_png(file, *whole);
        std::error_code error;
        fs::create_directories(folder, error);
        for (size_t i = 0; i < clip.size(); ++i) write_png(folder / named("f%03d.png", (int)i), *clip[i]);
    });
}

/* ---- the three keys ---- */
void mark(const char *over) {
    p_id = std::max((unsigned)std::time(nullptr), p_id + 1);
    ++p_number;
    const int now[5] = {(int)frame(), half(kArea), here_x(), here_y(), psx_mod_read_byte(kGameMode)};
    std::copy(now, now + 5, p_where);
    p_due.push_back(p_dir / named("mark-%u.pst", p_id));
    if (const State &s = p_kept[0].data ? p_kept[0] : p_kept[1]; s.data)
        if (FILE *f = open_file(p_dir / named("mark-%u-before.pst", p_id), "wb")) { std::fwrite(s.data, 1, s.size, f); std::fclose(f); }
    line("%d MARK %d %d %d mode %d mark-%u #%u%s%s", now[0], now[1], now[2], now[3], now[4], p_id, p_number, over ? " over " : "", over ? over : "");
    if (p_buttons) std::fflush(p_buttons);
    p_picture_due = true;
    p_banner_until = 0;
}
void note() {
    if (!p_id) return;
    const fs::path file = p_dir / named("mark-%u.txt", p_id);
    if (const char *test = std::getenv("BOF3_DIAG_NOTE")) {              /* the tests' note, without the box */
        std::ofstream(file) << test << "\n";
    } else {
#ifdef _WIN32
        std::wstring path;
        for (const wchar_t c : file.wstring()) path += c == L'\'' ? L"''" : std::wstring(1, c);
        std::wstring command = L"powershell.exe -NoProfile -WindowStyle Hidden -Command \"Add-Type -AssemblyName Microsoft.VisualBasic; "
            L"$t = [Microsoft.VisualBasic.Interaction]::InputBox('What is wrong at MARK " + std::to_wstring(p_number) + L"?', 'Breath of Fire III mark note'); "
            L"if ($t) { Set-Content -LiteralPath '" + path + L"' -Value $t -Encoding UTF8 }\"";
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi;
        if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
#endif
    }
    line("%u NOTE mark-%u.txt #%u", frame(), p_id, p_number);
}
void prompt() {
    if (!p_id) return;
    std::string said;
    { std::ifstream in(p_dir / named("mark-%u.txt", p_id)); std::getline(in, said); }
    if (said.rfind("\xEF\xBB\xBF", 0) == 0) said.erase(0, 3);
    while (!said.empty() && (said.back() == '\r' || said.back() == ' ')) said.pop_back();
    const std::string id = std::to_string(p_id), t = std::to_string(p_session);
    const std::string out =
        "Breath of Fire III recomp bug report: MARK " + std::to_string(p_number) + " (session " + t + ")\n\n"
        "What's wrong: " + (said.empty() ? "(no note: see the picture and the clip)" : said) + "\n\n"
        "Where: frame " + std::to_string(p_where[0]) + ", map " + std::to_string(p_where[1]) + ", x " + std::to_string(p_where[2]) + ", y " + std::to_string(p_where[3])
        + ", game mode " + std::to_string(p_where[4]) + "\n\n"
        "Files (in " + text(p_dir) + "):\n"
        "- mark-" + id + ".pst: save state of the moment\n"
        "- mark-" + id + "-before.pst: save state from up to a minute earlier\n"
        "- mark-" + id + ".png: the window\n"
        "- mark-" + id + "-motion/f000.png ...: the 3 seconds before the mark, 30 pictures a second, the last one is the newest\n"
        "- session-" + t + ".txt: version, settings and the MARK line (#" + std::to_string(p_number) + ")\n"
        "- buttons-" + t + ".txt: what was pressed, by frame\n"
        "- ../logs/game.log: what the game wrote about itself\n\n"
        "Please: load the save state in the hidden debug build (tools/robot), compare with the picture and the clip, find the cause, fix it, "
        "and show this mark again to prove the fix. Look through the logs for anything else that is wrong.\n";
    std::ofstream(p_dir / named("mark-%u-prompt.md", p_id), std::ios::binary) << out;
    if (!std::getenv("BOF3_DIAG_NOTE")) SDL_SetClipboardText(out.c_str());   /* a test leaves the person's clipboard alone */
    line("%u PROMPT mark-%u-prompt.md #%u", frame(), p_id, p_number);
}
void close() {
    for (auto &w : p_writers) if (w.joinable()) w.join();
    p_writers.clear();
    if (p_buttons) std::fflush(p_buttons);
}
struct AtEnd { ~AtEnd() { close(); } } g_at_end;
}  // namespace

bool bof3_playtest_on() {
    static const bool on = start();
    return on;
}

void bof3_playtest_step() {
    if (!bof3_playtest_on()) return;
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    static uint32_t last = 0, kept = 120 - kHalfMinute, checked = 0;   /* the first one comes after two seconds */
    static int map = -1, held = -1;
    static bool battle = false;
    const uint32_t now = frame();
    if (last && (now < last || now - last > 900)) { line("%u JUMP from %u (a state was loaded, rewinding or a restart)", now, last); kept = now + 120 - kHalfMinute; checked = now; }
    last = now;
    const bool fight = psx_mod_read_byte(kGameMode) == kBattle;
    if (half(kArea) != map || fight != battle) {
        map = half(kArea);
        if (fight && !battle) line("%u BATTLE %d %d %d story fight %d", now, map, here_x(), here_y(), psx_mod_read_byte(kFight));
        else line("%u %s %d %d %d", now, battle && !fight ? "BATTLE-END" : "MAP", map, here_x(), here_y());
        battle = fight;
    }
    if (const int pad = half(kPad); pad != held) { held = pad; if (p_buttons) std::fprintf(p_buttons, "%u %04X\n", now, (unsigned)pad); }
    if (now - kept >= kHalfMinute) { kept = now; p_keep_due = true; if (p_buttons) std::fflush(p_buttons); }
    if (now - checked >= kTenMinutes) { checked = now; p_due.push_back(p_dir / named("check-%lld-%u.pst", p_session, now)); line("%u CHECK %d %d %d", now, map, here_x(), here_y()); }
    if (p_keep_due || !p_due.empty()) savestate_request_checkpoint(capture);
}

bool bof3_playtest_key(int key, const char *over) {
    if (!bof3_playtest_on() || (key != 'b' && key != 'n' && key != ',')) return false;
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    if (key == 'b') mark(over);
    else if (key == 'n') note();
    else prompt();
    return true;
}

void bof3_playtest_before_menu(int w, int h) {
    static Uint64 next = 0;
    if (!bof3_playtest_on() || SDL_GetTicks() < next || !gl_ready()) return;
    next = std::max<Uint64>(next + 33, SDL_GetTicks() + 16);
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    clip_frame(w, h);
}
void bof3_playtest_after_menu(int w, int h) {
    if (!bof3_playtest_on()) return;
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    if (!p_picture_due) return;
    p_picture_due = false;
    if (gl_ready()) picture(w, h);
    p_banner_until = SDL_GetTicks() + 1500;
}
std::string bof3_playtest_banner() {
    if (!bof3_playtest_on()) return "";
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    return SDL_GetTicks() < p_banner_until ? named("MARK %u", p_number) : "";
}
void bof3_playtest_detach() {
    std::lock_guard<std::recursive_mutex> lock(p_lock);
    close();
    g_small = Small();
}
