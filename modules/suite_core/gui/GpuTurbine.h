// Carbon's world for the graphics card: the spectral sphere as a machine part of carbon fibre, twenty-four discs on one
// axis (bass at one end, highs at the other), each as wide as its band is loud; between them the light of the core.
// A wide window lays the axis down and stretches it along the picture, a tall one stands it up.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const turbineWorld = R"CODE(
#define uAxis uData[8]              /* the axis' direction; half its length */
#define uSide uData[9]              /* a direction across it; how far it has turned */
#define uEye uData[10]              /* the camera's distance, its height, the floor, unused */

vec3 studio (vec3 d)
{
    // a dark room with three lamps behind cloth: a long one overhead, a strip on the left, a cool one on the right
    vec3 c = mix (vec3 (0.010, 0.010, 0.012), vec3 (0.030, 0.030, 0.034), smoothstep (-0.4, 0.7, d.y));
    if (d.y > 0.05)
    {
        vec2 p = d.xz / d.y - vec2 (0.0, -0.35);
        c += vec3 (1.0, 0.97, 0.92) * 1.5 * smoothstep (1.5, 1.1, abs (p.x)) * smoothstep (0.42, 0.24, abs (p.y));
    }
    if (d.x < -0.05)
    {
        vec2 p = d.yz / -d.x - vec2 (0.35, -0.55);
        c += vec3 (1.0, 0.95, 0.88) * 0.9 * smoothstep (0.75, 0.55, abs (p.x)) * smoothstep (0.20, 0.10, abs (p.y));
    }
    if (d.x > 0.05)
    {
        vec2 p = d.yz / d.x - vec2 (0.10, 0.30);
        c += uAlt * 0.55 * smoothstep (0.9, 0.5, abs (p.x)) * smoothstep (0.34, 0.12, abs (p.y));
    }
    return c;
}

float bandLevel (float i)     { return bandAt (int (clamp (i, 0.0, 23.0))); }
float ballOf (float i)        { float m = (i + 0.5) / 12.0 - 1.0; return sqrt (max (1.0 - m * m, 0.02)); }
float wideOf (float i)        { return ballOf (i) * (0.76 + 0.44 * bandLevel (i)) * (1.0 + 0.05 * uSound.w); }

// q: along the axis, away from it.  Returns the distance and which disc (or, less by a hundred, the shaft within)
vec2 machine (vec2 q)
{
    float thick = uAxis.w / 12.0, at = floor (q.x / thick + 12.0);
    vec2 best = vec2 (1e3, 0.0);
    LOOP for (int k = -1; k < 2; ++k)
    {
        float i = at + float (k);
        if (i < 0.0 || i > 23.0) continue;
        vec2 h = vec2 (min (thick * 0.21, 0.075), wideOf (i)), p = vec2 (abs (q.x - (i - 11.5) * thick), q.y);
        float round_ = min (h.x * 0.7, 0.05);
        vec2 d = p - h + round_;
        float s = length (max (d, all2 (0.0))) + min (max (d.x, d.y), 0.0) - round_;
        if (s < best.x) best = vec2 (s, i);
    }
    float shaft = max (q.y - 0.40 * ballOf (clamp (at, 0.0, 23.0)), abs (q.x) - uAxis.w);
    return shaft < best.x ? vec2 (shaft, clamp (at, 0.0, 23.0) - 100.0) : best;
}

vec2 profile (vec3 p)         { float s = dot (p, uAxis.xyz); return vec2 (s, length (p - uAxis.xyz * s)); }

