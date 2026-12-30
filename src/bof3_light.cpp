/* Light on the maps: a sun with real shadows.
 *
 * The toolkit's picture effects know how far away each dot of the picture is. With the game's camera that gives its place on
 * the map, and there the sun either reaches it or not. What the sun sees is a second picture, taken from the sun's side:
 * all pieces of the map (bof3_scene.cpp), once for each map, so walking costs nothing. Flat pictures of round things, trees
 * for example, turn to the sun in it.
 *
 * Characters are drawn by the game as plain rectangles without a distance. They get the distance of the place they stand on. */
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "bof3_light.h"
#include <cstdio>
#include "bof3_memory.h"
#include "bof3_options.h"
#include "bof3_scene.h"
#include "bof3_seams.h"
#include "bof3_smooth.h"
#include "bof3_where.h"
#include "gpu.h"
#include "gpu_render.h"
#include "host_overlay.h"
#include "mod_plugins.h"
#include "pgxp.h"
#include "psx_sdl.h"
#if defined(PSX_SDL3)
#include <SDL3/SDL_opengl.h>
#else
#include <SDL_opengl.h>
#endif

extern "C" void gl_renderer_set_pgxp_depth(int on);

namespace {

constexpr uint32_t kMap = us(0x80104000), kCamera = us(0x801492E8), kArea = us(0x80143F00), kFlags = us(0x80144E88), kSceneMode = us(0x8014933B), kWorldMap = us(0x80143F02), kBuffer = us(0x80143D44);

struct Corner { float x, y, up, u, v; };
constexpr int kOpen = 256;
struct Mesh {
    std::vector<Corner> corners;                       /* triangles */
    std::vector<uint8_t> atlas;                        /* where a picture is solid */
    std::vector<uint8_t> open;                         /* trees and open sky, kOpen by kOpen (open_air) */
    int side = 0;
    float to_sun[12] = {};                             /* a place on the map -> across, down and far in the sun's picture, 0 to 1 */
};
std::mutex s_lock;
Mesh s_mesh;
constexpr int kWho = 8;                                /* so many characters throw a shadow */
unsigned s_made = 0;                                   /* counts the meshes */

struct Vec { double x, y, z; };
double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec unit(Vec a) { const double l = std::sqrt(dot(a, a)); return {a.x / l, a.y / l, a.z / l}; }

/* Where the light goes: x and y as on the map, z up. */
Vec sun() {
    static const char *asked = std::getenv("BOF3_SUN");
    double turn = -30, low = 56;
    if (asked) std::sscanf(asked, "%lf,%lf", &turn, &low);
    turn *= 3.14159265 / 180; low *= 3.14159265 / 180;
    return {std::cos(turn) * std::cos(low), std::sin(turn) * std::cos(low), -std::sin(low)};
}

/* Places under the open sky by day. Everywhere else, in caves, houses, factories and at night, there is no sun. */
constexpr uint8_t kOutside[] = {
    0, 3, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20, 23, 29, 33, 35, 36, 37, 38, 42, 43, 45, 46, 47, 48, 49, 50, 51, 54, 55, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66,
    67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 82, 87, 88, 91, 92, 93, 94, 95, 96, 97, 99, 100, 101, 104, 105, 110, 113, 114, 115, 116, 121, 122, 123, 124, 125, 126, 127, 128, 130,
    131, 132, 133, 134, 138, 139, 143, 144, 145, 146, 150, 151, 152, 155, 156, 172, 187, 191, 193, 195, 196};

/* Two bytes for every cell. First: how close together the trees stand; where there are many, a roof of leaves above the
 * picture throws its shade. Second: 255 under the open sky. The rooms of a town lie on the map of the town, apart from its
 * ground: a part that is much smaller than the largest is a room. */
std::vector<uint8_t> open_air(const Bof3Scene &scene, int w, int h) {
    std::vector<uint8_t> out((size_t)kOpen * kOpen * 2, 0);
    const uint32_t area = psx_mod_read_half(kArea);
    if (!bof3_open_air(area)) return out;
    std::vector<int> part((size_t)kOpen * kOpen, 0), size{0};
    for (const Bof3Piece &p : scene.pieces) part[(size_t)p.y * kOpen + p.x] = -1;
    for (int start = 0; start < kOpen * h; ++start) {
        if (part[(size_t)start] != -1) continue;
        const int number = (int)size.size();
        std::vector<int> next{start};
        part[(size_t)start] = number;
        size.push_back(0);
        while (!next.empty()) {
            const int x = next.back() % kOpen, y = next.back() / kOpen;
            next.pop_back();
            ++size.back();
            for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); ++v) for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); ++u)
                if (int &c = part[(size_t)v * kOpen + u]; c == -1) { c = number; next.push_back(v * kOpen + u); }
        }
    }
    const int large = *std::max_element(size.begin(), size.end());
    std::vector<float> trees((size_t)kOpen * kOpen, 0.0f);
    constexpr int kReach = 13;
    float by[2 * kReach + 1], all = 0;
    for (int i = -kReach; i <= kReach; ++i) all += by[i + kReach] = std::exp(-i * i / 56.0f);
    if (!(psx_mod_read_byte(kWorldMap) & 1))
        for (const Bof3Piece &p : scene.pieces)
            if (p.plant) for (int v = std::max(-kReach, -(int)p.y); v <= std::min(kReach, kOpen - 1 - p.y); ++v) for (int u = std::max(-kReach, -(int)p.x); u <= std::min(kReach, kOpen - 1 - p.x); ++u)
                trees[(size_t)(p.y + v) * kOpen + (size_t)(p.x + u)] += by[v + kReach] * by[u + kReach] / (all * all);
    for (size_t i = 0; i < part.size(); ++i) {
        const float t = std::clamp((trees[i] - 0.015f) / 0.040f, 0.0f, 1.0f);
        out[2 * i] = (uint8_t)std::lround(255 * t * t * (3 - 2 * t));
        if (size[(size_t)part[i]] * 3 < large) continue;
        const int x = (int)i % kOpen, y = (int)i / kOpen;       /* and a cell around it: corners stand out */
        for (int v = std::max(0, y - 1); v <= std::min(kOpen - 1, y + 1); ++v) for (int u = std::max(0, x - 1); u <= std::min(kOpen - 1, x + 1); ++u) out[2 * ((size_t)v * kOpen + (size_t)u) + 1] = 255;
    }
    return out;
}

