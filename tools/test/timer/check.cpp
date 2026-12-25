/* Proves that each list of splits keeps its own best run: python tools/test/timer/check.py builds and runs this.
 * The timer is the real one; the options and the game's folder are made up here. */
#include "../../../src/bof3_lifetime.h"
#include "../../../src/bof3_options.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

static std::string s_folder;
static int s_show, s_list;
volatile unsigned bof3_options_generation = 1;
extern "C" const char *bof3_folder(void) { return s_folder.c_str(); }
extern "C" int bof3_option_index(const char *id) { return !std::strcmp(id, "game.timer") ? s_show : !std::strcmp(id, "game.timer_list") ? s_list : 0; }
bool bof3_write_file(const std::string &name, const std::string &text) {
    const auto path = std::filesystem::u8path(s_folder + name);
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
    return true;
}

static int s_failed;
static void same(const char *what, const std::string &is, const std::string &wanted) {
    if (is == wanted) { std::printf("PASS %s: %s\n", what, is.c_str()); return; }
    std::printf("FAIL %s: %s, not %s\n", what, is.c_str(), wanted.c_str());
    s_failed = 1;
}
/* The option as the player leaves it, and what stands beside the last split. */
static std::string best(int list) {
    s_show = 0; ++bof3_options_generation; bof3_timer_apply();      /* as a restart: everything is read from the files */
    s_show = 2; s_list = list; ++bof3_options_generation; bof3_timer_apply();
    return bof3_timer_rows().back().middle;
}
static void run(int list, int seconds, const char *last) {
    best(list);
    bof3_timer_started(true);
    bof3_timer_frames((uint32_t)(seconds * 59.94 + 0.5));
    bof3_timer_event(last);
}
static void own(const char *text) { bof3_write_file("speedrun/splits.json", text); }

int main(int, char **argv) {
    s_folder = std::string(argv[1]) + "/";
    same("no run yet", best(0), "-");
    run(0, 600, "boss:55");
    same("all bosses", best(0), "10:00.00");
    run(1, 500, "boss:55");                             /* "My own list" without a file is the list of all bosses */
    same("all bosses, chosen as an own list that is not there", best(0), "8:20.00");
    own("{\"splits\": [{\"name\": \"McNeil\", \"event\": \"map:0\"}]}");
    same("own list, no run yet", best(1), "-");
    run(1, 100, "map:0");
    same("own list", best(1), "1:40.00");
    same("all bosses after a run of the own list", best(0), "8:20.00");
    run(0, 480, "boss:55");
    same("all bosses, faster", best(0), "8:00.00");
    same("own list after a run of all bosses", best(1), "1:40.00");
    /* up to version 0.1.2 the best run of either list was kept in pb.json */
    std::filesystem::remove(std::filesystem::u8path(s_folder + "speedrun/pb-own.json"));
    bof3_write_file("speedrun/pb.json", "{\"list\": \"own\", \"best_total\": 2997, \"splits\": [{\"event\": \"map:0\", \"best\": 2997, \"shortest\": 2997}]}");
    same("own list from an older version", best(1), "0:50.00");
    same("which is not taken for all bosses", best(0), "-");
    std::filesystem::remove(std::filesystem::u8path(s_folder + "speedrun/pb-own.json"));
    run(0, 480, "boss:55");                             /* the first run after the update is one of all bosses */
    same("own list from an older version, after a run of all bosses", best(1), "0:50.00");
    return s_failed;
}
