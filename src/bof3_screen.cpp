/* The finished picture: less flashing, filters for people who see colours differently, brightness, and more screen looks.
 * The toolkit runs a list of passes over the picture (its docs/POST_EFFECTS.md); the list is written here from the options
 * and handed over whenever one of them changes. With all of them off there is no list and nothing runs. The settings menu
 * and messages are drawn afterwards, so they stay plain. */
#include "bof3_options.h"
#include "bof3_light.h"
#include "gpu_render.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

extern "C" {                                                      /* the toolkit's gpu_gl_renderer.h */
void gl_renderer_set_post_shader(const char *path);
void gl_renderer_set_pgxp_depth(int on);
void gl_renderer_set_pgxp_seam(int mode);
int gl_renderer_get_pgxp_seam(void);
}

namespace {

/* Less flashing, as in our Breath of Fire II (its src/bof2_flash.c): the picture is looked at in cells. Each cell keeps a
 * reference that falls at once with the picture and climbs back slowly. When more than an eighth of the cells are clearly
 * brighter than theirs, the whole picture is drawn darker, just enough to end that. A cell may brighten at once by 0.08 of
 * full luminance, below the 0.10 that WCAG 2 counts as a flash, and by 0.06 once it has flashed a moment ago. Strong red
 * counts as brighter than it looks. This lowers the risk; it is no guarantee. */
const char *const kSmaller = R"(
void main() {
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x)
        sum += pow(texture(u_tex, v_uv + (vec2(x, y) - 1.5) * 0.25 * u_rcp).rgb, vec3(2.2));
    o = vec4(pow(sum / 16.0, vec3(1.0 / 2.2)), 1.0);
}
)";
/* red: the cell's reference; green: how dark the picture is drawn; blue: when, in eights of seconds; alpha: 1 + how much
 * it has been flashing. All of it from this pass's own last result. */
const char *const kFlash = R"(
float light(vec2 at) {
    vec3 c = pow(texture(u_tex, at).rgb, vec3(2.2));
    return dot(c, vec3(0.2126, 0.7152, 0.0722)) + 0.3 * max(0.0, c.r - c.g - c.b);
}
void main() {
    vec4 was = texture(u_was, v_uv);
    float now = fract(u_time / 8.0), cell = light(v_uv);
    if (was.a < 0.5) { o = vec4(cell, 1.0, now, 1.0); return; }
    float passed = clamp(fract(now - was.b + 1.0) * 8.0, 0.0, 0.1);
    float again = clamp(was.a - 1.0, 0.0, 1.0);
    float step_ = mix(0.08, 0.06, again), climb = mix(0.5, 0.12, again) * passed;
    float need = 1.0;
    int over[8] = int[8](0, 0, 0, 0, 0, 0, 0, 0);
    for (int y = 0; y < 12; ++y) for (int x = 0; x < 16; ++x) {
        vec2 at = (vec2(x, y) + 0.5) / vec2(16.0, 12.0);
        float l = light(at), most = texture(u_was, at).r + climb + step_;
        for (int i = 0; i < 8; ++i) if (l * pow(0.72, float(i)) > most) ++over[i];
    }
    for (int i = 0; i < 8; ++i) if (over[i] > 24) need = pow(0.72, float(i + 1));
    /* between that step and the one before: near enough, and it keeps the picture from jumping */
    float dark = min(need, was.g + passed * 0.8);
    if (dark < 0.9 && was.g >= 0.9) again = min(1.0, again + 0.5);
    else again = max(0.0, again - passed * 0.5);
    o = vec4(min(cell * dark, was.r + climb), dark, now, 1.0 + again);
}
)";
/* From here to kGlow: what only changes the colour of a dot on its own. All of it that is on runs in one pass over the picture
 * (`c` is the dot's colour), because on a phone each pass over the whole picture costs far more than the sums in it. */
const char *const kDarker = R"(
    c *= pow(clamp(texture(u_flash, vec2(0.5)).g, 0.0, 1.0), 1.0 / 2.2);
)";

/* Colours. How each kind of colour vision sees comes from Machado, Oliveira and Fernandes (2009); what is lost is moved to
 * where it can still be seen, or, to show others what it is like, simply left out. */