Mesh make() {
    Bof3Scene scene;
    const int w = psx_mod_read_byte(kMap), h = psx_mod_read_byte(kMap + 1);
    for (int y = 1; y < h - 1; ++y) for (int x = 1; x < w - 1; ++x) bof3_scene_take(scene, x, y);
    Mesh m;
    /* all pictures side by side on one sheet, the tall ones first */
    struct Spot { int x, y; };
    std::vector<Spot> spot(scene.textures.size());
    std::vector<size_t> order(scene.textures.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return scene.textures[a].h > scene.textures[b].h; });
    for (m.side = 512; m.side <= 4096; m.side *= 2) {
        int x = 0, y = 0, row = 0;
        bool fits = true;
        for (size_t i : order) {
            const Bof3Texture &t = scene.textures[i];
            if (x + t.w > m.side) { x = 0; y += row; row = 0; }
            if (y + t.h > m.side) { fits = false; break; }
            spot[i] = {x, y};
            x += t.w; row = std::max(row, (int)t.h);
        }
        if (fits) break;
    }
    if (m.side > 4096) return {};
    m.atlas.assign((size_t)m.side * m.side, 0);
    for (size_t i = 0; i < spot.size(); ++i)
        for (int y = 0; y < scene.textures[i].h; ++y) for (int x = 0; x < scene.textures[i].w; ++x)
            m.atlas[(size_t)(spot[i].y + y) * m.side + spot[i].x + x] = scene.textures[i].px[(size_t)y * scene.textures[i].w + x] ? 255 : 0;

    const Vec f = unit(sun()), right = unit(cross(f, {0, 0, 1})), down = cross(f, right);
    const double across = std::hypot(right.x, right.y);
    for (const Bof3Piece &p : scene.pieces) {
        if (p.look & 1) continue;                      /* see-through: painted shadows, light and glass throw none */
        const Bof3Texture &t = scene.textures[p.texture];
        Corner c[4];
        for (int i = 0; i < 4; ++i)
            c[i] = {(float)p.at[i][0], (float)p.at[i][1], (float)p.at[i][2], (float)(spot[p.texture].x + (i & 1) * t.w) / m.side, (float)(spot[p.texture].y + (i >> 1) * t.h) / m.side};
        const float rx = (float)(right.x / across), ry = (float)(right.y / across);
        if (p.plant && c[2].x == c[3].x && c[2].y == c[3].y) {         /* half a picture, from the middle outwards */
            const float ox = c[0].x - c[2].x, oy = c[0].y - c[2].y, wide = std::hypot(ox, oy) * (ox * rx + oy * ry < 0 ? -1 : 1);
            for (int i = 0; i < 2; ++i) { c[i].x = c[2].x + wide * rx; c[i].y = c[2].y + wide * ry; }
        } else if (p.plant) {
            const float mx = (c[2].x + c[3].x) / 2, my = (c[2].y + c[3].y) / 2, half = std::hypot(c[1].x - c[0].x, c[1].y - c[0].y) / 2;
            for (int i = 0; i < 4; ++i) { const float s = i & 1 ? half : -half; c[i].x = mx + s * rx; c[i].y = my + s * ry; }
        }
        for (int i : {0, 1, 2, 1, 3, 2}) m.corners.push_back(c[i]);
    }
    m.open = open_air(scene, w, h);
    if (std::getenv("BOF3_LIGHT_LOG")) { int n = 0; for (const auto &p : scene.pieces) n += p.plant; std::printf("light: %zu pieces, %d plants, %zu textures, side %d\n", scene.pieces.size(), n, scene.textures.size(), m.side); std::fflush(stdout);
        if (FILE *f = std::fopen("light_atlas.pgm", "wb")) { std::fprintf(f, "P5 %d %d 255\n", m.side, m.side); std::fwrite(m.atlas.data(), 1, m.atlas.size(), f); std::fclose(f); }
        if (FILE *f = std::fopen("light_mesh.txt", "w")) { for (const Corner &c : m.corners) std::fprintf(f, "%g %g %g %g %g\n", c.x, c.y, c.up, c.u, c.v); std::fclose(f); }
        if (FILE *f = std::fopen("light_pieces.txt", "w")) { for (const auto &p : scene.pieces) std::fprintf(f, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", p.at[0][0], p.at[0][1], p.at[0][2], p.at[1][0], p.at[1][1], p.at[1][2], p.at[2][0], p.at[2][1], p.at[2][2], p.at[3][0], p.at[3][1], p.at[3][2], p.plant, p.look, p.texture); std::fclose(f); }
    }
    if (m.corners.empty()) return {};
    double low[3] = {1e9, 1e9, 1e9}, high[3] = {-1e9, -1e9, -1e9};
    const Vec axes[3] = {right, down, f};
    for (const Corner &c : m.corners)
        for (int i = 0; i < 3; ++i) { const double v = dot(axes[i], {c.x, c.y, c.up}); low[i] = std::min(low[i], v); high[i] = std::max(high[i], v); }
    for (int i = 0; i < 3; ++i) {
        const double by = 1 / (high[i] - low[i] + 64), from = low[i] - 32;
        m.to_sun[4 * i] = (float)(axes[i].x * by); m.to_sun[4 * i + 1] = (float)(axes[i].y * by); m.to_sun[4 * i + 2] = (float)(axes[i].z * by); m.to_sun[4 * i + 3] = (float)(-from * by);
    }
    return m;
}

#ifndef __ANDROID__                                    /* the option is not on phones */
/* ---- the sun's picture, on the thread that shows the frames ---- */
#define GL_FUNCTIONS(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLBUFFERDATAPROC, glBufferData) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLUNIFORM4FVPROC, glUniform4fv) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) X(PFNGLDRAWBUFFERSPROC, glDrawBuffers)
#define DECLARE(type, name) type p_##name = nullptr;
GL_FUNCTIONS(DECLARE)

struct Gl { GLuint program = 0, vao = 0, buffer = 0, frame = 0, depth = 0, atlas = 0, open = 0; GLint to_sun = -1; unsigned drawn = 0, context = 0; bool failed = false; int side = 4096; } s_gl;

void prepare() {
    bool ok = true;
#define LOAD(type, name) p_##name = (type)SDL_GL_GetProcAddress(#name); ok = ok && p_##name;
    GL_FUNCTIONS(LOAD)
    if (!ok) { s_gl.failed = true; return; }
    const char *vertex = "#version 330 core\nlayout(location=0) in vec3 p; layout(location=1) in vec2 t; out vec2 uv; uniform vec4 s[3];\n"
                         "void main(){vec4 w=vec4(p,1.0);uv=t;gl_Position=vec4(vec3(dot(s[0],w),dot(s[1],w),dot(s[2],w))*2.0-1.0,1.0);}";
    const char *fragment = "#version 330 core\nin vec2 uv; uniform sampler2D a; void main(){if(texture(a,uv).r<0.5)discard;}";
    s_gl.program = p_glCreateProgram();
    for (int i = 0; i < 2; ++i) {
        const GLuint s = p_glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        p_glShaderSource(s, 1, i ? &fragment : &vertex, nullptr); p_glCompileShader(s); p_glAttachShader(s_gl.program, s);
    }
    p_glLinkProgram(s_gl.program);
    s_gl.to_sun = p_glGetUniformLocation(s_gl.program, "s");
    p_glGenVertexArrays(1, &s_gl.vao); p_glGenBuffers(1, &s_gl.buffer); p_glGenFramebuffers(1, &s_gl.frame);
    glGenTextures(1, &s_gl.depth); glGenTextures(1, &s_gl.atlas); glGenTextures(1, &s_gl.open);
}

void draw_sun(const Mesh &m) {
    glBindTexture(GL_TEXTURE_2D, s_gl.atlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0); p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, m.side, m.side, 0, GL_RED, GL_UNSIGNED_BYTE, m.atlas.data());
    glBindTexture(GL_TEXTURE_2D, s_gl.open);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, kOpen, kOpen, 0, GL_RG, GL_UNSIGNED_BYTE, m.open.data());
    for (const GLenum way : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, way, GL_LINEAR);
    for (const GLenum way : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, way, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, s_gl.atlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glBindVertexArray(s_gl.vao); p_glBindBuffer(GL_ARRAY_BUFFER, s_gl.buffer);
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(m.corners.size() * sizeof(Corner)), m.corners.data(), GL_STATIC_DRAW);
    p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Corner), nullptr); p_glEnableVertexAttribArray(0);
    p_glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Corner), (void *)12); p_glEnableVertexAttribArray(1);
    if (!s_gl.drawn) {
        glBindTexture(GL_TEXTURE_2D, s_gl.depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, s_gl.side, s_gl.side, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, s_gl.atlas);
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER, s_gl.frame);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, s_gl.depth, 0);
    const GLenum none = GL_NONE;
    p_glDrawBuffers(1, &none);
    glViewport(0, 0, s_gl.side, s_gl.side);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL); glClearDepth(1); glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 4.0f);
    p_glUseProgram(s_gl.program);
    p_glUniform4fv(s_gl.to_sun, 3, m.to_sun);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)m.corners.size());
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (std::getenv("BOF3_LIGHT_LOG")) {
        std::vector<float> d((size_t)s_gl.side * s_gl.side);
        glReadPixels(0, 0, s_gl.side, s_gl.side, GL_DEPTH_COMPONENT, GL_FLOAT, d.data());
        if (FILE *f = std::fopen("light_depth.raw", "wb")) { std::fwrite(d.data(), 4, d.size(), f); std::fclose(f); }
        std::printf("light drawn: error %x, corners %zu, framebuffer ok\n", glGetError(), m.corners.size());
    }
}

