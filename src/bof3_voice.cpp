/* Text read aloud, and captions. Both off by default.
 *
 * The text of a page is known before its first letter is written, so a page is read once, at its start: the reader walks
 * the script the way UI_MessageDrawScript does, names and numbers included, up to the end of the page. Battle messages
 * and level-ups are not scripts; they are drawn whole by UI_TextDraw every frame, and are read when they appear.
 * Nothing in the game is changed.
 *
 * The voice lives in a thread of its own. A new page cuts off the one before, and the game never waits.
 * Windows keeps its voices in two places: the old ones under Speech, those added in the Windows settings under
 * Speech_OneCore. A voice takes either when it is given the full path, so both are offered.
 *
 * Tests: BOF3_VOICE_WAV=<file> speaks into a file. Without a sound card (SDL_AUDIODRIVER=dummy) nothing is ever heard. */
#include "bof3_where.h"
#include "bof3_voice.h"
#include "bof3_options.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <sapi.h>
#elif defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <cmath>
#include <jni.h>
#elif defined(__linux__)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <csignal>
#include <crt_externs.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
constexpr uint32_t kMessage = us(0x801490A0);                 /* g_UIMessageState */
enum { STATE = 0, FLAGS = 4, CURSOR = 0x10, INDEX = 0x19 };
constexpr uint32_t kTextDraw = us(0x8014F800);                /* UI_TextDraw(x, y, palette, letters, text) */
constexpr uint32_t kVariables = us(0x801490D8);               /* sixteen of 32 letters */
constexpr uint32_t kNames = us(0x80144967), kCharacter = 0xA4, kNameLength = 5;   /* one before the first name */
constexpr uint32_t kLinks = us(0x80010004), kTexts = us(0x80010000);
constexpr uint32_t kSlots = us(0x80181B10), kLeaderId = us(0x80145E90) + 0x79;
constexpr uint32_t kDrawNumbers = us(0x8014FF0C);            /* UI_TextDrawASCII(x, y, palette, text) */
constexpr uint32_t kGameMode = us(0x80143B90), kBattlePart = us(0x801462E0);
enum { BATTLE = 5, RESULTS = 5 };

struct Watch {
    const char *id;
    unsigned seen = ~0u;
    int value = 0;
    int now() {
        if (seen != bof3_options_generation) { seen = bof3_options_generation; value = bof3_option_index(id); }
        return value;
    }
};
Watch s_read{"voice.read"}, s_captions{"voice.captions"};

/* What was read, for the tests. */
std::mutex s_said_lock;
std::vector<std::string> s_said;

/* ------------------------------------------------------------------ letters */

const char *letter(uint8_t c) {
    static char one[2] = {};
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) { one[0] = (char)c; return one; }
    switch (c) {
    case 0xFF: return " ";
    case 0x3A: return "(";
    case 0x3B: return ")";
    case 0x3C: case 0x8D: return ",";
    case 0x3D: return "-";
    case 0x3E: return ".";
    case 0x5C: return "?";
    case 0x5D: return "!";
    case 0x80: return "circle";
    case 0x81: return "cross";
    case 0x82: return "triangle";
    case 0x83: return "square";
    case 0x8B: return "+";
    case 0x8E: return "'";
    case 0x8F: return ":";
    }
    return nullptr;
}

struct Page { std::string text; uint8_t end = 0; };       /* the code it ended with */

void add(std::string &out, uint8_t c) {
    const char *text = letter(c);
    if (!text) {
        static bool logged[256];
        if (!logged[c]) { logged[c] = true; std::fprintf(stderr, "bof3: letter %02X is not known to the reader\n", c); }
        return;
    }
    if (*text == ' ' && (out.empty() || out.back() == ' ')) return;
    out += text;
}

