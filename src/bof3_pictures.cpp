/* Picture packs, and the HD pictures the Companion makes from the player's disc. The toolkit finds and draws the new pictures; this tells it which folder to take them from. */
#include "bof3_options.h"
#include "gpu_hd_textures.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

/* The new trees and plants come with the game (assets/plants) and lie over whatever pictures are in use. */
static bool plants() {
    static bool on = false;
    if (const bool now = !std::strcmp(bof3_option_get("picture.plants"), "true"); now != on) {
        char error[256] = "";
        if (gpu_hd_textures_set_extra_root(now ? (std::string(bof3_program_folder()) + "plants").c_str() : "", error, sizeof error)) on = now;
        else std::fprintf(stderr, "bof3: new plants: %s\n", error);
    }
    return on;
}

void bof3_pictures_step(void) {
    static unsigned seen = ~0u;
    static std::string shown = "off0";
    if (seen == bof3_options_generation) return;
    seen = bof3_options_generation;
    const bool over = plants();
    const std::string pack = bof3_option_get("packs.pictures");
    const bool on = pack != "off", collect = !std::strcmp(bof3_option_get("packs.collect"), "true");
    /* The Companion makes these (launcher/hd). A pack the player chose, and collecting, come first. */
    const std::string made = std::string(bof3_folder()) + "hd-pictures";
    std::error_code ignored;
    const bool hd = !on && !collect && !std::strcmp(bof3_option_get("picture.hd"), "true") && std::filesystem::is_directory(std::filesystem::u8path(made) / "replacements", ignored);
    const std::string wish = pack + (collect ? "1" : hd ? "2" : "0");
    /* HD off and on again: the pictures stay loaded and only the drawing changes, so the player can compare on the spot. */
    if (shown == "off2" && (wish == "off0" || wish == "off2")) {
        const bool original = !hd && !over;                /* that shows the originals for the plants as well */
        if ((gpu_hd_textures_native_preview() != 0) != original) gpu_hd_textures_toggle_preview();
        if (hd || original) return;
    }
    if (wish == shown) return;
    shown = wish;
    const std::string folder = hd ? made : on || collect ? std::string(bof3_folder()) + "pictures/" + (on ? pack : "My pack") : "";
    /* Tens of thousands of HD pictures: reading them all at the start would hold up the game. Each comes when it is first drawn. */
    gpu_hd_textures_set_preload_limit(hd ? 0 : PSX_HD_TEXTURES_PRELOAD_DEFAULT);
    char error[256] = "";
    if (!gpu_hd_textures_configure(folder.c_str(), on || hd, collect, error, sizeof error))
        std::fprintf(stderr, "bof3: picture pack \"%s\": %s\n", hd ? "HD" : pack.c_str(), error);
}