unsigned sun_picture(const char *name, int, int, void *) {
    const bool open = !std::strcmp(name, "open");
    if ((!open && std::strcmp(name, "sun")) || s_gl.failed) return 0;
    if (const unsigned now = psx_host_gl_context_number(); now != s_gl.context) { s_gl = {}; s_gl.context = now; }
    std::lock_guard<std::mutex> hold(s_lock);
    if (s_mesh.corners.empty()) return 0;
    if (!s_gl.program) prepare();
    if (s_gl.failed) return 0;
    if (s_gl.drawn != s_made) {
        p_glActiveTexture(GL_TEXTURE0);
        for (const GLenum cap : {GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST}) glDisable(cap);
        draw_sun(s_mesh);
        s_gl.drawn = s_made;
    }
    return open ? s_gl.open : s_gl.depth;
}
#else
unsigned sun_picture(const char *, int, int, void *) { return 0; }
#endif

/* ---- the camera of this picture ---- */
void tell_camera() {
    double m[3][3], t[3];
    for (int i = 0; i < 9; ++i) m[i / 3][i % 3] = (int16_t)psx_mod_read_half(kCamera + 2u * (uint32_t)i) / 4096.0;
    for (int i = 0; i < 3; ++i) t[i] = (int32_t)psx_mod_read_word(kCamera + 20 + 4u * (uint32_t)i);
    const Vec a{m[0][0], m[0][1], m[0][2]}, b{m[1][0], m[1][1], m[1][2]}, c{m[2][0], m[2][1], m[2][2]};
    const double d = dot(a, cross(b, c));
    if (std::abs(d) < 1e-6) return;
    const Vec x = cross(b, c), y = cross(c, a), z = cross(a, b);        /* the columns of the inverse, times d */
    const double rows[3][3] = {{x.x / d, y.x / d, z.x / d}, {x.y / d, y.y / d, z.y / d}, {x.z / d, y.z / d, z.z / d}};
    const double middle[3] = {0x4000, 0x4000, 0}, sign[3] = {1, 1, -1};
    const char *names[3] = {"u_place0", "u_place1", "u_place2"};
    for (int i = 0; i < 3; ++i)
        psx_host_set_picture_uniform(names[i], (float)(sign[i] * rows[i][0]), (float)(sign[i] * rows[i][1]), (float)(sign[i] * rows[i][2]),
                                  (float)(sign[i] * (middle[i] - rows[i][0] * t[0] - rows[i][1] * t[1] - rows[i][2] * t[2])));
}

/* ---- characters, plants and other flat pictures that stand on the map ---- */
struct Sprite { uint32_t at; Bof3Foot foot; bool actor; double rest_x, rest_y; Bof3Move move; bool boxed; Bof3Box box; uint64_t name; bool plant; Bof3Middle middle; };
std::vector<Sprite> s_sprites;
std::vector<uint32_t> s_there;                         /* the characters in this picture */
/* Each keeps its number from one picture to the next: the pictures in between take the middle of number 3 and number 3. */
struct Slot { uint32_t who; bool fresh; };
Slot s_slot[kWho];
std::unordered_map<uint32_t, double> s_below;          /* how far these characters reach below their feet on the screen: big ones do */
bool s_shades = false;                                 /* the sun throws the shadows on this map */
struct { double down[3], away[3], move_down, move_far, middle, width; } s_eye;       /* the camera's rows for down and far, and the GTE's centre and H */

uint32_t half(uint32_t at) { return psx_mod_read_half(at); }
int whole(uint32_t at) { return (int16_t)psx_mod_read_half(at); }
int32_t fixed(double v) { return (int32_t)std::lround(v * 65536); }
/* the whole dot has to be the one the exact place lies in, or the toolkit takes neither */
uint32_t dot_of(int32_t x16, int32_t y16) { return (uint32_t)(uint16_t)(x16 >> 16) | (uint32_t)(y16 >> 16) << 16; }

/* How far away the picture is at this height of the screen. It is upright: higher up is nearer to a camera that looks down. */
uint16_t depth_at(const Bof3Foot &foot, double y) {
    const double up = -s_eye.down[2], back = -s_eye.away[2], at = (y - s_eye.middle) / s_eye.width, start = (foot.y - s_eye.middle) / s_eye.width;
    const double high = (start - at) * foot.depth / (-up + at * back);
    return (uint16_t)std::lround(std::clamp(foot.depth + back * high - 20, 1.0, 65535.0));
}

