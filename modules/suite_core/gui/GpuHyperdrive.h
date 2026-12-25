// Hyperdrive's world for the graphics card: a valley of black glass between mountains made of the spectrum, a striped
// sun at its end.  The heights are the scene's own rows; the light in their lines is each band now.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const hyperdriveWorld = R"CODE(
#define uCells uData[0].zw          /* squares across, rows */
#define uGround uData[8]            /* half its width, z of the first row, the valley's share of the half, the eye's height */
#define uPulses uData[9]            /* where the beats' waves of light are (z; negative: none) */
#define uCam uData[10]              /* lean, x, unused, the sun's radius (at a distance of 1) */
#define uGem uData[11]              /* the crystal: direction x, y, radius (at a distance of 1), angle */
/* uTexture0: one point per square: the heights of its corners / 16 */

vec3 lineColour (float k)       { return mix (uBeam, uAlt, k); }

vec3 sky (vec3 rd, bool full)
{
    float e = max (rd.y, 0.0);
    vec3 dusk = mix (uAccent, uAlt, 0.35);
    vec3 c = mix (dusk * 0.085, uDeep * 0.7 + vec3 (0.0015, 0.0006, 0.0060), smoothstep (0.0, 0.34, e));
    c += dusk * 0.20 * exp (-e * 17.0);
    vec2 slope = rd.xy / max (rd.z, 0.05);
    // the sun: its face in cut stripes that sink, its light in the haze
    float R = uCam.w;
    vec2 m = (slope - vec2 (0.0, R * 0.62)) / (R * (1.0 + 0.045 * uSound.w));
    float d = length (m), v = 0.5 - 0.5 * m.y;                          // 0 its top .. 1 its foot
    float edge = 1.5 / (uLens.z * uRes.y * R);
    vec3 face = mix (mix (uBeam, all3 (1.0), 0.18 + 0.3 * uSound.w), mix (uAccent, uAlt, 0.25), smoothstep (0.12, 0.66, v)) * (0.78 + 0.40 * uSound.w);
    float stripe = fract (v * 9.0 - uTime.x * 0.16), gap = clamp ((v - 0.42) * 1.15, 0.0, 0.62), soft = max (edge * 9.0, 0.02);
    float cut = smoothstep (gap - soft, gap + soft, stripe) * smoothstep (1.0 + soft, 1.0 - soft, stripe);
    cut = gap <= 0.0 ? 1.0 : cut;
    if (rd.z > 0.0)
    {
        c = mix (c, face, smoothstep (1.0 + edge, 1.0 - edge, d) * cut);
        c += mix (uBeam, uAccent, 0.55) * (0.055 + 0.06 * uSound.x + 0.08 * uSound.w) * exp (-max (d - 1.0, 0.0) * 2.4);
    }
    if (! full) return c;
    // clouds of gas and stars, behind it all
    float n = TILE (1, slope * vec2 (0.16, 0.30) + vec2 (uTime.x * 0.0012, 0.1), 0.0).r, k = TILE (1, slope * vec2 (0.34, 0.6) + 0.5, 0.0).b;
    float clear_ = smoothstep (0.9, 1.6, d);
    c += mix (uAlt, uBeam, smoothstep (0.35, 0.7, k)) * smoothstep (0.45, 0.82, n) * (0.35 + k) * 0.085 * smoothstep (0.02, 0.30, slope.y) * clear_;
    c += vec3 (0.85, 0.90, 1.0) * (stars (slope * 42.0) + 0.5 * stars (slope * 90.0 + 7.0)) * smoothstep (0.03, 0.25, slope.y) * clear_;
    return c;
}

