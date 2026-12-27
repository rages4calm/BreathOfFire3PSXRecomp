#define VIEW 0
vec3 place(vec2 uv, float sz) {
    vec4 v = vec4((uv.x - u_proj.y) * u_proj.w * u_proj.x * sz, -(uv.y - u_proj.z) * u_proj.x * sz, sz, 1.0);
    return vec3(dot(u_place0, v), dot(u_place1, v), dot(u_place2, v));
}
float far(vec2 uv) { return texture(u_depth, uv).r; }
float noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
vec3 to_sun(vec3 p) { vec4 q = vec4(p, 1.0); return vec3(dot(u_shade0, q), dot(u_shade1, q), dot(u_shade2, q)); }
void main() {
    vec3 c = texture(u_tex, v_uv).rgb;
    float sz = far(v_uv), drawn = texture(u_mask, v_uv).r;
    if (u_sun.w < 0.5 || sz <= 0.0 || drawn < 0.5) { o = vec4(c, 1.0); return; }
    vec2 dx = vec2(u_rcp.x, 0.0), dy = vec2(0.0, u_rcp.y);
    vec3 p = place(v_uv, sz), eye = vec3(u_place0.w, u_place1.w, u_place2.w);
    /* the slope here: over a stretch, because the distances can come in coarser steps than the dots of the window. For a flat piece 1 / distance is a straight line. */
    vec2 wx = dx * 7.0, wy = dy * 7.0;
    float i0 = 1.0 / sz, r0 = far(v_uv + wx), l0 = far(v_uv - wx), b0 = far(v_uv + wy), t0 = far(v_uv - wy);
    float gr = r0 > 0.0 ? 1.0 / r0 - i0 : 9.0, gl = l0 > 0.0 ? i0 - 1.0 / l0 : 9.0, gb = b0 > 0.0 ? 1.0 / b0 - i0 : 9.0, gt = t0 > 0.0 ? i0 - 1.0 / t0 : 9.0;
    float tol = i0 * 0.004;
    float sx = abs(gr - gl) < tol ? 0.5 * (gr + gl) : abs(gr) < abs(gl) ? gr : gl, sy = abs(gb - gt) < tol ? 0.5 * (gb + gt) : abs(gb) < abs(gt) ? gb : gt;
    vec3 n = normalize(cross(place(v_uv + wy, 1.0 / (i0 + sy)) - p, place(v_uv + wx, 1.0 / (i0 + sx)) - p));
    float level = min(abs(r0 - sz), abs(l0 - sz));
    float flat_ = step(level, 1.0) * smoothstep(0.30, 0.18, abs(n.z));   /* trees and characters: upright pictures that face the camera */
    vec2 sky_ = texture(u_open, (p.xy + 64.0) / 32768.0).rg;        /* trees near, open sky */
    float per = 1.0 / length(u_shade2.xyz), a = noise(gl_FragCoord.xy) * 6.2831853;

    /* leaves move a little */
    vec3 q = p;
    q.xy += 5.0 * vec2(sin(u_time * 0.9 + p.x * 0.011 + p.y * 0.007), cos(u_time * 0.7 + p.y * 0.013));
    vec3 s = to_sun(q);
    vec2 wide = vec2(length(u_shade0.xyz), length(u_shade1.xyz)) * mix(6.0, 26.0, flat_);
    float light = 0.0, near = mix(22.0, 9.0, clamp(dot(n, -u_sun.xyz) * 1.4, 0.0, 1.0));      /* a slanting piece needs more room before it shades itself */
    for (int i = 0; i < 24; ++i) {
        float r = sqrt((float(i) + 0.5) / 24.0), t = float(i) * 2.3999632 + a;
        float behind = (s.z - texture(u_sunmap, s.xy + r * wide * vec2(cos(t), sin(t))).r) * per;
        light += mix(max(step(behind, near), smoothstep(1150.0, 1500.0, behind)), max(exp(-max(behind - 6.0, 0.0) * 0.012), smoothstep(1150.0, 1500.0, behind)), flat_);
    }
    light /= 24.0;
    /* characters are not in the sun's picture: each stands as an upright card that is turned to the sun, in the shape it has on the screen */
    if (flat_ < 0.5 && light > 0.01) {
        mat3 back = inverse(transpose(mat3(u_place0.xyz, u_place1.xyz, u_place2.xyz)));
        vec2 away = normalize(u_sun.xy), side = vec2(-away.y, away.x);
        vec2 right = normalize(vec2(u_place0.x, u_place1.x));
        if (dot(side, right) < 0.0) side = -side;
        vec4 all[8] = vec4[8](u_who0, u_who1, u_who2, u_who3, u_who4, u_who5, u_who6, u_who7);
        for (int i = 0; i < 8; ++i) {
            vec4 w = all[i];
            if (w.w < 0.99) continue;
            vec2 d = p.xy - w.xy;
            float t = dot(d, away) / length(u_sun.xy), u = dot(d, side), h = p.z - w.z - u_sun.z * t;
            if (t < 0.0 || h > 170.0 || abs(u) > 80.0 || h < -20.0) continue;
            float hit = 0.0, soft = 1.0 + t * 0.03;
            for (int k = 0; k < 8; ++k) {
                float r = sqrt((float(k) + 0.5) / 8.0) * soft * 3.0, g = float(k) * 2.3999632 + a;
                vec3 at = vec3(w.xy + right * (u + r * cos(g)), w.z + max(h, 0.0) + r * sin(g));
                vec3 v = back * (at - eye);
                float z = far(vec2(v.x / (v.z * u_proj.x * u_proj.w) + u_proj.y, u_proj.z - v.y / (v.z * u_proj.x)));
                hit += step(abs(v.z - 20.0 - z), 9.0);
            }
            light *= 1.0 - hit / 8.0; if (float(VIEW) == 6.0) { o = vec4(hit / 8.0, fract(h / 32.0), fract(u / 32.0), 1.0); return; }
        }
    }
    vec2 g = (p.xy - u_sun.xy / u_sun.z * p.z) / 150.0 + 0.10 * vec2(sin(u_time * 0.35), cos(u_time * 0.27));
    float leaf = 0.0, amp = 0.5;
    for (int i = 0; i < 4; ++i) {
        vec2 c0 = floor(g), f0 = fract(g); f0 = f0 * f0 * (3.0 - 2.0 * f0);
        vec4 h4 = fract(sin(vec4(dot(c0, vec2(127.1, 311.7)), dot(c0 + vec2(1, 0), vec2(127.1, 311.7)), dot(c0 + vec2(0, 1), vec2(127.1, 311.7)), dot(c0 + vec2(1, 1), vec2(127.1, 311.7)))) * 43758.5453);
        leaf += amp * mix(mix(h4.x, h4.y, f0.x), mix(h4.z, h4.w, f0.x), f0.y);
        amp *= 0.55; g = mat2(1.6, 1.2, -1.2, 1.6) * g + 7.3;
    }
    light *= mix(1.0, mix(0.22, 1.0, smoothstep(0.42, 0.54, leaf)), sky_.r);
    float nl = mix(clamp(dot(n, -u_sun.xyz) * 1.25, 0.0, 1.0), 0.82, flat_);
    light = max(light * mix(0.35, 1.0, nl), 0.14 * flat_);          /* people in the shade stay easy to see */

    /* where two things meet it is darker */
    float dark = 0.0, reach = 70.0, uvr = reach / (sz * u_proj.x);
    for (int i = 0; i < 12; ++i) {
        float r = (float(i) + 0.5) / 12.0, t = float(i) * 2.3999632 + a;
        vec2 uv = v_uv + r * uvr * vec2(cos(t) / u_proj.w, sin(t));
        float z = far(uv);
        if (z <= 0.0) continue;
        vec3 d = place(uv, z) - p;
        float l = length(d) + 0.01;
        dark += max(0.0, dot(n, d) / l - 0.12) * smoothstep(1.6, 0.4, l / reach);
    }
    dark = clamp(1.0 - (1.0 - flat_) * dark / 12.0 * 2.2, 0.35, 1.0);

    /* light in the air */
    vec3 way = normalize(eye - p);
    float air = 0.0, span = 900.0, step_ = span / 20.0, begin = noise(gl_FragCoord.yx + 17.0);
    for (int i = 0; i < 20; ++i) {
        vec3 at = p + way * (float(i) + begin) * step_;
        vec3 m = to_sun(at);
        float behind = (m.z - texture(u_sunmap, m.xy).r) * per;
        air += max(step(behind, 20.0), smoothstep(1150.0, 1500.0, behind)) * exp(-float(i) * 0.05);
    }
    air /= 12.6;

    if (float(VIEW) == 4.0) { o = vec4(vec3(texture(u_sunmap, s.xy).r, s.z, u_who0.w), 1.0); return; }
    if (float(VIEW) == 2.0) { o = vec4(vec3(light), 1.0); return; }
    if (float(VIEW) == 3.0) { o = vec4(vec3(dark), 1.0); return; }
    if (float(VIEW) == 5.0) { o = vec4(vec3(air), 1.0); return; }
    vec3 l = pow(c, vec3(2.2));
    vec3 sun = vec3(1.85, 1.38, 0.80), sky = vec3(0.17, 0.25, 0.43);
    vec3 inside = l * mix(1.0, dark, 0.75);      /* no sun here: only darker in the corners */
    l *= sky * dark + sun * light * mix(1.0, dark, 0.5);
    l += vec3(1.0, 0.84, 0.56) * 0.014 * air * air * smoothstep(0.02, 0.30, max(c.r, max(c.g, c.b)));      /* the black rim of a map stays black */
    l *= 1.12;
    l = l * (1.0 + l * 0.10) / (1.0 + 0.38 * l);
    l = mix(inside, l, sky_.g);
    o = vec4(pow(clamp(l, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
