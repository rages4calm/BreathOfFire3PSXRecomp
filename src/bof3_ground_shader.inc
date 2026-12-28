/* Grass that stands up, water that moves, grain on earth and sand: runs over the finished picture before the sunlight, with the
 * distance of every dot (bof3_light.cpp gives it the camera). The colours are those of the picture below, so every place keeps
 * its look, whichever pictures are in use. */
const char kGround[] = R"GLSL(
vec3 place(vec2 uv, float sz) {
    vec4 v = vec4((uv.x - u_proj.y) * u_proj.w * u_proj.x * sz, -(uv.y - u_proj.z) * u_proj.x * sz, sz, 1.0);
    return vec3(dot(u_place0, v), dot(u_place1, v), dot(u_place2, v));
}
float far(vec2 uv) { return texture(u_depth, uv).r; }
vec4 hash4(vec2 p) {
    vec4 q = fract(vec4(p.xyxy) * vec4(0.1031, 0.1030, 0.0973, 0.1099));
    q += dot(q, q.wzxy + 33.33);
    return fract((q.xxyz + q.yzzw) * q.zywx);
}
float smooth_noise(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash4(i).x, hash4(i + vec2(1, 0)).x, f.x), mix(hash4(i + vec2(0, 1)).x, hash4(i + vec2(1, 1)).x, f.x), f.y);
}
float layers(vec2 p) { float s = 0.0, a = 0.5; for (int i = 0; i < 4; ++i) { s += a * smooth_noise(p); a *= 0.5; p = mat2(1.6, 1.2, -1.2, 1.6) * p + 5.3; } return s; }
/* what a colour of the ground stands for */
float grassy(vec3 c) { return smoothstep(0.015, 0.075, c.g - c.r * 0.98) * smoothstep(0.03, 0.12, c.g - c.b); }
float watery(vec3 c) { return smoothstep(0.05, 0.14, min(c.g, c.b) - c.r) * smoothstep(-0.10, 0.0, c.b - c.g); }

mat3 g_back;
vec3 g_eye;
vec2 seen(vec3 p) { vec3 v = g_back * (p - g_eye); return vec2(v.x / (v.z * u_proj.x * u_proj.w) + u_proj.y, u_proj.z - v.y / (v.z * u_proj.x)); }
/* the colour round a place without the squares of the old picture; upright things in front of it do not count */
vec3 around(vec3 p, float reach, vec3 own) {
    vec3 s = own * 0.5; float n = 0.5;
    for (int i = 0; i < 8; ++i) {
        float a = float(i) * 2.3999632, r = reach * sqrt((float(i) + 0.5) / 8.0);
        vec3 q = p + vec3(r * cos(a), r * sin(a), 0.0);
        vec2 uv = seen(q);
        float z = far(uv), there = (g_back * (q - g_eye)).z;
        float w = step(abs(z - there), 6.0) * step(0.0, uv.x) * step(uv.x, 1.0);
        s += w * texture(u_tex, uv).rgb; n += w;
    }
    return s / n;
}