// the crystal in the sky: twenty faces, ten pairs of them parallel
vec4 crystal (vec3 rd)
{
    vec2 slope = rd.xy / max (rd.z, 0.05);
    float r = uGem.z * (1.0 + 0.22 * uSound.w);
    if (length (slope - uGem.xy) > r * 1.35) return vec4 (0.0, 0.0, 0.0, 0.0);
    // its own frame: a size of 1, turning
    vec3 o = -normalize (vec3 (uGem.xy, 1.0)) / r, d = normalize (vec3 (slope, 1.0));
    float a = uGem.w, b = a * 0.7 + 0.4, ca = cos (a), sa = sin (a), cb = cos (b), sb = sin (b);
    o = vec3 (ca * o.x + sa * o.z, o.y, ca * o.z - sa * o.x); d = vec3 (ca * d.x + sa * d.z, d.y, ca * d.z - sa * d.x);
    o = vec3 (o.x, cb * o.y - sb * o.z, sb * o.y + cb * o.z); d = vec3 (d.x, cb * d.y - sb * d.z, sb * d.y + cb * d.z);
    float ti = -1e3, to = 1e3;
    vec3 n = all3 (0.0);
    CONSTANT float P = 0.934172, Q = 0.356822;
    LOOP for (int i = 0; i < 10; ++i)
    {
        vec3 f = all3 (0.577350);
        if (i < 4)       f *= vec3 (i % 2 == 0 ? 1.0 : -1.0, i / 2 == 0 ? 1.0 : -1.0, 1.0);
        else if (i < 6)  f = vec3 (0.0, i == 4 ? Q : -Q, P);
        else if (i < 8)  f = vec3 (P, 0.0, i == 6 ? Q : -Q);
        else             f = vec3 (i == 8 ? Q : -Q, P, 0.0);
        float across = dot (f, d), away = dot (f, o), w = 0.80 / max (abs (across), 1e-4), mid = -away / (abs (across) < 1e-4 ? 1e-4 : across);
        if (mid - w > ti) { ti = mid - w; n = f * -sign (across); }
        to = min (to, mid + w);
    }
    if (ti > to) return vec4 (0.0, 0.0, 0.0, 0.0);
    // how near an edge, on this side and on the far one: the second nearest pair of faces says so
    vec3 p = o + d * ti, q = o + d * to;
    vec2 one = all2 (0.0), two = all2 (0.0);
    LOOP for (int i = 0; i < 10; ++i)
    {
        vec3 f = all3 (0.577350);
        if (i < 4)       f *= vec3 (i % 2 == 0 ? 1.0 : -1.0, i / 2 == 0 ? 1.0 : -1.0, 1.0);
        else if (i < 6)  f = vec3 (0.0, i == 4 ? Q : -Q, P);
        else if (i < 8)  f = vec3 (P, 0.0, i == 6 ? Q : -Q);
        else             f = vec3 (i == 8 ? Q : -Q, P, 0.0);
        vec2 s = abs (vec2 (dot (f, p), dot (f, q)));
        two = max (two, min (one, s));
        one = max (one, s);
    }
    float px = 1.6 / (uLens.z * uRes.y * r);
    vec2 rim = smoothstep (all2 (0.035 + px), all2 (0.010), all2 (0.80) - two);
    float facing = abs (dot (n, d));
    vec3 c = uAlt * (0.030 + 0.22 * pow (1.0 - facing, 2.0)) + mix (uBeam, all3 (1.0), 0.3) * pow (max (dot (reflect (d, n), vec3 (0.3, 0.75, -0.59)), 0.0), 14.0) * 0.8;
    c += uAlt * (rim.x * 1.7 + rim.y * 0.45) * (0.8 + 1.2 * uSound.w);
    return vec4 (c, 0.55 + 0.45 * rim.x);
}

struct Hit { float t; vec3 n; vec2 f; float h; float side; float tall; };       // distance, normal, place in its square, height, 0 centre .. 1 edge

