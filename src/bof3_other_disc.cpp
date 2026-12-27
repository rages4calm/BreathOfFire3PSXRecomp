/* The Japanese, the French and the German disc have a program of their own beside this one. The Companion picks the right one; started any
 * other way (from RecompLauncher, a shortcut, a terminal) with such a disc, this program starts the other with the same words, waits for it
 * and ends the way it ended.
 *
 * --check-disc with --disc FILE only says whether this program can play that disc, and starts nothing: exit code 0 or 1. The Mac app
 * asks this before it keeps a disc (tools/make_mac_app.sh). */
#include "bof3_options.h"
#include "bof3_where.h"

#if !defined(BOF3_JAPAN) && !defined(BOF3_FRANCE) && !defined(BOF3_GERMANY) && !defined(__ANDROID__)
#include "disc_identity.h"
#include "psx_sdl.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <process.h>
#else
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <crt_externs.h>
#endif

namespace {
namespace fs = std::filesystem;

/* The program for this disc, or nullptr when it is this one. The disc's own list of files is in its first blocks, and the game's
 * program is named in it. */
const char *program_for(fs::path disc) {
    auto kind = disc.extension().u8string();
    std::transform(kind.begin(), kind.end(), kind.begin(), [](auto c) { return c >= 'A' && c <= 'Z' ? (decltype(c))(c + 32) : c; });
    if (kind == u8".cue") {
        std::ifstream sheet(disc, std::ios::binary);
        std::string line, name;
        for (int i = 0; i < 100 && name.empty() && std::getline(sheet, line); ++i) {
            const auto a = line.find("FILE \""), b = a == std::string::npos ? a : line.find('"', a + 6);
            if (b != std::string::npos) name = line.substr(a + 6, b - a - 6);
        }
        if (name.empty()) return nullptr;
        disc = disc.parent_path() / fs::u8path(name);
    }
    std::ifstream in(disc, std::ios::binary);
    std::string start(64 * 2352, '\0');
    in.read(start.data(), (std::streamsize)start.size());
    start.resize((size_t)std::max<std::streamsize>(0, in.gcount()));
    for (const auto &[file, program] : {std::pair{"SLPS_009.90", "BreathOfFire3Japan"}, std::pair{"SLES_013.19", "BreathOfFire3France"}, std::pair{"SLES_013.20", "BreathOfFire3Germany"}})
        if (start.find(file) != std::string::npos) return program;
    return nullptr;
}

[[noreturn]] void check(const fs::path &disc) {
    bool plays = false;
    try {
        const auto id = PSXRecompV4::identify_disc(disc, "SLUS-00422", 0, false, false);
        plays = id.opened && id.has_header && id.serial_matches && id.toc_opened;       /* the last: a .cue with all its files */
        std::printf("%s: %s %s\n", plays ? "yes" : "no", id.detected_serial.c_str(), id.detail.c_str());
    } catch (const std::exception &e) { std::printf("no: %s\n", e.what()); }
    std::fflush(stdout);
    std::_Exit(plays ? 0 : 1);
}

/* The toolkit refuses another disc after this, but shows a window only when started without --no-launcher. Without a word the player sees
 * the game close: from RecompLauncher just "code 1". */
void say_why(const fs::path &disc, const char *program) {
    for (const char *quiet : {"--hidden-window", "--headless", "--headless-opengl"}) if (bof3_started_with(quiet)) return;
    if (std::getenv("BOF3_NO_BOXES") || !bof3_started_with("--no-launcher")) return;
    const auto id = PSXRecompV4::identify_disc(disc, "SLUS-00422", 0, false, false);
    if (!id.opened || !id.has_header || id.serial_matches) return;      /* the first two get a window from the toolkit */
    const auto &number = id.detected_serial;
    std::string text;
    if (program) text = "This disc needs the program " + std::string(program) + ", which is not beside the game. Please unpack the whole download again.";
    else text = (number == "SLES-01304" ? "This is the British disc (SLES-01304). It does not work yet: it is another build of the game."
                 : number.empty()       ? "This is not a disc the game can play."
                                        : "This disc is " + number + ".") +
        std::string("\n\nThe game needs one of these discs of Breath of Fire III:\nAmerican, SLUS-00422\nJapanese, SLPS-00990\nFrench, SLES-01319\nGerman, SLES-01320");
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Breath of Fire III: this disc does not work", text.c_str(), nullptr);
}
}  // namespace