const char *const kColours = R"(
    if (u_kind != 0.0) {
        vec3 l = pow(c, vec3(2.2)), seen;
        float kind = abs(u_kind);
        if (kind == 1.0) seen = vec3(dot(l, vec3(0.152286, 1.052583, -0.204868)), dot(l, vec3(0.114503, 0.786281, 0.099216)), dot(l, vec3(-0.003882, -0.048116, 1.051998)));
        else if (kind == 2.0) seen = vec3(dot(l, vec3(0.367322, 0.860646, -0.227968)), dot(l, vec3(0.280085, 0.672501, 0.047413)), dot(l, vec3(-0.011820, 0.042940, 0.968881)));
        else seen = vec3(dot(l, vec3(1.255528, -0.076749, -0.178779)), dot(l, vec3(-0.078411, 0.930809, 0.147602)), dot(l, vec3(0.004733, 0.691367, 0.303900)));
        if (u_kind > 0.0) {
            vec3 lost = l - seen;
            vec3 back = kind == 3.0 ? vec3(lost.r + 0.7 * lost.b, lost.g + 0.7 * lost.b, 0.0) : vec3(0.0, lost.g + 0.7 * lost.r, lost.b + 0.7 * lost.r);
            l += back * u_much;
        } else l = mix(l, seen, u_much);
        c = pow(clamp(l, 0.0, 1.0), vec3(1.0 / 2.2));
    }
    float grey = dot(c, vec3(0.299, 0.587, 0.114));
    c = pow(clamp(mix(vec3(grey), c, u_colour), 0.0, 1.0), vec3(1.0 / u_bright));
)";

/* Screen looks. The PlayStation's picture has 240 lines, whatever size it is drawn at. */
const char *const kTube = R"(
vec3 lit(vec2 at) {
    vec2 inside = step(vec2(0.0), at) * step(at, vec2(1.0));
    return pow(texture(u_tex, at).rgb, vec3(2.2)) * inside.x * inside.y;
}
void main() {
    vec2 at = v_uv;
    if (u_curve > 0.0) {
        vec2 p = v_uv * 2.0 - 1.0;
        p *= 1.0 + u_curve * vec2(p.y * p.y * 0.55, p.x * p.x * 0.8);
        at = p * (1.0 - u_curve * 0.18) * 0.5 + 0.5;
    }
    float line = at.y * 240.0, one = u_size.y / 240.0;
    vec2 to = vec2(1.0 / (240.0 * u_size.x / u_size.y), 1.0 / 240.0);
    vec3 c = lit(at) * 0.5 + (lit(at - vec2(to.x * 0.4, 0.0)) + lit(at + vec2(to.x * 0.4, 0.0))) * 0.25;
    vec3 glow = (lit(at + to * vec2(2.0, 1.5)) + lit(at + to * vec2(-2.0, 1.5)) + lit(at + to * vec2(2.0, -1.5)) + lit(at + to * vec2(-2.0, -1.5))) * 0.25;
    c = mix(c, glow, 0.12);
    float off = fract(line) - 0.5, bright = dot(c, vec3(0.299, 0.587, 0.114));
    float beam = exp(-off * off * mix(16.0, 5.0, sqrt(clamp(bright, 0.0, 1.0))));    /* bright lines are wider */
    c *= mix(1.0, beam * 1.7, clamp(one - 1.5, 0.0, 1.0));    /* no room for lines in a very small window */
    float x = floor(gl_FragCoord.x / max(1.0, floor(one / 4.0)));
    vec3 stripe = u_slot > 0.0
        ? vec3(mod(x, 3.0) == 0.0, mod(x, 3.0) == 1.0, mod(x, 3.0) == 2.0)
        : vec3(mod(x, 2.0) == 0.0, mod(x, 2.0) == 1.0, mod(x, 2.0) == 0.0);
    c *= mix(vec3(0.72), vec3(1.35), stripe);
    if (u_curve > 0.0) {
        vec2 edge = max(at * (1.0 - at), 0.0);
        c *= clamp(pow(edge.x * edge.y * 22.0, 0.22), 0.0, 1.05);
    }
    o = vec4(pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
)";
const char *const kHandheld = R"(
void main() {
    float one = u_size.y / 240.0;
    vec2 many = vec2(floor(u_size.x / one + 0.5), 240.0), at = v_uv * many, cell = floor(at);
    vec3 c = vec3(0.0);
    for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) c += texture(u_tex, (cell + 0.25 + 0.5 * vec2(x, y)) / many).rgb;
    vec2 off = abs(fract(at) - 0.5) * 2.0;
    float gap = 1.0 - 0.34 * clamp(one - 1.5, 0.0, 1.0) * max(smoothstep(0.62, 1.0, off.x), smoothstep(0.62, 1.0, off.y));
    o = vec4(mix(c * 0.25, vec3(dot(c * 0.25, vec3(0.333))), 0.08) * gap * 1.04, 1.0);
}
)";
/* Four squares around every point; the calmest one gives the colour (Kuwahara). */
const char *const kPainted = R"(
void main() {
    float one = max(1.0, u_size.y / 480.0);
    vec3 best = vec3(0.0);
    float calm = 1e9;
    for (int q = 0; q < 4; ++q) {
        vec2 way = vec2(q % 2 == 0 ? -1.0 : 1.0, q < 2 ? -1.0 : 1.0);
        vec3 sum = vec3(0.0), squares = vec3(0.0);
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
            vec3 c = texture(u_tex, v_uv + way * vec2(x, y) * one * u_rcp).rgb;
            sum += c; squares += c * c;
        }
        sum /= 16.0;
        vec3 spread = abs(squares / 16.0 - sum * sum);
        float s = spread.r + spread.g + spread.b;
        if (s < calm) { calm = s; best = sum; }
    }
    o = vec4(best, 1.0);
}
)";