// the ground: square by square, each bent along its diagonal, exactly
Hit ground (vec3 ro, vec3 rd, int steps)
{
    Hit hit;
    hit.t = 1e4; hit.n = vec3 (0.0, 1.0, 0.0); hit.f = all2 (0.5); hit.h = 0.0; hit.side = 0.0; hit.tall = 0.0;
    float cw = 2.0 * uGround.x / uCells.x;
    vec2 g = vec2 ((ro.x + uGround.x) / cw, ro.z - uGround.y), d = vec2 (rd.x / cw, rd.z);
    d.x = abs (d.x) < 1e-5 ? 1e-5 : d.x;
    d.y = abs (d.y) < 1e-5 ? 1e-5 : d.y;
    vec2 cell = floor (g), way = sign (d), next = (cell + max (way, all2 (0.0)) - g) / d, along = all2 (1.0) / abs (d);
    float t = 0.0;
    LOOP for (int i = 0; i < steps; ++i)
    {
        float te = min (next.x, next.y), low = min (ro.y + rd.y * t, ro.y + rd.y * te);
        if (cell.y > uCells.y - 1.5 || (rd.y > 0.0 && low > 13.0)) break;
        // (beyond its edges the landscape goes on, mirrored)
        float m = mod (cell.x, 2.0 * uCells.x);
        bool turned = m >= uCells.x;
        m = turned ? 2.0 * uCells.x - 1.0 - m : m;
        vec4 h = LOOK (0, vec2 (m + 0.5, max (cell.y, 0.0) + 0.5) / vec2 (uCells.x, uCells.y - 1.0), 0.0) * 16.0;
        if (turned) h = h.yxwz;
        if (cell.y < 0.0) h.zw = h.xy;
        if (low <= max (max (h.x, h.y), max (h.z, h.w)))
        {
            vec2 a = g - cell;
            LOOP for (int half_ = 0; half_ < 2; ++half_)
            {
                // its two halves: below the diagonal, above it
                float A = half_ == 0 ? h.y - h.x : h.w - h.z, B = half_ == 0 ? h.w - h.y : h.z - h.x;
                float falls = rd.y - d.x * A - d.y * B;
                float s = (h.x + a.x * A + a.y * B - ro.y) / (abs (falls) < 1e-6 ? 1e-6 : falls);
                vec2 f = a + d * s;
                bool here = half_ == 0 ? f.x >= f.y : f.x < f.y;
                if (here && s >= t - 1e-3 && s <= te + 1e-3 && s > 1e-3 && s < hit.t)
                {
                    hit.t = s; hit.f = f; hit.h = h.x + f.x * A + f.y * B;
                    hit.n = normalize (vec3 (-A / cw, 1.0, -B));
                    hit.side = abs ((m + (turned ? 1.0 - f.x : f.x)) / uCells.x * 2.0 - 1.0);
                    hit.tall = max (max (h.x, h.y), max (h.z, h.w));
                }
            }
            if (hit.t < 1e3) return hit;
        }
        if (next.x < next.y) { t = next.x; next.x += along.x; cell.x += way.x; }
        else                 { t = next.y; next.y += along.y; cell.y += way.y; }
    }
    return hit;
}