// distance along the ray (negative: past it) and what is there
vec2 trace (vec3 ro, vec3 rd, int steps)
{
    // inside a barrel around it all
    float a = dot (rd, uAxis.xyz), o = dot (ro, uAxis.xyz);
    vec3 d = rd - uAxis.xyz * a, q = ro - uAxis.xyz * o;
    float A = max (dot (d, d), 1e-5), B = dot (q, d), C = dot (q, q) - 1.36 * 1.36, D = B * B - A * C;
    if (D < 0.0) return vec2 (-1.0, 0.0);
    D = sqrt (D);
    float inv = 1.0 / (abs (a) < 1e-4 ? 1e-4 : a), s0 = (-uAxis.w - 0.05 - o) * inv, s1 = (uAxis.w + 0.05 - o) * inv;
    float t = max (max ((-B - D) / A, min (s0, s1)), 0.0), last = min ((-B + D) / A, max (s0, s1));
    LOOP for (int i = 0; i < steps; ++i)
    {
        if (t > last) break;
        vec2 h = machine (profile (ro + rd * t));
        if (h.x < 0.0012 * t) return vec2 (t, h.y);
        t += max (h.x * 0.85, 0.0015 * t);
    }
    return vec2 (-1.0, 0.0);
}

vec3 surface (vec3 ro, vec3 rd, vec2 hit)
{
    vec3 p = ro + rd * hit.x;
    vec2 q = profile (p), e = vec2 (0.002, 0.0);
    bool shaft = hit.y < -1.0;
    float i = shaft ? hit.y + 100.0 : hit.y, lvl = bandLevel (i), thick = uAxis.w / 12.0;
    vec3 glow = heat (lvl) * (0.05 + 2.6 * lvl * lvl);
    if (shaft)
    {
        // the core: a rod of light, its colour running from band to band
        float s = q.x / thick + 11.5, l = bandsAt ((s + 0.5) / 24.0), facing = max (dot (normalize (p - uAxis.xyz * q.x), -rd), 0.0);
        float flow = TILE (1, vec2 (q.x * 0.21 - uTime.x * 0.05, atan2_ (p.z, p.y + 1e-4) * 0.16 + uTime.x * 0.02), 0.0).b;
        return heat (l) * (0.03 + 2.3 * l * l) * (0.25 + 0.75 * facing * facing) * (0.55 + 0.9 * flow) * (0.8 + 0.7 * uSound.w);
    }
    vec2 g = vec2 (machine (q + e.xy).x - machine (q - e.xy).x, machine (q + e.yx).x - machine (q - e.yx).x);
    vec3 out_ = (p - uAxis.xyz * q.x) / max (q.y, 1e-3), n = normalize (uAxis.xyz * g.x + out_ * g.y), round_ = cross (uAxis.xyz, out_);
    // the weave: two over, two under; each thread shines across its own direction
    float turn = atan2_ (dot (out_, cross (uAxis.xyz, uSide.xyz)), dot (out_, uSide.xyz)) + uSide.w;
    float flat_ = abs (dot (n, uAxis.xyz)), fine = pixelAt (hit.x) * 30.0;
    vec2 w = vec2 (turn * 120.0 / 6.28318, mix (q.x, q.y, step (0.7, flat_)) * 30.0), cell = floor (w), f = fract (w);
    float over = step (1.5, mod (cell.x + cell.y, 4.0)), coarse = smoothstep (0.10, 0.36, fine);
    vec3 along = over > 0.5 ? round_ : (flat_ > 0.7 ? out_ : uAxis.xyz), v = -rd, l = normalize (vec3 (-0.35, 1.0, -0.45)), h = normalize (l + v);
    float bow = over > 0.5 ? f.y - 0.5 : f.x - 0.5, th = dot (normalize (along + n * bow * 0.5), h);
    float thread = pow (max (1.0 - th * th, 0.0), 26.0) * (1.0 - smoothstep (0.35, 0.5, abs (bow)) * 0.7);
    thread = mix (thread, 0.16, coarse);                 // (threads finer than the picture's points: their average)
    vec3 c = vec3 (0.012, 0.012, 0.014) * (0.35 + 0.65 * max (n.y, 0.0)) + vec3 (0.085, 0.085, 0.095) * thread * (0.30 + 0.70 * max (dot (n, l), 0.0));
    // clear lacquer over it
    float facing = max (dot (n, v), 0.0), mirror = 0.045 + 0.955 * pow (1.0 - facing, 5.0);
    c += studio (reflect (rd, n)) * mirror * 1.9;
    // the light from between the discs on their faces, deeper in the stronger; and nothing else reaches in there
    float depth = q.y - 0.40 * ballOf (i), open = clamp ((q.y / max (wideOf (i), 0.05) - 0.55) * 2.4, 0.06, 1.0);
    c *= mix (1.0, open, step (0.7, flat_));
    float other = bandLevel (i + (dot (n, uAxis.xyz) > 0.0 ? 1.0 : -1.0));
    c += (glow * 0.7 + heat (other) * 1.6 * other * other) * exp (-max (depth, 0.0) * 7.0) * step (0.5, flat_) * 0.42;
    // a line of light set into the rim, in dashes: one sees it turn
    float rim = smoothstep (0.30, 0.16, abs (q.x - (i - 11.5) * thick) / min (thick * 0.21, 0.075)) * step (0.8, g.y / max (length (g), 1e-5));
    float dash = smoothstep (0.06, 0.10, abs (fract (turn * 12.0 / 6.28318 + i * 0.37) - 0.5));
    c += rim * dash * heat (lvl) * (0.04 + 1.9 * lvl * lvl * lvl) * (1.0 + 1.2 * uSound.w);
    return c;
}