/* A picture that stands upright and reaches down below the place it stands on, like the tongue and the roots of a Man Trap, would sink
 * into the ground there. So a character is bent: from its feet down it lies just above the ground. All its pieces are cut at the
 * bend, so that they agree about the distance and cover each other in the game's order. The light knows the same bend: stands in
 * bof3_light_shader.inc. */
struct Bend { double low, slope, up_start, up_slope, line; };       /* 1 / distance is a straight line over the screen: low + slope * y; upright: up_start + up_slope * y; they meet at line */
Bend bend_of(const Bof3Foot &foot) {
    const double up = -s_eye.down[2], back = -s_eye.away[2], start = (foot.y - s_eye.middle) / s_eye.width;
    const auto one_over = [&](double y, double &upright, double &bent) {
        const double at = (y - s_eye.middle) / s_eye.width, below = (start - at) * foot.depth;
        upright = 1 / std::max(1.0, foot.depth + back * below / (-up + at * back));
        const double ground = 1 / std::max(1.0, foot.depth + up * below / (back + at * up));
        bent = upright + 1.3 * (ground - upright) + 80 / (foot.depth * foot.depth);
    };
    double u0, b0, u1, b1;
    one_over(foot.y, u0, b0);
    one_over(foot.y + 16, u1, b1);
    Bend b{b0 - (b1 - b0) / 16 * foot.y, (b1 - b0) / 16, u0 - (u1 - u0) / 16 * foot.y, (u1 - u0) / 16, 1e9};
    if (b.slope > b.up_slope) b.line = (b.up_start - b.low) / (b.slope - b.up_slope);
    return b;
}
uint16_t bent_depth(const Bend &b, double y) {
    const double one = y > b.line ? b.low + b.slope * y : b.up_start + b.up_slope * y;
    return (uint16_t)std::lround(std::clamp(1 / std::max(one, 1e-6) - 20, 1.0, 65535.0));
}

/* The game draws a black circle under everybody, as part of the picture: colour 31 of the palette, and always the same one. Where the
 * sun throws the shadow, it is left out: this bit in the page of a packet, if the toolkit can do that, else 0. */
uint32_t s_no_circle = 0;
void leave_out_circles(bool on) {
#ifdef PSX_MOD_PALETTE_LEAVE_OUT_PAGE
    static bool was = false;
    if (on == was) return;
    was = on;
    s_no_circle = psx_mod_set_palette_leave_out(on ? 31 : -1) && on ? PSX_MOD_PALETTE_LEAVE_OUT_PAGE : 0;
#else
    (void)on;
#endif
}
bool has_circle(uint32_t clut, uint32_t page) {
    const uint16_t *vram = gpu_get_vram();
    const uint32_t x = (clut & 63) * 16 + 31, y = clut >> 6 & 511;
    return vram && (page >> 7 & 3) == 1 && x < 1024 && (vram[y * 1024 + x] & 0x7FFF) == 0x0842;
}
/* Under the open sky of this map: its rooms have no sun (open_air). */
bool in_sun(uint32_t who) {
    const auto cell = [&](uint32_t at) { return (uint32_t)std::clamp((int32_t)psx_mod_read_word(who + at) / 65536, 0, kOpen - 1); };
    const size_t at = 2 * ((size_t)cell(0x38) * kOpen + cell(0x34)) + 1;
    return at < s_mesh.open.size() && s_mesh.open[at] > 127;
}

/* The game marks many pictures as see-through that have no see-through colour at all: a jar, for example. Drawn as such they leave no
 * distance behind, and get the light and the shadow of what is behind them. Without the mark they look the same, and have one. */
struct Texels { uint32_t clut, page, u0, v0, u1, v1; bool operator==(const Texels &) const = default; };
bool look_through(const Texels &t) {
    const uint32_t depth = t.page >> 7 & 3, x = (t.clut & 63) * 16, y = t.clut >> 6 & 511, px = (t.page & 15) * 64, py = (t.page >> 4 & 1) * 256;
    const uint16_t *vram = gpu_get_vram();
    if (depth > 1 || !vram) return true;
    for (uint32_t v = t.v0; v <= std::min(t.v1, 255u); ++v)
        for (uint32_t u = t.u0; u <= std::min(t.u1, 255u); ++u) {
            const uint32_t from = px + (depth ? u >> 1 : u >> 2);
            if (from > 1023) return true;
            const uint32_t word = vram[(py + v) * 1024 + from], i = depth ? word >> 8 * (u & 1) & 255 : word >> 4 * (u & 3) & 15;
            if (x + i > 1023 || vram[y * 1024 + x + i] & 0x8000) return true;
        }
    return false;
}
/* The rows of a picture in stretches that have the same solid part. */
struct Strip { int top, low, from, to; };
std::vector<Strip> solid_strips(const Texels &t) {
    std::vector<Strip> out;
    for (int v = (int)t.v0; v < (int)t.v1; ++v) {
        int from = (int)t.u0, to = from;
        for (int u = from, start = from; u <= (int)t.u1; ++u) {
            if (u < (int)t.u1 && !look_through({t.clut, t.page, (uint32_t)u, (uint32_t)v, (uint32_t)u, (uint32_t)v})) continue;
            if (u - start > to - from) { from = start; to = u; }
            start = u + 1;
        }
        if (!out.empty() && out.back().from == from && out.back().to == to) out.back().low = v + 1;
        else out.push_back({v, v + 1, from, to});
    }
    return out;
}
/* Going through all dots of all trees in every picture takes time, and the answer stays the same: it is asked again every half second. */
struct Known { uint32_t picture; bool through; std::vector<Strip> strips; };
struct TexelsHash { size_t operator()(const Texels &t) const { return (((size_t)t.page << 16 ^ t.clut) * 0x9E3779B1u) ^ (t.u0 | t.v0 << 8 | t.u1 << 16 | t.v1 << 24) * 0x85EBCA6Bu; } };
std::unordered_map<Texels, Known, TexelsHash> s_known[2];              /* whether see-through; the strips */
uint32_t s_pictures = 0;
const Known &known_of(const Texels &t, bool strips) {
    auto &all = s_known[strips];
    if (all.size() > 2000) all.clear();
    const auto [it, made] = all.try_emplace(t);
    if (made || s_pictures - it->second.picture > 15) {
        it->second.picture = s_pictures - (made ? (t.u0 + t.v0 + t.clut) & 7 : 0);           /* not all in the same picture */
        if (strips) it->second.strips = solid_strips(t); else it->second.through = look_through(t);
    }
    return it->second;
}

struct Packets {                                       /* room for pieces of our own, behind those of bof3_picture.cpp */
    static constexpr uint32_t kSize = 40, kMost = 400, kRoom = 6000;
    uint32_t next = bof3_packet_memory() + ((psx_mod_read_byte(kBuffer) & 1u) + 1) * kSize * kRoom - kSize * kMost, end = next + kSize * kMost;
    uint32_t take() { const uint32_t at = next; next += kSize; return at; }
    bool holds(uint32_t count) const { return next + count * kSize <= end; }
};