void bof3_other_disc() {
    if (bof3_started_with("--version")) return;
    try {
#ifdef _WIN32
        int count = 0;
        wchar_t **given = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!given) return;
        fs::path disc;
        for (int i = 1; i + 1 < count; ++i) if (!wcscmp(given[i], L"--disc")) disc = given[i + 1];
        wchar_t self[4096];
        const DWORD length = GetModuleFileNameW(nullptr, self, 4096);
        if (bof3_started_with("--check-disc")) check(disc);
        if (disc.empty() || !length || length == 4096) return;
        const char *const name = program_for(disc);
        const fs::path other = fs::path(self).parent_path() / (std::string(name ? name : "") + ".exe");
        if (!name || !fs::exists(other)) { say_why(disc, name); return; }
        std::vector<std::wstring> words{other.wstring()};
        for (int i = 1; i < count; ++i) words.emplace_back(given[i]);
        std::vector<const wchar_t *> list;
        for (auto &word : words) {              /* the way Windows takes a line apart again */
            std::wstring quoted = L"\"";
            size_t slashes = 0;
            for (const wchar_t c : word) {
                if (c == L'\\') { ++slashes; continue; }
                quoted.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
                slashes = 0;
                quoted += c;
            }
            quoted.append(slashes * 2, L'\\');
            word = quoted + L"\"";
            list.push_back(word.c_str());
        }
        list.push_back(nullptr);
        /* Whoever closes this program closes the game with it. */
        const HANDLE both = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION rule{};
        rule.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (both) SetInformationJobObject(both, JobObjectExtendedLimitInformation, &rule, sizeof rule);
        const intptr_t started = _wspawnv(_P_NOWAIT, other.c_str(), list.data());
        if (started == -1) return;
        const HANDLE game = (HANDLE)started;
        if (both) AssignProcessToJobObject(both, game);
        AllowSetForegroundWindow(GetProcessId(game));
        WaitForSingleObject(game, INFINITE);
        DWORD result = 1;
        GetExitCodeProcess(game, &result);
        std::_Exit((int)result);
#else
        std::vector<std::string> words;
#if defined(__APPLE__)               /* no /proc there */
        for (int i = 0; i < *_NSGetArgc(); ++i) words.push_back((*_NSGetArgv())[i]);
#else
        std::ifstream line("/proc/self/cmdline", std::ios::binary);
        for (std::string word; std::getline(line, word, '\0');) words.push_back(word);
#endif
        fs::path disc;
        for (size_t i = 1; i + 1 < words.size(); ++i) if (words[i] == "--disc") disc = words[i + 1];
        if (bof3_started_with("--check-disc")) check(disc);
        if (disc.empty()) return;
        const char *const name = program_for(disc);
#if defined(__APPLE__)
        const fs::path other = fs::u8path(bof3_program_folder()) / (name ? name : "");
#else
        const fs::path other = fs::read_symlink("/proc/self/exe").parent_path() / (name ? name : "");
#endif
        if (!name || !fs::exists(other)) { say_why(disc, name); return; }
        words[0] = other.string();
        std::vector<char *> list;
        for (auto &word : words) list.push_back(word.data());
        list.push_back(nullptr);
        execv(other.c_str(), list.data());      /* comes back only when it did not work: then the message about a wrong disc follows */
#endif
    } catch (const std::exception &e) {
        std::fprintf(stderr, "[bof3] the other disc: %s\n", e.what());
    }
}
#else
void bof3_other_disc() {}
#endif