/* One page of a script. A piece put into it (a name, a number, a linked word) is never deeper than one, as in the game. */
Page page_at(uint32_t at, int most = 0x7FFFFFFF) {
    Page page;
    std::string &out = page.text;
    uint32_t back = 0;
    int left = 0, letters = 0;
    for (int guard = 0; guard < 2000 && letters < most; ++guard) {
        if (back && left-- == 0) { at = back; back = 0; }
        const uint8_t c = psx_mod_read_byte(at++);
        const auto into = [&](uint32_t where, int length) { if (!back) { back = at; at = where; left = length; } };
        switch (c) {
        case 0x00:
            if (back) { at = back; back = 0; continue; }
            page.end = c;
            return page;
        case 0x01: add(out, 0xFF); continue;
        case 0x02: case 0x16: page.end = c; return page;
        case 0x14: page.end = c; return page;             /* the answers stand before it */
        case 0x03: into(kNames + 1 + psx_mod_read_byte(kSlots + (psx_mod_read_byte(kLeaderId) & 15)) * kCharacter, kNameLength); continue;
        case 0x04: { const uint32_t who = psx_mod_read_byte(at++); into(kNames + 1 + who * kCharacter, kNameLength); continue; }
        case 0x07: { const uint32_t n = psx_mod_read_byte(at++) & 15; into(kVariables + n * 32, 32); continue; }
        case 0x08: {
            const uint32_t links = kTexts + psx_mod_read_word(kLinks), n = psx_mod_read_byte(at++);
            into(links + 1 + psx_mod_read_half(links + n * 2), 16);
            continue;
        }
        case 0x05: case 0x0A: case 0x0C: case 0x0F: ++at; continue;          /* colour, sound, box, movement */
        case 0x06: case 0x09: case 0x0B: case 0x0D: case 0x0E: case 0x10: case 0x11: continue;
        case 0x12: case 0x13: case 0x15: ++at; ++letters; continue;           /* a picture of two bytes */
        default: add(out, c); ++letters; continue;
        }
    }
    return page;
}

/* ------------------------------------------------------------------ the voice */

struct Settings { std::string voice; int rate = 0, volume = 100; };
std::mutex s_lock;
std::condition_variable s_wake;
std::deque<std::string> s_queue;
Settings s_settings;
bool s_changed = false, s_quit = false;
std::thread s_thread;

#ifdef _WIN32
std::wstring wide(const std::string &s) {
    std::wstring out((size_t)MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), (int)out.size());
    return out;
}
const char *const kPlaces[] = {"SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens", "SOFTWARE\\Microsoft\\Speech_OneCore\\Voices\\Tokens"};

/* Taken from sapi.h; the library that would hold them is not part of every toolchain. */
constexpr CLSID kSpVoice = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};
constexpr CLSID kSpObjectToken = {0xEF411752, 0x3736, 0x4CB4, {0x9C, 0x8C, 0x8E, 0xF4, 0xCC, 0xB5, 0x8E, 0xFE}};
constexpr CLSID kSpStream = {0x715D9C59, 0x4442, 0x11D2, {0x96, 0x05, 0x00, 0xC0, 0x4F, 0x8E, 0xE6, 0x28}};
constexpr IID kISpVoice = {0x6C44DF74, 0x72B9, 0x4992, {0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}};
constexpr IID kISpObjectToken = {0x14056589, 0xE16C, 0x11D2, {0xBB, 0x90, 0x00, 0xC0, 0x4F, 0x8E, 0xE6, 0xC0}};
constexpr IID kISpStream = {0x12E3CCA9, 0x7518, 0x44C5, {0xA5, 0xE7, 0xBA, 0x5A, 0x79, 0xCB, 0x92, 0x9E}};
constexpr GUID kWave = {0xC31ADBAE, 0x527F, 0x4FF5, {0xA2, 0x30, 0xF6, 0x2B, 0xB6, 0x1F, 0xF7, 0x0C}};