/* With "Straight textures" a corner's place in the texture counts exactly. Of a mirrored picture the game names the dot
 * before the first one: without this all would sit one dot off, and the dot beside the picture would show. */
void straighten(uint32_t packet) {
    uint32_t uv[4];
    int x[4], y[4];
    for (uint32_t i = 0; i < 4; ++i) { uv[i] = psx_mod_read_word(packet + 12 + 8 * i); x[i] = whole(packet + 8 + 8 * i); y[i] = whole(packet + 10 + 8 * i); }
    const auto u = [&](int i) { return (int)(uv[i] & 255); };
    const auto v = [&](int i) { return (int)(uv[i] >> 8 & 255); };
    /* Which way an edge goes is told by its long side. A tree is stored lying down: its first edge is the height of the tree, and
     * whether that leans a dot to the left or to the right says nothing. Asked there, half a tree hopped by a dot of its texture. */
    const auto way = [&](int i) { const int dx = x[i] - x[0], dy = y[i] - y[0]; return std::abs(dx) >= std::abs(dy) ? dx : dy; };
    const bool across = u(0) == u(2) && u(1) == u(3) && way(1) * (u(1) - u(0)) < 0, down = v(0) == v(1) && v(2) == v(3) && way(2) * (v(2) - v(0)) < 0;
    const bool fits = !(across && std::max(u(0), u(1)) == 255) && !(down && std::max(v(0), v(2)) == 255);
    if (fits && (across || down)) for (uint32_t i = 0; i < 4; ++i) psx_mod_write_word(packet + 12 + 8 * i, uv[i] + (across ? 1 : 0) + (down ? 256 : 0));
}

/* A picture with four corners that has none see-through loses the mark. */
void make_solid(uint32_t packet) {
    const uint32_t word = psx_mod_read_word(packet + 4);
    if (!(word >> 25 & 1)) return;
    Texels t{half(packet + 14), half(packet + 22), 255, 255, 0, 0};
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t uv = half(packet + 12 + 8 * i), u = uv & 255, v = uv >> 8;
        t.u0 = std::min(t.u0, u); t.u1 = std::max(t.u1, u); t.v0 = std::min(t.v0, v); t.v1 = std::max(t.v1, v);
    }
    /* the far edge names the dot after the last one */
    if (t.u1 > t.u0 && t.u1 < 255) --t.u1;
    if (t.v1 > t.v0 && t.v1 < 255) --t.v1;
    if (!known_of(t, false).through) psx_mod_write_word(packet + 4, word & ~0x02000000u);
}

/* A jar and the like: the game rounds each of its edges by itself. light: with distances, else only the exact place. */
void place_box(const Sprite &s, Packets &room, bool light) {
    const auto put = [&](uint32_t to, const Bof3Box &b) {
        for (uint32_t i = 0; i < 4; ++i) {
            const double x = i & 1 ? b.right : b.left, y = i >> 1 ? b.low : b.top;
            bof3_seams_corner(to + 8 + 8 * i, dot_of(fixed(x), fixed(y)), fixed(x), fixed(y), light ? depth_at(s.foot, y) : 0);
        }
    };
    put(s.at, s.box);
    const uint32_t word = psx_mod_read_word(s.at + 4), tag = psx_mod_read_word(s.at);
    if (!light || !(word >> 25 & 1)) return;
    /* It has its shadow on the ground in the same picture, and that one is see-through. So all of it is drawn as such, without a
     * distance. What is solid in it comes once more on top, in pieces that have one. */
    uint32_t uv[4];
    for (uint32_t i = 0; i < 4; ++i) uv[i] = psx_mod_read_word(s.at + 12 + 8 * i);
    const int left = uv[0] & 255, right = uv[1] & 255, top = uv[0] >> 8 & 255, low = uv[2] >> 8 & 255;
    if (top != (int)(uv[1] >> 8 & 255) || low != (int)(uv[3] >> 8 & 255) || left != (int)(uv[2] & 255) || right != (int)(uv[3] & 255) || low <= top || left == right) return;
    const auto x_at = [&](int u) { return s.box.left + (s.box.right - s.box.left) * (u - left) / (right - left); };
    const auto y_at = [&](int v) { return s.box.top + (s.box.low - s.box.top) * (v - top) / (low - top); };
    uint32_t after = s.at, number = 0;
    for (const Strip &p : known_of({uv[0] >> 16, uv[1] >> 16, (uint32_t)std::min(left, right), (uint32_t)top, (uint32_t)std::max(left, right), (uint32_t)low}, true).strips) {
        if (p.to - p.from < 2 || !room.holds(1)) continue;
        const uint32_t to = room.take();
        psx_mod_write_word(to, 9u << 24 | (tag & 0xFFFFFF));
        psx_mod_write_word(to + 4, word & ~0x02000000u);
        const int a = left < right ? p.from : p.to, b = left < right ? p.to : p.from;
        for (uint32_t i = 0; i < 4; ++i) psx_mod_write_word(to + 12 + 8 * i, (uv[i] & 0xFFFF0000u) | (uint32_t)(i >> 1 ? p.low : p.top) << 8 | (uint32_t)(i & 1 ? b : a));
        put(to, {x_at(a), y_at(p.top), x_at(b), y_at(p.low)});
        psx_mod_draw_owner_range(to, to + Packets::kSize, s.name | (uint64_t)number++ << 44, 0);
        psx_mod_write_word(after, 9u << 24 | (to & 0xFFFFFF));
        after = to;
    }
}

