// Tower Boot's world for the graphics card: a field of glass towers at night, on a dark polished floor.  Their heights
// are the scene's (the middle ones follow the bass, the outer ones the highs); the light inside each is its band now.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const towersWorld = R"CODE(
#define uEye uData[8].xyz
#define uRight uData[9].xyz
#define uUp uData[10].xyz
#define uFront uData[11].xyz
#define uField uData[12]            /* a square's size, half a tower's width, squares across the city, across the scene */
#define uSpeck(i) uData[13 + i]     /* 13 .. 34, dust: where it is seen (right, up, at a distance of 1), how far away, how bright (0: no more) */
/* uTexture0: one point per tower: height / 16, its light, how far out (0..1), a number of its own */

CONSTANT float THICK = 0.021;       // how fast the air swallows light

vec3 airLight ()          { return mix (uBeam, uAlt, 0.25) * (0.012 + 0.026 * uSound.x + 0.020 * uSound.w) + uDeep * 0.5; }

vec3 sky (vec3 rd)
{
    float e = max (rd.y, 0.0);
    vec3 c = mix (airLight() * 1.15, uDeep * 0.5 + vec3 (0.0006, 0.0010, 0.0035), smoothstep (0.0, 0.55, e));
    vec2 g = vec2 (atan2_ (rd.x, rd.z), rd.y * 1.2);
    // (once round the picture, all the way round the sky: no seam)
    float n = TILE (1, vec2 (g.x * 0.159155, g.y * 0.30 + 0.13), 0.0).r, m = TILE (1, vec2 (g.x * 0.318310 + 0.4, g.y * 0.50), 0.0).b;
    c += mix (uBeam, uAlt, m) * smoothstep (0.48, 0.80, n) * (0.4 + 0.9 * m) * 0.050 * smoothstep (0.02, 0.35, e);
    c += vec3 (0.80, 0.88, 1.0) * stars (g * 25.942) * smoothstep (0.04, 0.22, e) * 0.9;
    return c;
}

