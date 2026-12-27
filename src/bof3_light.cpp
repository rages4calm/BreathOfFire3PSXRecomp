/* Light on the maps: a sun with real shadows.
 *
 * The toolkit's picture effects know how far away each dot of the picture is. With the game's camera that gives its place on
 * the map, and there the sun either reaches it or not. What the sun sees is a second picture, taken from the sun's side:
 * all pieces of the map (bof3_scene.cpp), once for each map, so walking costs nothing. Flat pictures of round things, trees
 * for example, turn to the sun in it.
 *
 * Characters are drawn by the game as plain rectangles without a distance. They get the distance of the place they stand on. */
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

/* ---- characters ---- */
struct Sprite { uint32_t at; Bof3Foot foot; };
std::vector<Sprite> s_sprites;
std::vector<uint32_t> s_there;                         /* the characters in this picture */
struct { double down[3], away[3], move_down, move_far, middle, width; } s_eye;       /* the camera's rows for down and far, and the GTE's centre and H */

/* How far away the picture is at this height of the screen. It is upright: higher up is nearer to a camera that looks down. */
uint16_t depth_at(const Bof3Foot &foot, int y) {
    const double up = -s_eye.down[2], back = -s_eye.away[2], at = (y - s_eye.middle) / s_eye.width, start = (foot.y - s_eye.middle) / s_eye.width;
    const double high = (start - at) * foot.depth / (-up + at * back);
    return (uint16_t)std::clamp(foot.depth + back * high - 20, 1.0, 65535.0);
}

void place_sprites() {
    constexpr uint32_t kPacket = 40, kMost = 400, kRoom = 6000;
    if (!bof3_packet_memory()) return;
    uint32_t next = bof3_packet_memory() + ((psx_mod_read_byte(kBuffer) & 1u) + 1) * kPacket * kRoom - kPacket * kMost, end = next + kPacket * kMost;
    const bool straight = gpu_texture_correction_enabled() != 0;
    for (const Sprite &s : s_sprites) {
        const uint32_t tag = psx_mod_read_word(s.at), word = psx_mod_read_word(s.at + 4), kind = word >> 24;
        const auto corner = [&](uint32_t at, int x, int y) { bof3_seams_corner(at, (uint32_t)(uint16_t)x | (uint32_t)y << 16, x * 65536, y * 65536, depth_at(s.foot, y)); };
        if (tag >> 24 == 9 && (kind & 0xFC) == 0x2C) {
            if (straight) {
                /* With "Straight textures" a corner's place in the texture counts exactly. Of a mirrored picture the game names the dot
                 * before the first one: without this all would sit one dot off, and the dot beside the picture would show. */
                uint32_t uv[4];
                int x[4], y[4];
                for (uint32_t i = 0; i < 4; ++i) { uv[i] = psx_mod_read_word(s.at + 12 + 8 * i); x[i] = (int16_t)psx_mod_read_half(s.at + 8 + 8 * i); y[i] = (int16_t)psx_mod_read_half(s.at + 10 + 8 * i); }
                const auto u = [&](int i) { return (int)(uv[i] & 255); };
                const auto v = [&](int i) { return (int)(uv[i] >> 8 & 255); };
                const bool across = u(0) == u(2) && u(1) == u(3) && (x[1] - x[0]) * (u(1) - u(0)) < 0, down = v(0) == v(1) && v(2) == v(3) && (y[2] - y[0]) * (v(2) - v(0)) < 0;
                const bool fits = !(across && std::max(u(0), u(1)) == 255) && !(down && std::max(v(0), v(2)) == 255);
                if (fits && (across || down)) for (uint32_t i = 0; i < 4; ++i) psx_mod_write_word(s.at + 12 + 8 * i, uv[i] + (across ? 1 : 0) + (down ? 256 : 0));
            }
            for (uint32_t i = 0; i < 4; ++i) corner(s.at + 8 + 8 * i, (int16_t)psx_mod_read_half(s.at + 8 + 8 * i), (int16_t)psx_mod_read_half(s.at + 10 + 8 * i));
        } else if (tag >> 24 == 4 && (kind & 0xFC) == 0x64 && next < end) {
            /* a rectangle has no corners to give a distance: the same as four corners, in its place in the list */
            const int x = (int16_t)psx_mod_read_half(s.at + 8), y = (int16_t)psx_mod_read_half(s.at + 10), w = psx_mod_read_half(s.at + 16), h = psx_mod_read_half(s.at + 18);
            const uint32_t uv = psx_mod_read_word(s.at + 12), u = uv & 255, v = uv >> 8 & 255;
            const uint32_t self = 0;
            (void)self;
            if (u + (uint32_t)w > 255 || v + (uint32_t)h > 255) continue;
            uint32_t page = 0;                         /* the change of mode is the packet that was made just before it */
            for (uint32_t back = 8; back <= 12 && !page; back += 4) { const uint32_t e = psx_mod_read_word(s.at - back + 4); if (e >> 24 == 0xE1) page = e; }
            if (!page) continue;
            psx_mod_write_word(next, 9u << 24 | (tag & 0xFFFFFF));
            psx_mod_write_word(next + 4, 0x2C000000u | (word & 0x03FFFFFF));
            for (uint32_t i = 0; i < 4; ++i) {
                const uint32_t cu = u + (i & 1 ? (uint32_t)w : 0), cv = v + (i >> 1 ? (uint32_t)h : 0);
                corner(next + 8 + 8 * i, x + (i & 1 ? w : 0), y + (i >> 1 ? h : 0));
                psx_mod_write_word(next + 12 + 8 * i, cu | cv << 8 | (i == 0 ? uv & 0xFFFF0000u : i == 1 ? (page & 0x9FF) << 16 : 0));
            }
            psx_mod_write_word(s.at, next & 0xFFFFFF);
            next += kPacket;
        }
    }
    s_sprites.clear();
}

}  // namespace