/* A piece of a character that the game stretches has four corners: cut at the bend as well. */
void place_stretched(const Sprite &s, Packets &room, const Bend &bend, int line, bool light) {
    const uint32_t tag = psx_mod_read_word(s.at);
    const auto corner = [&](uint32_t at, int x, int y) {
        const int32_t x16 = fixed(x + s.rest_x), y16 = fixed(y + s.rest_y);
        bof3_seams_corner(at, dot_of(x16, y16), x16, y16, light ? bent_depth(bend, y16 / 65536.0) : 0);
    };
    int x[4], y[4];
    uint32_t uv[4];
    for (uint32_t i = 0; i < 4; ++i) { x[i] = whole(s.at + 8 + 8 * i); y[i] = whole(s.at + 10 + 8 * i); uv[i] = psx_mod_read_word(s.at + 12 + 8 * i); }
    const uint32_t top = uv[0] >> 8 & 255, low = uv[2] >> 8 & 255;
    if (light && room.holds(1) && x[0] == x[2] && x[1] == x[3] && y[0] == y[1] && y[2] == y[3] && (uv[1] >> 8 & 255) == top && (uv[3] >> 8 & 255) == low && y[0] < line && y[2] > line) {
        const uint32_t at_v = (uint32_t)((int)top + (int)std::lround((double)((int)low - (int)top) * (line - y[0]) / (y[2] - y[0]))), to = room.take();
        for (uint32_t i = 0; i < 4; ++i) {
            psx_mod_write_word(to + 12 + 8 * i, i < 2 ? (uv[i] & 0xFFFF00FFu) | at_v << 8 : uv[i]);
            corner(to + 8 + 8 * i, x[i], i < 2 ? line : y[2]);
        }
        for (uint32_t i = 2; i < 4; ++i) { psx_mod_write_word(s.at + 12 + 8 * i, (uv[i] & 0xFFFF00FFu) | at_v << 8); y[i] = line; }
        psx_mod_write_word(to, tag);
        psx_mod_write_word(to + 4, psx_mod_read_word(s.at + 4));
        psx_mod_write_word(s.at, 9u << 24 | (to & 0xFFFFFF));
        bof3_smooth_moved(to, to + Packets::kSize, s.move);
    }
    for (uint32_t i = 0; i < 4; ++i) corner(s.at + 8 + 8 * i, x[i], y[i]);
}

/* A rectangle has no corners to give a distance or an exact place: the same as four corners, in its place in the list. */
void place_rectangle(const Sprite &s, Packets &room, const Bend &bend, int line, bool light) {
    const uint32_t tag = psx_mod_read_word(s.at), word = psx_mod_read_word(s.at + 4), uv = psx_mod_read_word(s.at + 12), u = uv & 255, v = uv >> 8 & 255;
    const int x = whole(s.at + 8), y = whole(s.at + 10), w = (int)half(s.at + 16), h = (int)half(s.at + 18);
    uint32_t page = 0;                                 /* the change of mode is the packet that was made just before it */
    for (uint32_t back = 8; back <= 12 && !page; back += 4) { const uint32_t e = psx_mod_read_word(s.at - back + 4); if (e >> 24 == 0xE1) page = e; }
    if (!page || w <= 0 || h <= 0 || u + (uint32_t)w > 256 || v + (uint32_t)h > 256) return;
    /* A place in the texture goes up to 255. A piece that ends at the very edge gives its last column or row to a strip of its own,
     * which shows only that one dot. Left as a rectangle it would have no distance, and other light than the rest of the body. */
    const bool edge_x = u + (uint32_t)w > 255, edge_y = v + (uint32_t)h > 255;
    const bool cut = light && s.actor && line > y && line < y + h && !(edge_y && line == y + h - 1);
    const uint32_t across = edge_x ? 2u : 1u, count = across * (1u + edge_y + cut), first = room.next;
    if (!room.holds(count)) return;
    uint32_t colour = 0x2C000000u | (word & 0x03FFFFFF);
    if (light && (colour >> 25 & 1) && !known_of({uv >> 16, page & 0x9FF, u, v, u + (uint32_t)w - 1, v + (uint32_t)h - 1}, false).through) colour &= ~0x02000000u;
    if ((colour & 0xFFFFFF) == 0x808080) colour |= 0x01000000u;        /* as it is in the texture: the chip dithers a piece with corners otherwise, but never a rectangle */
    const uint32_t circle = light && s.actor && s_shades && has_circle(uv >> 16, page) && in_sun((uint32_t)s.name) ? s_no_circle : 0;
    int rows[4] = {0, h, h, h}, n = 1;
    if (cut) rows[n++] = line - y;
    if (edge_y) rows[n++] = h - 1;
    if (n == 3 && rows[1] > rows[2]) std::swap(rows[1], rows[2]);
    rows[n] = h;
    for (uint32_t part = 0; part < count; ++part) {
        const uint32_t row = part / across, to = room.take();
        const bool last_x = part % across == 1, last_y = edge_y && rows[row] == h - 1;
        const int left = last_x ? w - 1 : 0, right = edge_x && !last_x ? w - 1 : w;
        psx_mod_write_word(to, 9u << 24 | (part + 1 < count ? room.next & 0xFFFFFF : tag & 0xFFFFFF));
        psx_mod_write_word(to + 4, colour);
        for (uint32_t i = 0; i < 4; ++i) {
            const int cx = i & 1 ? right : left, cy = rows[row + (i >> 1)];
            const uint32_t cu = last_x ? 255 : u + (uint32_t)cx, cv = last_y ? 255 : v + (uint32_t)cy;
            const int32_t x16 = fixed(x + cx + s.rest_x), y16 = fixed(y + cy + s.rest_y);
            bof3_seams_corner(to + 8 + 8 * i, dot_of(x16, y16), x16, y16, !light ? 0 : s.actor ? bent_depth(bend, y16 / 65536.0) : depth_at(s.foot, y16 / 65536.0));
            psx_mod_write_word(to + 12 + 8 * i, cu | cv << 8 | (i == 0 ? uv & 0xFFFF0000u : i == 1 ? ((page & 0x9FF) | circle) << 16 : 0));
        }
    }
    /* The pictures in between know pieces by their place in the memory: the new ones move as the old one would have. */
    if (s.actor) bof3_smooth_moved(first, room.next, s.move);
    psx_mod_write_word(s.at, first & 0xFFFFFF);
}

/* A corner of a plant, a sign and such as it is drawn: the exact place where it has one. */
struct PlantCorner { int32_t x16, y16; uint16_t z; };
PlantCorner plant_corner(const Sprite &s, uint32_t i, uint32_t word) {
    const uint32_t at = s.at + 8 + 8 * i;
    PlantCorner c{(int16_t)word * 65536, (int16_t)(word >> 16) * 65536, 0};
    if (s.plant && i > 1) {
        /* The middle, which all pictures of a plant share. The game copies it from one place to the other, and its exact place is lost on
         * the way: on whole dots, while the outer corners glide, the plant would change its shape with every step. */
        const Bof3Place &p = i & 1 ? s.middle.foot : s.middle.top;
        if (p.depth >= 1 && std::abs(p.x - 0.5 - (int16_t)word) < 1.6 && std::abs(p.y - 0.5 - (int16_t)(word >> 16)) < 1.6) return {fixed(p.x), fixed(p.y), (uint16_t)std::min(p.depth, 65535.0)};
        return c;
    }
    PGXPNativeWord known;
    if (pgxp_native_capture_words(&at, &word, &known, 1) && known.word.valid && (known.word.flags & PGXP_F_VXY) == PGXP_F_VXY)
        c = {known.word.x16, known.word.y16, known.word.flags & PGXP_F_VZ ? (uint16_t)known.word.z : (uint16_t)0};
    return c;
}

double lean_of(const Sprite &s) { return s.plant && s.foot.depth >= 1 ? s.rest_x * s_eye.width / s.foot.depth : 0; }