// what a ray meets among the towers, front to back: each is a block of clear glass with light in it
vec3 towers (vec3 ro, vec3 rd, float last, int steps, inout float through)
{
    vec3 light = all3 (0.0), air = airLight();
    float S = uField.x, w = uField.y, N = uField.z;
    vec2 g = ro.xz / S + 0.5 * N, d = rd.xz / S;
    d.x = abs (d.x) < 1e-5 ? 1e-5 : d.x;
    d.y = abs (d.y) < 1e-5 ? 1e-5 : d.y;
    vec2 a = (all2 (0.0) - g) / d, b = (all2 (N) - g) / d, lo = min (a, b), hi = max (a, b);
    float t = max (max (lo.x, lo.y), 0.0), end = min (min (hi.x, hi.y), last);
    if (t >= end) return light;
    vec2 cell = clamp (floor (g + d * (t + 1e-4)), all2 (0.0), all2 (N - 1.0));
    vec2 way = sign (d), next = (cell + max (way, all2 (0.0)) - g) / d, along = all2 (1.0) / abs (d);
    float ry = abs (rd.y) < 1e-5 ? 1e-5 : rd.y;
    vec3 inv = all3 (1.0) / vec3 (d.x * S, ry, d.y * S);
    LOOP for (int i = 0; i < steps; ++i)
    {
        if (t >= end || through < 0.035) break;
        vec4 one = LOOK (0, (cell + 0.5) / N, 0.0);
        float h = one.r * 16.0, live = one.g;
        vec3 tint = mix (uBeam, uAlt, one.b * 0.85);
        vec2 c = (cell + 0.5 - 0.5 * N) * S;
        // the light it sends up into the air
        float near_ = max (dot (c - ro.xz, rd.xz) / max (dot (rd.xz, rd.xz), 1e-6), 0.0);
        vec2 off = ro.xz + rd.xz * near_ - c;
        float up = ro.y + rd.y * near_ - h, haze = exp (-near_ * THICK);
        if (near_ < last && live > 0.02 && dot (off, off) < 1.4)
            light += tint * through * haze * live * live * smoothstep (1.0, 3.0, h) * 0.34 * exp (-dot (off, off) * 5.0) * smoothstep (-0.4, 0.15, up) * exp (-max (up, 0.0) * 0.42);
        // the block itself
        vec3 q = ro - vec3 (c.x, 0.5 * h, c.y), e = vec3 (w, 0.5 * h, w);
        vec3 mid = -q * inv, reach = abs (inv) * e, in3 = mid - reach, out3 = mid + reach;
        float ti = max (max (in3.x, in3.y), in3.z), to = min (min (min (out3.x, out3.y), out3.z), last);
        if (ti < to && ti > 0.02)
        {
            vec3 p = q + rd * ti;                           // from the block's middle
            float y = p.y + 0.5 * h, px = pixelAt (ti);
            bool top = in3.y >= in3.x && in3.y >= in3.z, xFace = ! top && in3.x > in3.z;
            float side = xFace ? p.z : p.x;
            vec3 n = top ? vec3 (0.0, 1.0, 0.0) : (xFace ? vec3 (-sign (rd.x), 0.0, 0.0) : vec3 (0.0, 0.0, -sign (rd.z)));
            haze = exp (-ti * THICK);
            // the light inside: a glow under the top, more the louder its band, and what the floor sends back
            float chord = min (to - ti, 2.0), fromTop = h - y;
            float frost = 0.75 + 0.5 * TILE (1, vec2 (side + c.x, y) * 0.21, 0.0).b;
            float inside = (0.020 + 0.80 * live * live * exp (-fromTop * 0.85) + 0.07 * live + 0.05 * exp (-y * 1.4)) * frost;
            vec3 glass = tint * inside * (1.0 - exp (-chord * 1.5));
            // edges, cut and polished
            float edge = top ? w - max (abs (p.x), abs (p.z)) : min (w - abs (side), fromTop);
            float line_ = smoothstep (0.020 + 1.3 * px, 0.004 + 0.2 * px, edge) * min (1.0, 0.030 / px + 0.25);
            float soft = exp (-edge * 16.0);
            glass += mix (tint, all3 (1.0), 0.45) * (line_ * (0.08 + 1.0 * live * smoothstep (0.4, 2.0, h)) + soft * (0.015 + 0.13 * live)) * (top ? 1.0 : exp (-fromTop * 0.16));
            if (top) glass += mix (all3 (1.0), tint, 0.45) * (0.03 + 1.25 * live * live * smoothstep (0.6, 2.5, h)) * (0.7 + 0.5 * frost);
            // what it mirrors: the sky, and a long soft lamp overhead
            float facing = abs (dot (n, rd)), mirror = 0.045 + 0.955 * pow (1.0 - facing, 5.0);
            vec3 r = reflect (rd, n);
            float lamp = smoothstep (0.16, 0.04, abs (r.x * 0.8 + r.z * 0.35 - 0.12)) * smoothstep (0.05, 0.6, r.y);
            vec3 seen = air * 1.2 + mix (all3 (1.0), uBeam, 0.5) * lamp * 0.9;
            light += through * (haze * (glass + seen * mirror) + (1.0 - haze) * air * 0.6);
            through *= (1.0 - mirror) * exp (-chord * (0.42 + 0.35 * live)) * (top ? 0.72 : 0.80);
        }
        // the next square on the way
        if (next.x < next.y) { t = next.x; next.x += along.x; cell.x += way.x; }
        else                 { t = next.y; next.y += along.y; cell.y += way.y; }
    }
    return light;
}