/* Glow: light from the bright parts of the world, spread out softly. Only what the game drew as part of its 3D world
 * takes part (u_mask), so menus and letters stay sharp. */
const char kBright[] = R"(
void main() {
    vec2 r = 0.25 / u_size;
    float m = 0.25 * (texture(u_mask, v_uv - r).r + texture(u_mask, v_uv + r).r + texture(u_mask, v_uv + vec2(r.x, -r.y)).r + texture(u_mask, v_uv + vec2(-r.x, r.y)).r);
    vec3 c = texture(u_tex, v_uv).rgb;
    float light = max(c.r, max(c.g, c.b));
    o = vec4(c * m * smoothstep(0.35, 0.95, light), 1.0);
}
)";
const char kSoft[] = R"(uniform vec2 u_way;
void main() {
    vec2 d = u_way * u_rcp;
    vec3 c = texture(u_tex, v_uv).rgb * 0.2270270;
    c += (texture(u_tex, v_uv + d * 1.3846154).rgb + texture(u_tex, v_uv - d * 1.3846154).rgb) * 0.3162162;
    c += (texture(u_tex, v_uv + d * 3.2307692).rgb + texture(u_tex, v_uv - d * 3.2307692).rgb) * 0.0702703;
    o = vec4(c, 1.0);
}
)";
const char kGlow[] = R"(
    float light = max(c.r, max(c.g, c.b));             /* what is bright already must not turn white */
    vec3 g = (1.0 - 0.8 * light * light) * clamp(texture(u_light, v_uv).rgb * u_glow * texture(u_mask, v_uv).r, 0.0, 1.0);
    c = 1.0 - (1.0 - c) * (1.0 - g);
)";

#include "bof3_light_shader.inc"
#include "bof3_ground_shader.inc"
const char kSunNeeds[] =
    "  input u_depth depth\n"
    "  input u_mask mask\n"
    "  input u_sunmap title:sun\n"
    "  input u_open title:open\n"
    "  uniform u_place0 0 0 0 0\n"
    "  uniform u_place1 0 0 0 0\n"
    "  uniform u_place2 0 0 0 0\n"
    "  uniform u_shade0 0 0 0 0\n"
    "  uniform u_shade1 0 0 0 0\n"
    "  uniform u_shade2 0 0 0 0\n"
    "  uniform u_sun 0 0 0 0\n"
    "  uniform u_who0 0 0 0 0\n"
    "  uniform u_who1 0 0 0 0\n"
    "  uniform u_who2 0 0 0 0\n"
    "  uniform u_who3 0 0 0 0\n"
    "  uniform u_who4 0 0 0 0\n"
    "  uniform u_who5 0 0 0 0\n"
    "  uniform u_who6 0 0 0 0\n"
    "  uniform u_who7 0 0 0 0\n";

struct Chain {
    std::string folder, text = "pfx 1\n", last = "source";
    void pass(const char *name, const char *shader, const std::string &more, bool file = true) {
        text += std::string("pass ") + name + "\n  shader " + name + ".glsl\n" + more;
        if (file) std::ofstream(folder + name + ".glsl", std::ios::binary) << shader;
        last = name;
    }
};
std::string input(const std::string &from) { return "  input u_tex " + from + "\n"; }
double percent(const char *id) { return std::atof(bof3_option_get(id)) / 100; }

}  // namespace