vec4 shade (vec2 at)
{
    vec2 slope = slopeAt (vec2 (at.x, uRes.y - at.y) / uRes.y, 0.0);
    vec3 ro = vec3 (0.0, uEye.y, -uEye.x), front = normalize (-ro), up = normalize (vec3 (0.0, front.z, -front.y));
    vec3 rd = normalize (front + vec3 (slope.x, 0.0, 0.0) + up * slope.y);
    vec2 hit = trace (ro, rd, 72);
    vec3 c;
    if (hit.x > 0.0) c = surface (ro, rd, hit);
    else
    {
        // the wall behind, and the floor of black glass
        float spot = length ((slope - vec2 (0.0, 0.03)) * vec2 (min (1.0, 1.4 / max (uAxis.w * abs (uAxis.x), 1.0)), 1.0));
        c = vec3 (0.030, 0.030, 0.034) * exp (-spot * spot * 6.0) + vec3 (0.0035, 0.0035, 0.004);
        float t = rd.y < -1e-3 ? (uEye.z - ro.y) / rd.y : -1.0;
        if (t > 0.0)
        {
            vec3 p = ro + rd * t, r = vec3 (rd.x, -rd.y, rd.z);
            float grain = TILE (1, p.xz * 0.11, 0.0).b - 0.5;
            r = normalize (r + vec3 (grain * 0.035, 0.0, grain * 0.035));
            float far = smoothstep (3.0, 13.0, length (p.xz)), mirror = 0.10 + 0.90 * pow (1.0 - max (-rd.y, 0.0), 5.0);
            vec3 seen = c * 0.4;
            vec2 m = trace (p, r, 34);
            if (m.x > 0.0) seen = surface (p, r, m) * exp (-m.x * 0.22);
            // its shadow, and the light it sheds
            float s = clamp (dot (p, uAxis.xyz) / uAxis.w, -1.0, 1.0), lit = bandsAt (s * 0.5 + 0.5);
            float away = length (p - uAxis.xyz * s * uAxis.w - vec3 (0.0, uEye.z, 0.0) * (1.0 - abs (uAxis.y)));
            vec3 floor_ = vec3 (0.009, 0.009, 0.010) * smoothstep (0.0, 2.2, away) + heat (lit) * lit * lit * 0.055 / (0.6 + away * away);
            c = mix (floor_ + seen * mirror * 2.0, c, far);
        }
    }
    // its light in the air
    vec3 near_ = ro + rd * clamp (dot (-ro, rd), 0.0, 40.0);
    float s = clamp (dot (near_, uAxis.xyz) / uAxis.w, -1.0, 1.0), lvl = bandsAt (s * 0.5 + 0.5);
    float gap = length (near_ - uAxis.xyz * s * uAxis.w);
    c += heat (lvl) * lvl * lvl * (0.030 + 0.05 * uSound.w) * exp (-gap * 1.9);
    return vec4 (max (c, all3 (0.0)), 0.0);
}
)CODE";

} // namespace suite::gpu::shaders