vec4 shade (vec2 at)
{
    vec2 s = slopeAt (vec2 (at.x, uRes.y - at.y) / uRes.y, 0.0);
    vec3 rd = normalize (uRight * s.x + uUp * s.y + uFront);
    vec3 c = all3 (0.0), from = uEye, way = rd, air = airLight();
    float through = 1.0, first = 90.0;
    LOOP for (int bounce = 0; bounce < 2; ++bounce)
    {
        float ground = way.y < -1e-3 ? -from.y / way.y : 1e4;
        c += towers (from, way, min (ground, 90.0), bounce == 0 ? 46 : 18, through);
        if (ground > 90.0) { c += through * sky (way); break; }
        if (bounce == 0) first = ground;
        // the floor: black and polished, with the towers' light lying on it
        vec3 p = from + way * ground;
        vec2 cell = floor (p.xz / uField.x + 0.5 * uField.z);
        vec3 pool = all3 (0.0);
        LOOP for (int i = 0; i < 9; ++i)
        {
            vec2 k = clamp (cell + vec2 (float (i % 3) - 1.0, float (i / 3) - 1.0), all2 (0.0), all2 (uField.z - 1.0));
            vec4 one = LOOK (0, (k + 0.5) / uField.z, 0.0);
            vec2 away = max (abs (p.xz - (k + 0.5 - 0.5 * uField.z) * uField.x) - uField.y, all2 (0.0));
            pool += mix (uBeam, uAlt, one.b * 0.85) * (0.05 + one.g) * exp (-length (away) * 2.6);
        }
        float haze = exp (-ground * THICK), worn = TILE (1, p.xz * 0.23, 0.0).b, streak = TILE (1, p.xz * vec2 (0.05, 0.4), 0.0).r;
        c += through * mix (air, uDeep * 0.25 + pool * (0.07 + 0.07 * worn), haze);
        if (bounce == 1) break;
        through *= haze * (0.17 + 0.83 * pow (1.0 - abs (way.y), 5.0)) * (0.62 + 0.5 * streak);
        vec2 grain = (vec2 (worn, TILE (1, p.xz * 0.23 + 0.5, 0.0).b) - 0.5) * 0.045;
        from = p + vec3 (0.0, 0.004, 0.0);
        way = normalize (vec3 (way.x + grain.x, -way.y, way.z + grain.y));
    }
    // mist lying among their feet, drifting
    {
        float reach = min (first, 40.0), y1 = uEye.y + rd.y * reach, lying = 0.0;
        LOOP for (int i = 0; i < 3; ++i)
        {
            // (looked at where the ray passes low)
            float k = rd.y < -0.02 ? clamp ((uEye.y - 0.35 - 0.55 * float (i)) / -rd.y, 0.5, reach) : reach * (0.3 + 0.3 * float (i));
            vec3 p = uEye + rd * k;
            lying += (0.25 + 1.6 * smoothstep (0.36, 0.72, TILE (1, p.xz * 0.045 + vec2 (uTime.x * 0.009, uTime.x * 0.004) + 0.3 * float (i), 0.0).r)) * exp (-max (p.y, 0.0) * 0.9) * (1.0 - exp (-k * 0.10));
        }
        float f = 1.0 - exp (-lying * (0.34 + 0.16 * uSound.y));
        c = mix (c, mix (uBeam, all3 (dot (uBeam, all3 (0.33))), 0.35) * (0.040 + 0.085 * uSound.y + 0.04 * uSound.w), f * 0.78);
    }
    // dust that catches the light, rising (worked out once a picture by the processor, not for every point of it)
    LOOP for (int i = 0; i < 22; ++i)
    {
        vec4 one = uSpeck (i);
        if (one.w <= 0.0) break;
        float size = max (0.028, 1.1 * pixelAt (one.z));
        vec2 off = (s - one.xy) * one.z / size;
        float d2 = dot (off, off);
        if (d2 < 10.0) c += mix (all3 (1.0), uAlt, fract (float (i) * 0.618)) * (0.028 / size) * one.w * exp (-d2);
    }
    return vec4 (max (c, all3 (0.0)), 0.0);
}
)CODE";

} // namespace suite::gpu::shaders