vec4 shade (vec2 at)
{
    vec2 slope = slopeAt (vec2 (at.x, uRes.y - at.y) / uRes.y, uCam.x);
    vec3 rd = normalize (vec3 (slope, 1.0)), ro = vec3 (uCam.y, uGround.w, 0.0), haze = mix (uAccent, uAlt, 0.45) * (0.060 + 0.035 * uSound.x);
    vec3 c = all3 (0.0), from = ro, way = rd;
    float through = 1.0, smear = 0.0, last = 1e4;
    LOOP for (int bounce = 0; bounce < 2; ++bounce)
    {
        Hit h = ground (from, way, bounce == 0 ? 130 : 40);
        if (bounce == 0) last = h.t;
        if (h.t > 1e3)
        {
            vec3 seen = sky (way, true);
            vec4 gem = crystal (way);
            c += through * mix (seen, gem.xyz + seen * 0.25, gem.w);
            break;
        }
        vec3 p = from + way * h.t;
        float cw = 2.0 * uGround.x / uCells.x, facing = max (abs (dot (way, h.n)), 0.02), px = pixelAt (h.t);
        float slopeUp = clamp ((h.side - uGround.z) / (1.0 - uGround.z), 0.0, 1.0);
        float live = bandsAt (slopeUp), high = smoothstep (0.8, 2.8, h.h), valley = smoothstep (uGround.z + 0.05, uGround.z - 0.02, h.side);
        // a beat's wave of light passing here
        float wave = 0.0;
        LOOP for (int i = 0; i < 4; ++i) wave = max (wave, uPulses[i] > 0.0 ? 1.0 - abs (uPulses[i] - p.z) / 1.6 : 0.0);
        // the lines along the squares' borders: one light tube each, thinner than a pixel far away (then fainter, not broken)
        vec2 near_ = vec2 (min (h.f.x, 1.0 - h.f.x) * cw / max (sqrt (1.0 - h.n.x * h.n.x), 0.3), min (h.f.y, 1.0 - h.f.y) / max (sqrt (1.0 - h.n.z * h.n.z), 0.3));
        vec2 blur = vec2 (px, px / facing) * 0.8, wide = all2 (0.016 + 0.012 * wave);
        vec2 tube = smoothstep (wide + blur, max (wide - blur, all2 (0.0)), near_) * min (all2 (1.0), wide / blur);
        vec2 shine = exp (-near_ * 7.0) * 0.10;
        float lit = 0.34 + 2.4 * live * live * (1.0 - valley) + 0.35 * valley * uSound.x + 2.6 * wave * wave;
        vec3 tubes = mix (lineColour (high), uAccent, 0.5 * wave) * lit * (max (tube.x, tube.y) + shine.x + shine.y);
        // the faces: black glass, glowing from within towards the crests
        float mirror = 0.05 + 0.95 * pow (1.0 - facing, 5.0);
        vec3 body = uDeep * 0.30 + uAlt * (0.010 + 0.055 * high * (0.4 + 1.6 * live)) * clamp (h.h * 0.45, 0.0, 1.6) + uAccent * 0.10 * wave;
        vec3 seen = tubes + body;
        if (valley < 0.5 || bounce == 1) seen += min (sky (normalize (reflect (way, h.n) + vec3 (0.0, 0.02, 0.0)), false), all3 (0.35)) * mirror * 0.42;
        float air = 1.0 - exp (-h.t * 0.017);
        c += through * mix (seen, haze, air);
        if (bounce == 0) smear = 1.0 / max (h.t * way.z, 1.5);
        if (valley < 0.5 || bounce == 1) break;
        // the valley's floor mirrors what stands ahead
        through *= (1.0 - air) * (0.20 + 0.80 * pow (1.0 - facing, 3.0)) * 0.85;
        vec2 q = vec2 (p.x, p.z + uTime.y);
        vec2 ripple = (vec2 (TILE (1, q * 0.31, 0.0).b, TILE (1, q * 0.31 + 0.5, 0.0).b) - 0.5) * vec2 (0.05, 0.02) * (0.6 + uSound.y);
        from = p + vec3 (0.0, 0.01, 0.0);
        way = normalize (vec3 (way.x + ripple.x, abs (way.y) + ripple.y * 0.5 + 0.004, way.z));
    }
    // streaks of light flying past, more of them the louder it is
    LOOP for (int i = 0; i < 18; ++i)
    {
        float k = float (i), show = smoothstep (hash1 (k + 3.0) * 0.8, hash1 (k + 3.0) * 0.8 + 0.15, uSound.x);
        if (show <= 0.0) continue;
        float a = hash1 (k + 11.0), z = 70.0 - mod (hash1 (k + 23.0) * 70.0 + uTime.y * 2.0, 70.0), len = 1.2 + 0.14 * uTime.z;
        vec2 xy = vec2 ((a > 0.5 ? 1.0 : -1.0) * (2.4 + 13.0 * hash1 (k + 37.0)), 1.6 + 7.0 * hash1 (k + 41.0) * hash1 (k + 43.0)) - ro.xy;
        vec2 one = xy / max (z, 0.4), two = xy / (max (z, 0.4) + len), d = one - two;
        float s = clamp (dot (slope - two, d) / max (dot (d, d), 1e-7), 0.0, 1.0), here = 1.0 / mix (1.0 / (max (z, 0.4) + len), 1.0 / max (z, 0.4), s);
        if (here > last * rd.z) continue;
        float off = length (slope - two - d * s) * here, size = max (0.018, 0.9 * pixelAt (here));
        c += mix (uBeam, uAlt, hash1 (k + 61.0)) * show * (0.018 / size) * exp (-off * off / (size * size)) * s * 2.2 * smoothstep (70.0, 45.0, z) * exp (-here * 0.012);
    }
    return vec4 (max (c, all3 (0.0)), smear);
}
)CODE";

} // namespace suite::gpu::shaders