/* Trees, bushes, signs. Their corners are the game's; the wind moves all upper ones by the same, so the plant keeps its size. */
void place_plant(const Sprite &s, bool light) {
    const double lean = lean_of(s);
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t at = s.at + 8 + 8 * i, word = psx_mod_read_word(at);
        PlantCorner c = plant_corner(s, i, word);
        const bool leans = lean != 0 && !(i & 1), ours = leans || (s.plant && i > 1);
        if (leans) c.x16 += fixed(lean);
        if (light || ours) bof3_seams_corner(at, ours ? dot_of(c.x16, c.y16) : word, c.x16, c.y16, light ? depth_at(s.foot, c.y16 / 65536.0) : c.z);
    }
}

/* The wind without exact places: a corner can only lie on a whole dot, and a treetop that sways by two or three of them would jump.
 * So a plant is cut where its lean comes to one dot, two dots and so on. There the corners are right, and as the wind changes the cuts
 * wander up and down the plant instead. */
void lean_on_dots(const Sprite &s, Packets &room) {
    const double lean = lean_of(s), wide = std::abs(lean);
    const int side = lean < 0 ? -1 : 1, top = (int)std::lround(wide);
    if (!top) { psx_mod_draw_owner_range(s.at, s.at + Packets::kSize, s.name, 0); return; }
    int x[4], y[4];
    uint32_t uv[4];
    for (uint32_t i = 0; i < 4; ++i) { x[i] = whole(s.at + 8 + 8 * i); y[i] = whole(s.at + 10 + 8 * i); uv[i] = psx_mod_read_word(s.at + 12 + 8 * i); }
    const auto part = [&](uint32_t i, int shift) { return (int)(uv[i] >> shift & 255); };
    /* from top to foot in the texture: one of the two, a plant may be stored lying down */
    const int du = part(1, 0) - part(0, 0), dv = part(1, 8) - part(0, 8), rows = std::max(std::abs(du), std::abs(dv));
    const bool cuts = rows > 8 && (!du || !dv) && part(3, 0) - part(2, 0) == du && part(3, 8) - part(2, 8) == dv && room.holds((uint32_t)wide);
    const auto between = [&](uint32_t i, int row) { return std::pair<double, double>{x[i] + (double)(x[i + 1] - x[i]) * row / rows, y[i] + (double)(y[i + 1] - y[i]) * row / rows}; };
    const auto off = [](double v) { return std::abs(v - std::round(v)); };
    struct Cut { int row, by; };
    std::vector<Cut> at{{0, top}};
    if (cuts) for (int by = (int)wide; by > 0; --by) {
        /* of the rows close by, the one whose place in the middle of the plant is nearest to a whole dot: the same for all its pictures */
        const int want = (int)std::lround(rows * (1 - by / wide));
        int best = 0;
        double least = 9;
        for (int row = std::max(at.back().row + 2, want - 2); row <= std::min(rows - 2, want + 2); ++row)
            if (const double much = off(between(2, row).second) + 0.05 * std::abs(row - want); much < least) { least = much; best = row; }
        if (best) at.push_back({best, by});
    }
    at.push_back({rows, 0});
    const uint32_t tag = psx_mod_read_word(s.at), word = psx_mod_read_word(s.at + 4);
    uint32_t to = s.at;
    for (size_t n = 0; n + 1 < at.size(); ++n) {
        const bool last = n + 2 == at.size();
        const uint32_t next = last ? tag & 0xFFFFFF : room.take();
        psx_mod_write_word(to, 9u << 24 | (next & 0xFFFFFF));
        if (n) psx_mod_write_word(to + 4, word);
        for (uint32_t i = 0; i < 4; ++i) {
            const Cut &c = at[n + (i & 1)];
            const auto [px, py] = between(i & 2, c.row);
            const uint32_t step = !rows ? 0 : (uint32_t)(du * c.row / rows) + ((uint32_t)(dv * c.row / rows) << 8);
            psx_mod_write_word(to + 8 + 8 * i, (uint32_t)(uint16_t)(std::lround(px) + side * c.by) | (uint32_t)(uint16_t)std::lround(py) << 16);
            psx_mod_write_word(to + 12 + 8 * i, (uv[i] & 0xFFFF0000u) | ((uv[i & 2] + step) & 0xFFFF));
        }
        psx_mod_draw_owner_range(to, to + Packets::kSize, s.name | (uint64_t)at[n + 1].by << 44, 0);       /* a cut keeps its name while it wanders */
        to = next;
    }
}

void place_sprites(bool light) {
    if (!bof3_packet_memory()) { s_sprites.clear(); return; }
    Packets room;
    const bool straight = light && gpu_texture_correction_enabled() != 0;
    ++s_pictures;
    static uint32_t area = ~0u;                        /* other pictures in the same memory */
    if (const uint32_t now = half(kArea); now != area) { area = now; for (auto &all : s_known) all.clear(); }
    s_below.clear();
    for (const Sprite &s : s_sprites) {
        const uint32_t length = psx_mod_read_word(s.at) >> 24, kind = psx_mod_read_word(s.at + 4) >> 24 & 0xFC;
        const bool corners = length == 9 && kind == 0x2C, rectangle = length == 4 && kind == 0x64;
        if (!corners && !rectangle) continue;
        if (!bof3_exact()) { if (corners && s.plant) lean_on_dots(s, room); continue; }
        const Bend bend = s.actor && light ? bend_of(s.foot) : Bend{0, 0, 0, 0, 1e9};
        const int line = (int)std::lround(std::clamp(bend.line - s.rest_y, -30000.0, 30000.0));      /* the row the pieces are cut at */
        if (s.actor && light) {
            double &most = s_below[(uint32_t)s.name];
            for (uint32_t i = 0; i < (rectangle ? 1u : 4u); ++i) most = std::max(most, whole(s.at + 10 + 8 * i) + (rectangle ? half(s.at + 18) : 0) + s.rest_y - s.foot.y);
        }
        if (rectangle) { place_rectangle(s, room, bend, line, light); continue; }
        if (light) make_solid(s.at);
        if (light && s.actor && s_shades && s_no_circle && has_circle(half(s.at + 14), half(s.at + 22)) && in_sun((uint32_t)s.name)) psx_mod_write_half(s.at + 22, (uint16_t)(half(s.at + 22) | s_no_circle));
        if (straight) straighten(s.at);
        if (s.boxed) place_box(s, room, light);
        else if (s.actor) place_stretched(s, room, bend, line, light);
        else place_plant(s, light);
    }
    s_sprites.clear();
}