void use(ISpVoice *voice, const Settings &s) {
    voice->SetRate(s.rate);
    voice->SetVolume((USHORT)s.volume);
    voice->SetVoice(nullptr);
    for (const char *place : kPlaces) {
        HKEY key;
        const std::string path = std::string(place) + "\\" + s.voice;
        if (s.voice.empty() || RegOpenKeyExW(HKEY_LOCAL_MACHINE, wide(path).c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        RegCloseKey(key);
        ISpObjectToken *token = nullptr;
        if (FAILED(CoCreateInstance(kSpObjectToken, nullptr, CLSCTX_ALL, kISpObjectToken, (void **)&token))) return;
        if (SUCCEEDED(token->SetId(nullptr, wide("HKEY_LOCAL_MACHINE\\" + path).c_str(), FALSE))) voice->SetVoice(token);
        token->Release();
        return;
    }
}

void speaker() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const char *driver = std::getenv("SDL_AUDIODRIVER"), *file = std::getenv("BOF3_VOICE_WAV");
    const bool quiet = driver && !std::strcmp(driver, "dummy");
    ISpVoice *voice = nullptr;
    ISpStream *stream = nullptr;
    if (file || !quiet) {
        if (FAILED(CoCreateInstance(kSpVoice, nullptr, CLSCTX_ALL, kISpVoice, (void **)&voice))) {
            voice = nullptr;
            std::fprintf(stderr, "bof3: Windows has no voice to read with\n");
        }
    }
    if (voice && file) {
        WAVEFORMATEX format = {WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
        if (SUCCEEDED(CoCreateInstance(kSpStream, nullptr, CLSCTX_ALL, kISpStream, (void **)&stream)) &&
            SUCCEEDED(stream->BindToFile(wide(file).c_str(), SPFM_CREATE_ALWAYS, &kWave, &format, 0)))
            voice->SetOutput(stream, TRUE);
        else { voice->Release(); voice = nullptr; }       /* never aloud in a test */
    }
    std::unique_lock<std::mutex> lock(s_lock);
    for (;;) {
        s_wake.wait(lock, [] { return s_quit || !s_queue.empty(); });
        if (s_quit) break;
        const std::string text = std::move(s_queue.front());
        s_queue.pop_front();
        const bool changed = s_changed;
        const Settings settings = s_settings;
        s_changed = false;
        lock.unlock();
        if (voice) {
            if (changed) use(voice, settings);
            voice->Speak(wide(text).c_str(), SPF_IS_NOT_XML | (file ? SPF_DEFAULT : SPF_ASYNC | SPF_PURGEBEFORESPEAK), nullptr);
        }
        lock.lock();
    }
    lock.unlock();
    if (voice) {
        if (!file) voice->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        voice->Release();
    }
    if (stream) { stream->Close(); stream->Release(); }
    CoUninitialize();
}

#elif defined(__ANDROID__)
/* The phone's own voice, through GameActivity.speak(text, rate, volume); an empty text stops it. */
void speaker() {
    const auto tell = [](const std::string &text, const Settings &s) {
        JNIEnv *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
        jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!env || !activity) return;
        jclass type = env->GetObjectClass(activity);
        if (jmethodID speak = env->GetMethodID(type, "speak", "(Ljava/lang/String;FF)V")) {
            jstring words = env->NewStringUTF(text.c_str());
            env->CallVoidMethod(activity, speak, words, (jfloat)std::pow(2.0, s.rate / 5.0), (jfloat)(s.volume / 100.0));
            env->DeleteLocalRef(words);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(type);
        env->DeleteLocalRef(activity);
    };
    std::unique_lock<std::mutex> lock(s_lock);
    for (;;) {
        s_wake.wait(lock, [] { return s_quit || !s_queue.empty(); });
        if (s_quit) break;
        const std::string text = std::move(s_queue.front());
        s_queue.pop_front();
        const Settings settings = s_settings;
        lock.unlock();
        tell(text, settings);
        lock.lock();
    }
}
#elif defined(__linux__)
/* The desktop's own reader (speech-dispatcher), through its spd-say command. It takes the text and speaks by itself; without
 * it nothing is read and the captions still work. */
void speaker() {
    const char *driver = std::getenv("SDL_AUDIODRIVER");
    const bool quiet = driver && !std::strcmp(driver, "dummy");
    bool there = !quiet, spoke = false;
    const auto tell = [&](const std::string &text, const Settings &s) {
        const std::string rate = std::to_string(s.rate * 10), volume = std::to_string(s.volume * 2 - 100);
        const char *argv[] = {"sh", "-c", "command -v spd-say >/dev/null || exit 7; spd-say -C; [ -z \"$1\" ] || exec spd-say -r \"$2\" -i \"$3\" -- \"$1\"",
                              "sh", text.c_str(), rate.c_str(), volume.c_str(), nullptr};
        pid_t child;
        int result = 0;
        if (posix_spawnp(&child, "sh", nullptr, nullptr, const_cast<char *const *>(argv), environ)) return false;
        waitpid(child, &result, 0);
        return !(WIFEXITED(result) && WEXITSTATUS(result) == 7);
    };
    std::unique_lock<std::mutex> lock(s_lock);
    for (;;) {
        s_wake.wait(lock, [] { return s_quit || !s_queue.empty(); });
        if (s_quit) break;
        const std::string text = std::move(s_queue.front());
        s_queue.pop_front();
        const Settings settings = s_settings;
        lock.unlock();
        if (there) {
            spoke = there = tell(text, settings);
            if (!there) std::fprintf(stderr, "bof3: no spd-say (speech-dispatcher) to read with\n");
        }
        lock.lock();
    }
    lock.unlock();
    if (spoke) tell("", {});
}
#elif defined(__APPLE__)
/* The Mac's own voice, through its say command. A new text, or the end of the game, stops the one before. */
void speaker() {
    const char *driver = std::getenv("SDL_AUDIODRIVER");
    const bool quiet = driver && !std::strcmp(driver, "dummy");
    pid_t child = 0;
    std::unique_lock<std::mutex> lock(s_lock);
    for (;;) {
        s_wake.wait(lock, [] { return s_quit || !s_queue.empty(); });
        std::string text;
        if (!s_quit) { text = std::move(s_queue.front()); s_queue.pop_front(); }
        const bool quit = s_quit;
        const Settings settings = s_settings;
        lock.unlock();
        if (child) { kill(child, SIGTERM); waitpid(child, nullptr, 0); child = 0; }
        if (quit) return;
        if (!text.empty() && !quiet) {
            const std::string rate = std::to_string(175 + settings.rate * 12);
            char volume[32];
            std::snprintf(volume, sizeof volume, "[[volm %.2f]] ", settings.volume / 100.0);
            text.insert(0, volume);
            const char *argv[] = {"/usr/bin/say", "-r", rate.c_str(), "--", text.c_str(), nullptr};
            if (posix_spawn(&child, argv[0], nullptr, nullptr, const_cast<char *const *>(argv), *_NSGetEnviron())) child = 0;
        }
        lock.lock();
    }
}
#else
void speaker() {}
#endif

void speak(const std::string &text) {
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_quit) return;
    if (!s_thread.joinable()) s_thread = std::thread(speaker);
    if (!std::getenv("BOF3_VOICE_WAV")) s_queue.clear();
    s_queue.push_back(text);
    s_wake.notify_one();
}

/* ------------------------------------------------------------------ what is shown and said */

std::mutex s_caption_lock;
std::string s_caption;
unsigned s_caption_number = 0;
std::atomic<bool> s_low{false};                           /* the screens after a battle use the top */
int s_caption_left = 0;                                   /* steps it stays at least, -1: until its box closes */

bool results() { return psx_mod_read_byte(kGameMode) == BATTLE && psx_mod_read_byte(kBattlePart) == RESULTS; }

void say(const std::string &text, bool stays, bool caption = true) {
    if (text.empty()) return;
    if (s_read.now()) {
        std::string spoken;
        for (const char c : text) {
            if (c == '\n') spoken += std::isalnum((unsigned char)spoken.back()) ? ". " : " ";
            else spoken += c;
        }
        speak(spoken);
    }
    {
        std::lock_guard<std::mutex> lock(s_said_lock);
        if (s_said.size() < 4000) s_said.push_back(text);
    }
    if (!caption) return;
    s_low = results();
    std::lock_guard<std::mutex> lock(s_caption_lock);
    s_caption = s_captions.now() ? text : "";
    s_caption_left = stays ? -1 : 120 + 4 * (int)text.size();
    ++s_caption_number;
}

bool wanted() { return s_read.now() || s_captions.now(); }

bool s_started = false;                                   /* the page now being written was read */
int s_talking = 0;                                        /* steps until the page is read out, about */
bool s_box = false;                                       /* the caption belongs to a box that waits for the player */

/* Lines drawn whole. They are drawn anew for every picture; one that was there long enough to stop growing is read,
 * and forgotten when it was gone for a while. */
struct Line {
    int x, y;
    std::string text;
    bool small;                                           /* a turn or a command under the cursor: no caption */
    int seen = 0, missing = 0;
    bool drawn = true, read = false;
};
std::vector<Line> s_lines;
constexpr int kStill = 16, kGone = 12;

/* The window at the top names whose turn it is and the command under the cursor, and also holds the messages. */
bool names_a_command(uint32_t text) {
    for (uint32_t slot = us(0x801EB4F0); slot < us(0x801EB550); slot += 12)
        if (psx_mod_read_byte(slot) && psx_mod_read_word(slot + 4) == text) return psx_mod_read_byte(slot + 1) == 1;
    return false;
}

void read_lines() {
    std::string all, large;
    int row = -1, large_row = -1;
    const auto add_to = [](std::string &out, int &at, const Line &l) {
        if (!out.empty()) out += l.y == at ? ' ' : '\n';
        out += l.text;
        at = l.y;
    };
    bool growing = false;
    for (auto &l : s_lines) {
        if (l.drawn) { l.missing = 0; ++l.seen; } else ++l.missing;
        l.drawn = false;
        growing = growing || (!l.read && l.missing == 0 && l.seen < kStill);
    }
    std::erase_if(s_lines, [](const Line &l) { return l.missing > kGone; });
    if (growing) return;
    std::stable_sort(s_lines.begin(), s_lines.end(), [](const Line &a, const Line &b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    for (auto &l : s_lines) {
        if (l.read || l.seen < kStill) continue;
        l.read = true;
        add_to(all, row, l);
        if (!l.small) add_to(large, large_row, l);
    }
    if (!large.empty()) say(all, false);
    else if (!all.empty()) say(all, false, false);
}

void drawn(int x, int y, std::string text, bool small) {
    for (auto &l : s_lines) if (l.y == y && l.x == x && l.text == text) { l.drawn = true; return; }
    s_lines.push_back({x, y, std::move(text), small});
}

/* The screens after a battle are tables: a name, what is missing, the next level. */
int number_draw(CPUState *cpu) {
    if (!wanted() || !results()) return 0;
    std::string text;
    for (uint32_t at = cpu->gpr[7]; text.size() < 40; ++at) {
        const uint8_t c = psx_mod_read_byte(at);
        if (c < 32 || c > 126) break;
        if (c != ' ' || !text.empty()) text += (char)c;
    }
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (!text.empty()) drawn((int16_t)cpu->gpr[4], (int16_t)cpu->gpr[5], std::move(text), false);
    return 0;
}

int text_draw(CPUState *cpu) {
    if (!wanted() || psx_mod_read_byte(kGameMode) != BATTLE || ((cpu->gpr[7] & 0xFF) < 18 && !results())) return 0;
    const uint32_t text = psx_mod_read_word(cpu->gpr[29] + 16);
    if (text < 0x80010000 || text >= 0x80200000) return 0;
    std::string line = page_at(text, (int)(cpu->gpr[7] & 0xFF)).text;
    while (!line.empty() && line.back() == ' ') line.pop_back();
    if (line.empty()) return 0;
    drawn((int16_t)cpu->gpr[4], (int16_t)cpu->gpr[5], std::move(line), names_a_command(text));
    return 0;
}

int command(const char *, char *reply, int cap) {
    std::lock_guard<std::mutex> lock(s_said_lock);
    std::string all;
    for (const auto &s : s_said) all += s + "\n";
    s_said.clear();
    return std::snprintf(reply, (size_t)cap, "%s", all.substr(0, (size_t)cap - 1).c_str());
}

[[maybe_unused]] const int s_ready = [] {
    func_override_add("bof3.voice.text", kTextDraw, text_draw, FO_CREDIT_SELF);
    func_override_add("bof3.voice.numbers", kDrawNumbers, number_draw, FO_CREDIT_SELF);
    return psx_mod_register_command("bof3.voice", command);
}();
}  // namespace

void bof3_voice_script() {
    if (!wanted()) { s_started = true; return; }
    if (psx_mod_read_byte(kMessage + INDEX) != 0) { s_started = false; return; }
    if (s_started) return;
    s_started = true;
    Page page = page_at(psx_mod_read_word(kMessage + CURSOR));
    while (!page.text.empty() && page.text.back() == ' ') page.text.pop_back();
    s_box = page.end != 0x16;
    say(page.text, s_box);
    static const int kSteps[] = {30, 22, 16, 12};             /* tenths of a step for a letter: about 14 letters a second at normal speed */
    s_talking = s_read.now() ? 15 + (int)page.text.size() * kSteps[bof3_option_index("voice.speed") & 3] / 10 : 0;
}

bool bof3_voice_talking() { return s_talking > 0 && s_read.now(); }

void bof3_voice_step() {
    static unsigned seen = ~0u;
    if (seen != bof3_options_generation) {
        seen = bof3_options_generation;
        static const int kRates[] = {-3, 0, 3, 6};
        Settings s;
        s.voice = bof3_option_get("voice.name");
        if (s.voice == "default") s.voice.clear();
        s.rate = kRates[bof3_option_index("voice.speed") & 3];
        s.volume = std::atoi(bof3_option_get("voice.volume"));
        { std::lock_guard<std::mutex> lock(s_lock); s_settings = s; s_changed = true; }
        static bool was = false;
        if (was && !s_read.now()) speak("");              /* stop in the middle of a page */
        was = s_read.now() != 0;
        if (!s_captions.now()) { std::lock_guard<std::mutex> lock(s_caption_lock); s_caption.clear(); ++s_caption_number; }
    }
    if (s_talking > 0) --s_talking;
    if (!wanted()) return;

    if (!s_lines.empty()) read_lines();

    std::lock_guard<std::mutex> lock(s_caption_lock);
    if (s_caption.empty()) return;
    const uint8_t state = psx_mod_read_byte(kMessage + STATE);
    const bool closed = state == 2 && psx_mod_read_byte(kMessage + 1) != 0;
    if (s_caption_left > 0 ? --s_caption_left == 0 : closed) { s_caption.clear(); ++s_caption_number; }
}

void bof3_voice_close() {
    { std::lock_guard<std::mutex> lock(s_lock); s_quit = true; s_wake.notify_all(); }
    if (s_thread.joinable()) s_thread.join();
}
static struct AtEnd { ~AtEnd() { bof3_voice_close(); } } s_at_end;      /* the game can end without its menu ever having been there */

std::vector<std::pair<std::string, std::string>> bof3_voices() {
    std::vector<std::pair<std::string, std::string>> out;
#ifdef _WIN32
    const auto narrow = [](const std::wstring &w) {
        std::string s;
        for (const wchar_t c : w) s += c >= 32 && c < 127 ? (char)c : '?';
        return s;
    };
    for (const char *place : kPlaces) {
        HKEY key;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, place, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        for (DWORD i = 0; i < 64; ++i) {
            wchar_t name[128];
            DWORD n = 128;
            if (RegEnumKeyExW(key, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            const std::string id = narrow(name);
            if (std::any_of(out.begin(), out.end(), [&](const auto &v) { return v.first == id; })) continue;
            wchar_t text[160] = L"";
            DWORD size = sizeof text;
            RegGetValueW(key, name, nullptr, RRF_RT_REG_SZ, nullptr, text, &size);   /* "Microsoft Maria - Portuguese (Brazil)" */
            std::string label = narrow(text[0] ? text : name);
            if (label.rfind("Microsoft ", 0) == 0) label.erase(0, 10);
            if (const auto dash = label.find(" - "); dash != std::string::npos) label.replace(dash, 3, ", ");
            out.emplace_back(id, label);
        }
        RegCloseKey(key);
    }
#endif
    return out;
}

bool bof3_caption_low() { return s_low; }

unsigned bof3_caption_number() { std::lock_guard<std::mutex> lock(s_caption_lock); return s_caption_number; }

std::vector<std::string> bof3_caption_lines(int columns) {
    std::string text;
    { std::lock_guard<std::mutex> lock(s_caption_lock); text = s_caption; }
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        while (at < text.size() && text[at] == ' ') ++at;
        if (at < text.size() && text[at] == '\n') { ++at; continue; }
        size_t take = std::min(text.find('\n', at), text.size()) - at;
        if (take > (size_t)columns) {
            const size_t space = text.rfind(' ', at + (size_t)columns);
            take = space == std::string::npos || space <= at ? (size_t)columns : space - at;
        }
        if (take) lines.push_back(text.substr(at, take));
        at += take;
    }
    return lines;
}