void bof3_screen_step() {
    static unsigned seen = ~0u;
    static std::string shown;

    /* The toolkit widens each surface by a hair. Its depth buffer keeps the wider edge behind what lies in front. */
    const bool gaps = !std::strcmp(bof3_option_get("screen.gaps"), "true") && gr_scale() >= 2;      /* at the console's own size bof3_seams.cpp is enough */
    if (gaps != (gl_renderer_get_pgxp_seam() != 0)) gl_renderer_set_pgxp_seam(gaps);
    static bool depth = false;
    if (const bool now = gaps || bof3_light_needed(); now != depth) { depth = now; gl_renderer_set_pgxp_depth(now); }

    if (seen == bof3_options_generation) return;
    seen = bof3_options_generation;

    Chain chain;
    chain.folder = std::string(bof3_folder()) + "screen/";
    const std::string colours = bof3_option_get("screen.colours"), look = bof3_option_get("screen.look");
    const bool calm = !std::strcmp(bof3_option_get("comfort.flashing"), "less");
    const double bright = percent("screen.brightness"), colour = percent("screen.colourfulness"), much = percent("screen.colours_strength"), glow = percent("screen.glow");
    const bool sun = bof3_light_on(), ground = bof3_ground_on();
    const std::string wish = std::to_string(sun) + std::to_string(ground) + std::to_string(calm) + colours + look + std::to_string(bright) + ' ' + std::to_string(colour) + ' ' + std::to_string(much) + ' ' + std::to_string(glow);
    if (wish == shown || (shown.empty() && !sun && !ground && !calm && colours == "none" && look == "none" && bright == 1 && colour == 1 && glow == 0)) return;
    shown = wish;

    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::u8path(chain.folder), ignored);
    if (ground) {
        std::string mine;                                 /* for trying things out: the text from a file */
        if (const char *from = std::getenv("BOF3_GROUND")) { std::ifstream file(from, std::ios::binary); mine.assign(std::istreambuf_iterator<char>(file), {}); }
        chain.pass("ground", mine.empty() ? kGround : mine.c_str(), input("source") + kSunNeeds);
    }
    if (sun) chain.pass("sunlight", kSun, input(chain.last) + kSunNeeds);
    const std::string from = chain.last;
    std::string finish, needs;                            /* one pass for all that looks at one dot at a time */
    if (calm) {
        chain.pass("smaller", kSmaller, input("source_down") + "  scale 0.125\n  generated reuse\n");
        chain.pass("cells", kSmaller, input("smaller") + "  scale 0.03125\n  generated reuse\n");
        chain.pass("flash", kFlash, input("cells") + "  input u_was history\n  scale 0.03125\n  format rgba16f\n  generated reuse\n");
        finish += kDarker;
        needs += "  input u_flash flash\n";
    }
    if (colours != "none" || bright != 1 || colour != 1) {
        const double kind = colours == "red" ? 1 : colours == "green" ? 2 : colours == "blue" ? 3
                          : colours == "see_red" ? -1 : colours == "see_green" ? -2 : colours == "see_blue" ? -3 : 0;
        char more[200];
        std::snprintf(more, sizeof more, "  uniform u_kind %.1f\n  uniform u_much %.3f\n  uniform u_colour %.3f\n  uniform u_bright %.3f\n", kind, much, colour, bright);
        finish += kColours;
        needs += more;
    }
    if (glow > 0) {
        char more[64];
        const std::string small = "  scale 0.125\n  format rgba16f\n  generated reuse\n";
        chain.pass("bright", kBright, input("source_down") + "  input u_mask mask\n" + small);
        const char *ways[] = {"1 0", "0 1", "2.8 0", "0 2.8"};
        for (int i = 0; i < 4; ++i) {
            const std::string name = "soft" + std::to_string(i + 1);
            chain.pass(name.c_str(), kSoft, input(chain.last) + small + "  uniform u_way " + ways[i] + "\n");
        }
        std::snprintf(more, sizeof more, "  uniform u_glow %.2f\n", glow);
        finish += kGlow;
        needs += std::string("  input u_light soft4\n  input u_mask mask\n") + more;
    }
    if (!finish.empty())
        chain.pass("finish", ("void main() {\n    vec3 c = texelFetch(u_tex, ivec2(gl_FragCoord.xy) - u_org, 0).rgb;\n" + finish +
                              "    o = vec4(c, 1.0);\n}\n").c_str(), input(from) + needs);
    if (look == "tube") chain.pass("tube", kTube, input(chain.last) + "  uniform u_curve 0.12\n  uniform u_slot 1.0\n");
    if (look == "monitor") chain.pass("tube", kTube, input(chain.last) + "  uniform u_curve 0.0\n  uniform u_slot 0.0\n");
    if (look == "handheld") chain.pass("handheld", kHandheld, input(chain.last));
    if (look == "painted") chain.pass("painted", kPainted, input(chain.last));
    if (chain.last == "source") {
        gl_renderer_set_post_shader("");
        return;
    }
    const std::string file = chain.folder + "picture.pfx";
    std::ofstream(std::filesystem::u8path(file), std::ios::binary) << chain.text;
    gl_renderer_set_post_shader(file.c_str());
}