/* Who throws a shadow, for the light: their places, each under its own number. */
void tell_who() {
    /* In a fight the one who waits for a command is there twice, the second time for the glow. Two at one place throw one shadow. */
    const auto has_slot = [](uint32_t who) { return std::any_of(std::begin(s_slot), std::end(s_slot), [&](const Slot &slot) { return slot.who == who; }); };
    const auto beside = [](uint32_t a, uint32_t b) {
        for (const uint32_t o : {0x34u, 0x38u}) if (std::abs((double)(int32_t)psx_mod_read_word(a + o) - (double)(int32_t)psx_mod_read_word(b + o)) > 2 * 512) return false;
        return std::abs(whole(a + 0x3E) - whole(b + 0x3E)) <= 4;
    };
    for (size_t i = 0; i < s_there.size(); ++i) for (size_t j = i + 1; j < s_there.size();) {
        if (!beside(s_there[i], s_there[j])) { ++j; continue; }
        if (has_slot(s_there[j]) && !has_slot(s_there[i])) std::swap(s_there[i], s_there[j]);
        if (const auto b = s_below.find(s_there[j]); b != s_below.end()) { double &most = s_below[s_there[i]]; most = std::max(most, s_below[s_there[j]]); }
        s_there.erase(s_there.begin() + (ptrdiff_t)j);
    }
    for (Slot &slot : s_slot) slot = slot.who && std::find(s_there.begin(), s_there.end(), slot.who) == s_there.end() ? Slot{0, true} : Slot{slot.who, false};
    for (const uint32_t who : s_there) {
        if (has_slot(who)) continue;
        for (Slot &slot : s_slot) if (!slot.who && !slot.fresh) { slot = {who, true}; break; }         /* a number that has just become free waits for a picture */
    }
    for (size_t i = 0; i < kWho; ++i) {
        const char name[] = {'u', '_', 'w', 'h', 'o', (char)('0' + i), 0};
        const uint32_t who = s_slot[i].who;
        const auto below = s_below.find(who);
        psx_host_set_picture_uniform(name, who ? (int32_t)psx_mod_read_word(who + 0x34) / 512.0f : 0, who ? (int32_t)psx_mod_read_word(who + 0x38) / 512.0f : 0,
                                     who ? whole(who + 0x3E) / 2.0f : 0, who ? 1.0f + (float)(below != s_below.end() ? std::max(0.0, below->second - 8) : 0) : 0.0f);
    }
    s_there.clear();
}

}  // namespace

bool bof3_open_air(uint32_t area) { return std::find(std::begin(kOutside), std::end(kOutside), area) != std::end(kOutside); }

bool bof3_exact() { return pgxp_active() != 0; }

bool bof3_ground_on() {
    static unsigned seen = ~0u;
    static bool on = false;
#ifndef __ANDROID__
    if (seen != bof3_options_generation) { seen = bof3_options_generation; on = !std::strcmp(bof3_option_get("picture.ground"), "true"); }
#endif
    return on;
}

bool bof3_light_on() {
    static unsigned seen = ~0u;
    static bool on = false;
    if (seen != bof3_options_generation) { seen = bof3_options_generation; on = !std::strcmp(bof3_option_get("picture.light"), "true"); }
    return on;
}

Bof3Foot bof3_light_above(Bof3Foot base, double y) {
    if (s_eye.width <= 0 || base.depth < 1) return {0, 0};
    const double at = (y - s_eye.middle) / s_eye.width, below = (base.y - s_eye.middle) / s_eye.width * base.depth, by = s_eye.down[2] - at * s_eye.away[2];
    if (std::abs(by) < 0.05) return {0, 0};
    return {y, base.depth + (at * base.depth - below) / by * s_eye.away[2]};
}

Bof3Foot bof3_light_foot(int x, int y, int down) {
    const double depth = s_eye.away[0] * x + s_eye.away[1] * y + s_eye.away[2] * down + s_eye.move_far, low = s_eye.down[0] * x + s_eye.down[1] * y + s_eye.down[2] * down + s_eye.move_down;
    if (depth < 1) return {0, 0};
    return {s_eye.middle + low * s_eye.width / depth, depth};
}
void bof3_light_sprite(uint32_t packet, Bof3Foot foot, bool actor, double rest_x, double rest_y, Bof3Move move, const Bof3Box *box, uint64_t name, const Bof3Middle *middle) { if (foot.depth >= 1 && s_eye.width > 0) s_sprites.push_back({packet, foot, actor, rest_x, rest_y, move, box != nullptr, box ? *box : Bof3Box{}, name, middle != nullptr, middle ? *middle : Bof3Middle{}}); }

void bof3_light_who(uint32_t who) {
    if (std::find(s_there.begin(), s_there.end(), who) == s_there.end()) s_there.push_back(who);
}

void bof3_light_camera(double centre_down, int width) {
    for (uint32_t i = 0; i < 3; ++i) {
        s_eye.down[i] = (int16_t)psx_mod_read_half(kCamera + 6 + 2 * i) / 4096.0;
        s_eye.away[i] = (int16_t)psx_mod_read_half(kCamera + 12 + 2 * i) / 4096.0;
    }
    s_eye.move_down = (int32_t)psx_mod_read_word(kCamera + 24); s_eye.move_far = (int32_t)psx_mod_read_word(kCamera + 28);
    s_eye.middle = centre_down; s_eye.width = width;
}

void bof3_light_list(bool map) {
    leave_out_circles(bof3_light_on());
    if (!bof3_light_needed()) {
        /* only Steady 3D: characters and plants go to their exact places, like the ground under them; without it, only the wind */
        if (map) place_sprites(false);
        s_sprites.clear();
        s_there.clear();
        return;
    }
    static bool started = false;
    if (!started) { started = true; psx_host_set_post_texture_cb(sun_picture, nullptr); }
    if (!map) { s_sprites.clear(); s_there.clear(); s_shades = false; psx_host_set_picture_uniform("u_sun", 0, 0, 0, 0); return; }
    place_sprites(true);
    tell_camera();
    tell_who();
    static uint32_t place = ~0u, wait = 0;
    uint32_t now = psx_mod_read_half(kArea) * 2654435761u + psx_mod_read_byte(kSceneMode);
    for (uint32_t i = 0; i < 256; i += 4) now = now * 31 + psx_mod_read_word(kFlags + i);
    if (now != place) { place = now; wait = 20; }
    if (wait && !--wait) {
        Mesh m = make();
        std::lock_guard<std::mutex> hold(s_lock);
        s_mesh = std::move(m);
        ++s_made;
    }
    const Vec d = sun();
    psx_host_set_picture_uniform("u_sun", (float)d.x, (float)d.y, (float)d.z, s_made ? 1.0f : 0.0f);
    s_shades = bof3_light_on() && s_made && bof3_open_air(psx_mod_read_half(kArea));
    static const char *const names[3] = {"u_shade0", "u_shade1", "u_shade2"};
    for (int i = 0; i < 3; ++i) psx_host_set_picture_uniform(names[i], s_mesh.to_sun[4 * i], s_mesh.to_sun[4 * i + 1], s_mesh.to_sun[4 * i + 2], s_mesh.to_sun[4 * i + 3]);
}