bool bof3_open_air(uint32_t area) { return std::find(std::begin(kOutside), std::end(kOutside), area) != std::end(kOutside); }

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

Bof3Foot bof3_light_foot(int x, int y, int down) {
    const double depth = s_eye.away[0] * x + s_eye.away[1] * y + s_eye.away[2] * down + s_eye.move_far, low = s_eye.down[0] * x + s_eye.down[1] * y + s_eye.down[2] * down + s_eye.move_down;
    if (depth < 1) return {0, 0};
    return {(int)std::lround(s_eye.middle + low * s_eye.width / depth), (uint32_t)depth};
}
void bof3_light_sprite(uint32_t packet, Bof3Foot foot) { if (foot.depth && s_eye.width > 0) s_sprites.push_back({packet, foot}); }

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
    if (!bof3_light_needed()) return;
    static bool started = false;
    if (!started) { started = true; psx_host_set_post_texture_cb(sun_picture, nullptr); }
    if (!map) { s_sprites.clear(); s_there.clear(); psx_host_set_picture_uniform("u_sun", 0, 0, 0, 0); return; }
    place_sprites();
    tell_camera();
    for (size_t i = 0; i < kWho; ++i) {
        const char name[] = {'u', '_', 'w', 'h', 'o', (char)('0' + i), 0};
        const uint32_t who = i < s_there.size() ? s_there[i] : 0;
        psx_host_set_picture_uniform(name, who ? (int32_t)psx_mod_read_word(who + 0x34) / 512.0f : 0, who ? (int32_t)psx_mod_read_word(who + 0x38) / 512.0f : 0,
                                     who ? (int16_t)psx_mod_read_half(who + 0x3E) / 2.0f : 0, who ? 1.0f : 0.0f);
    }
    s_there.clear();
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
    static const char *const names[3] = {"u_shade0", "u_shade1", "u_shade2"};
    for (int i = 0; i < 3; ++i) psx_host_set_picture_uniform(names[i], s_mesh.to_sun[4 * i], s_mesh.to_sun[4 * i + 1], s_mesh.to_sun[4 * i + 2], s_mesh.to_sun[4 * i + 3]);
}