void main() {
    vec3 c = texture(u_tex, v_uv).rgb;
    float sz = far(v_uv), drawn = texture(u_mask, v_uv).r;
    o = vec4(c, 1.0);
    if (u_sun.w < 0.5 || sz <= 0.0 || drawn < 0.5) return;
    vec3 p = place(v_uv, sz);
    float sky = texture(u_open, (p.xy + 64.0) / 32768.0).g;
    if (sky < 0.02) return;
    g_eye = vec3(u_place0.w, u_place1.w, u_place2.w);
    g_back = inverse(transpose(mat3(u_place0.xyz, u_place1.xyz, u_place2.xyz)));
    vec2 wx = vec2(u_rcp.x * 5.0, 0.0), wy = vec2(0.0, u_rcp.y * 5.0);
    float i0 = 1.0 / sz, r0 = far(v_uv + wx), l0 = far(v_uv - wx), b0 = far(v_uv + wy), t0 = far(v_uv - wy);
    float gr = r0 > 0.0 ? 1.0 / r0 - i0 : 9.0, gl = l0 > 0.0 ? i0 - 1.0 / l0 : 9.0, gb = b0 > 0.0 ? 1.0 / b0 - i0 : 9.0, gt = t0 > 0.0 ? i0 - 1.0 / t0 : 9.0;
    float sx = abs(gr) < abs(gl) ? gr : gl, sy = abs(gb) < abs(gt) ? gb : gt;
    vec3 n = normalize(cross(place(v_uv + wy, 1.0 / (i0 + sy)) - p, place(v_uv + wx, 1.0 / (i0 + sx)) - p));
    if (n.z < 0.0) n = -n;
    float ground = smoothstep(0.55, 0.80, n.z) * sky;
    if (ground < 0.01) return;
    vec3 way = normalize(g_eye - p);
    float dot_ = length(place(v_uv + vec2(u_rcp.x, 0.0), sz) - p);      /* how much of the map one dot covers */
    vec3 base = around(p, 13.0, c);
    float grass = grassy(base), water = watery(base) * smoothstep(0.93, 0.99, n.z), earth = (1.0 - grass) * (1.0 - water);
    vec3 made = c;

    /* bare ground: soft grain, a pebble here and there */
    float stony = smoothstep(0.10, 0.03, max(base.r, max(base.g, base.b)) - min(base.r, min(base.g, base.b)));      /* walls and pavement keep their lines */
    /* straw and ripe corn: bright yellow. It is no earth, and grain and pebbles would only blur its stalks */
    float straw = smoothstep(0.24, 0.36, min(base.r, base.g) - base.b);
    vec3 plain = mix(base, c, mix(0.92, 0.98, max(stony, straw)));
    float g1 = layers(p.xy / 7.0), g2 = layers(p.xy / 2.6 + 31.0), slope = layers((p.xy + vec2(1.4, -1.0)) / 7.0) - g1;
    plain *= 1.0 + (0.16 * g2 - 0.075 + clamp(slope * 1.1, -0.09, 0.09)) * (1.0 - straw);
    vec2 pc = floor(p.xy / 11.0), pf = fract(p.xy / 11.0) - 0.5;
    vec4 ph = hash4(pc + 7.0);
    vec2 pd = pf - (ph.xy - 0.5) * 0.7;
    float size = 0.07 + 0.16 * ph.z, stone = ph.w > 0.90 ? smoothstep(size, size * 0.75, length(pd * vec2(1.0, 1.25))) : 0.0;
    plain = mix(plain, base * (1.10 + 1.5 * dot(pd / size, vec2(0.10, -0.16))), stone * 0.8 * (1.0 - stony) * (1.0 - straw));
    made = mix(made, plain, earth * 0.85);

    /* water: small waves with the sky in them */
    if (water > 0.01) {
        vec2 w = p.xy / 62.0;
        float t = u_time;
        vec2 bend = vec2(layers(w + vec2(t * 0.10, t * 0.06)), layers(w + vec2(-t * 0.07, t * 0.09) + 17.0)) - 0.47;
        float h0 = layers(w * 1.9 + bend * 1.6 + vec2(t * 0.16, -t * 0.05)), h1 = layers(w * 1.9 + bend * 1.6 + vec2(t * 0.16, -t * 0.05) + vec2(0.10, 0.07));
        float lift = h1 - h0, line = 1.0 - abs(2.0 * layers(w * 1.15 + bend * 2.2 + 3.0) - 0.94);
        vec3 deep = base * (0.80 + 0.45 * layers(p.xy / 210.0 + 9.0));
        vec3 wet = deep * (1.0 + 3.2 * lift) + vec3(0.30, 0.42, 0.46) * smoothstep(0.91, 1.0, line) * 0.22 + vec3(0.5, 0.6, 0.62) * smoothstep(0.050, 0.095, lift) * 0.16;
        made = mix(made, wet, water);
    }

    /* grass: from the tips down to the ground along the line of sight, the first blade that is hit */
    const float HIGH = 15.0, CELL = 3.6;
    float fine = smoothstep(2.6, 1.0, dot_);                          /* a small window has no room for blades */
    vec3 lawn = base * (0.80 + 0.40 * layers(p.xy / 60.0));
    vec3 best = lawn * 0.62; float got = 0.0;
    vec2 wind = vec2(0.8, -0.6);
    float gust = smooth_noise(p.xy / 210.0 - wind * u_time * 0.55), quick = sin(u_time * 2.6 + dot(p.xy, vec2(0.021, 0.017)));
    vec2 lean_ = wind * (gust * 6.5 - 1.5 + quick * 1.1);
    for (int i = 0; i < 14 && got < 0.5; ++i) {
        float h = HIGH * (1.0 - (float(i) + 0.5) / 14.0);
        vec2 q = p.xy + way.xy * h / max(way.z, 0.25);
        for (int k = 0; k < 2 && got < 0.5; ++k) {
            vec2 g = q / CELL + float(k) * vec2(0.5, 0.37), id = floor(g) + float(k) * 91.0;
            vec4 r = hash4(id);
            float tall = HIGH * (0.38 + 0.62 * r.z) * (0.55 + 0.75 * smooth_noise(q / 38.0 + 3.0));
            float up = h / tall;
            if (up > 1.0) continue;
            vec2 at = fract(g) - 0.5 - (r.xy - 0.5) * 0.5 - ((r.xy - 0.5) * 2.2 + lean_) / CELL * up * up * 0.42;
            float wide = 0.27 * (1.0 - up * 0.85) + dot_ * 0.10;
            if (abs(dot(at, vec2(0.7071, -0.7071))) < wide && abs(dot(at, vec2(0.7071, 0.7071))) < wide * 1.5) {
                vec3 tone = lawn * mix(vec3(0.50, 0.52, 0.48), mix(vec3(1.18, 1.22, 0.92), vec3(1.42, 1.30, 0.86), r.w * r.w), pow(up * tall / HIGH, 0.8) * 0.85 + 0.15);
                best = tone * (0.86 + 0.28 * r.x);
                got = 1.0;
            }
        }
    }
    made = mix(made, mix(c, best, 0.35 + 0.65 * fine), grass);
    o = vec4(clamp(mix(c, made, ground), 0.0, 1.0), 1.0);
}
)GLSL";
