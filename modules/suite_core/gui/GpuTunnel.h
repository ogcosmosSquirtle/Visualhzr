// Dusk's world for the graphics card: a tunnel of dark glass that bends towards the evening light, with a neon tube bent
// around it every few steps: each tube bulges where its band is loud (low at the foot, up both walls to the highs).
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const tunnelWorld = R"CODE(
// (no large numbers here: a card may be less exact with them, each make in its own way.  Tubes, panels and glass come
//  round every 120 steps; where the long bends are is worked out by the processor.)
#define uTravel uData[8]            /* how far we have come (0..120 steps from tube to tube), the turn of the tubes, a wave of light's place, its strength */
#define uBends uData[9]             /* the angles of the three long bends here; the dust's way */
CONSTANT float STEP = 2.2;          /* metres from tube to tube */
CONSTANT float W = 0.00091538;      /* once round in the tunnel's whole length (3120 steps): it ends where it began */

// where the tunnel's middle runs, seen from where we are
vec2 middle (float z)
{
    vec3 o = uBends.xyz, w = o + z * W * vec3 (78.0, 34.0, 62.0);
    vec2 a = vec2 (sin (w.x) * 3.4 + sin (w.y) * 4.0, cos (w.z) * 2.2);
    vec2 b = vec2 (sin (o.x) * 3.4 + sin (o.y) * 4.0, cos (o.z) * 2.2);
    vec2 slope = vec2 (cos (o.x) * 3.4 * W * 78.0 + cos (o.y) * 4.0 * W * 34.0, -sin (o.z) * 2.2 * W * 62.0);
    return a - b - slope * z;                // (we look where it goes from here)
}

float bandRound (float a)                    // the spectrum round the tunnel: 0 the foot, up both sides
{
    float up = abs (fract (a / 6.28318 + 0.25) - 0.5) * 2.0;             // 0 at the top .. 1 at the foot
    return bandsAt (1.0 - up);
}
float radius (float a)        { return 2.1 * (1.0 - 0.30 * bandRound (a)); }          // of a tube of light

vec3 tubeColour (float id)    { float k = mod (id, 3.0); return k < 0.5 ? uBeam : (k < 1.5 ? uAlt : uAccent); }
float tubePower (float id)
{
    float wave = max (0.0, 1.0 - abs (id - uTravel.x - uTravel.z) * 0.55) * uTravel.w;
    return 0.34 + 0.55 * uSound.x + 1.9 * wave;
}

vec3 evening (vec3 rd)
{
    float up = rd.y * 2.2;
    vec3 c = mix (mix (uAccent, vec3 (1.0, 0.62, 0.35), 0.5), mix (uAlt, uDeep, 0.35), smoothstep (-0.1, 0.5, up)) * 0.9;
    return c + vec3 (1.0, 0.75, 0.5) * 1.8 * exp (-dot (rd.xy, rd.xy) * 260.0);
}

// the light of the tubes along a ray: each one crossed at its own place
vec3 tubes (vec3 ro, vec3 rd, float reach, int count, float soft)
{
    vec3 c = all3 (0.0);
    if (rd.z < 0.02) return c;
    float first = 1.0 - fract (uTravel.x + ro.z / STEP), base = floor (uTravel.x + ro.z / STEP) + 1.0;
    LOOP for (int i = 0; i < count; ++i)
    {
        float t = (first + float (i)) * STEP / rd.z;
        if (t > reach + 0.4) break;
        vec3 p = ro + rd * t;
        vec2 q = p.xy - middle (p.z);
        float far = length (q), off = abs (far - radius (atan2_ (q.y, q.x))) , id = base + float (i);
        float size = max (0.035, 0.85 * pixelAt (t)) * soft, thin = 0.035 / max (0.035, 0.85 * pixelAt (t));
        float core = exp (-off * off / (size * size)), halo = 0.020 / (off * off + 0.030);
        c += (mix (tubeColour (id), all3 (1.0), 0.30) * core * 2.3 * thin + tubeColour (id) * halo * 0.085) * tubePower (id) * exp (-t * 0.085);
    }
    return c;
}

vec4 shade (vec2 at)
{
    vec2 slope = slopeAt (vec2 (at.x, uRes.y - at.y) / uRes.y, uTravel.y);
    vec3 rd = normalize (vec3 (slope, 1.0)), ro = vec3 (0.0, 0.0, 0.0);
    // to the wall
    float t = 0.4;
    vec2 q = all2 (0.0);
    LOOP for (int i = 0; i < 56; ++i)
    {
        vec3 p = ro + rd * t;
        q = p.xy - middle (p.z);
        float d = 2.75 - length (q);
        if (d < 0.0008 * t || t > 90.0) break;
        t += d * (0.75 + 0.9 * rd.z);
    }
    vec3 haze = mix (mix (uAccent, uAlt, 0.4), vec3 (1.0, 0.6, 0.4), 0.25) * (0.050 + 0.035 * uSound.x), c = evening (rd);
    float smear = 0.0;
    if (t < 90.0)
    {
        vec3 p = ro + rd * t;
        float a = atan2_ (q.y, q.x), along = p.z + uTravel.x * STEP;
        vec3 n = -normalize (vec3 (q, 0.0));
        // panels of dark glass between ribs of metal
        vec2 cell = vec2 (a / 6.28318 * 24.0, along / STEP * 2.0), f = fract (cell), id = floor (cell);
        id.y = mod (id.y, 240.0);                               // (their pattern comes round a whole number of times in the tunnel's length)
        vec2 edge = min (f, 1.0 - f) * vec2 (6.28318 * 2.75 / 24.0, STEP * 0.5);
        float px = pixelAt (t) / max (abs (dot (rd, n)), 0.05), seam = min (edge.x, edge.y);
        float rib = smoothstep (0.035 + px, 0.030 - px * 0.5, seam), rough_ = TILE (1, vec2 (a * 1.1, along / STEP * 0.35), 0.0).a;
        n = normalize (n + vec3 (0.0, 0.0, 1.0) * (hash2 (id) - 0.5) * 0.05 + vec3 (rough_ - 0.5, 0.0, rough_ - 0.5) * 0.0025);
        // the tubes on both sides of this place light it
        float at_ = along / STEP, k = floor (at_), u = fract (at_), lift = 2.75 - radius (a);
        vec3 near_ = all3 (0.0);
        LOOP for (int i = -1; i < 3; ++i)
        {
            float dz = (float (i) - u) * STEP, d2 = dz * dz + lift * lift;
            near_ += tubeColour (k + float (i)) * tubePower (k + float (i)) * lift / (d2 * sqrt (d2) + 0.05);
        }
        float lvl = bandRound (a);
        vec3 base = mix (vec3 (0.030, 0.026, 0.040), vec3 (0.16, 0.15, 0.18), rib) * (0.6 + 0.8 * rough_);
        c = base * near_ * 0.62;
        // some panels are lit from behind, with their band
        float lamp = step (0.80, hash2 (id + 7.0)) * (1.0 - rib) * smoothstep (0.06, 0.12, seam);
        c += mix (uAlt, uAccent, hash2 (id + 3.0)) * lamp * (0.05 + 1.1 * lvl * lvl);
        // the glass mirrors the tubes further on
        vec3 r = reflect (rd, n);
        float mirror = 0.06 + 0.94 * pow (1.0 - max (dot (-rd, n), 0.0), 5.0);
        c += tubes (p + n * 0.02, r, 60.0, 9, 2.2) * mirror * (1.0 - 0.6 * rib) * 1.1;
        c = mix (c, haze + evening (rd) * 0.35 * smoothstep (14.0, 60.0, t), 1.0 - exp (-t * 0.034));
        smear = 1.0 / max (t * rd.z, 1.2);
    }
    c += tubes (ro, rd, t, 26, 1.0);
    // dust that flies past
    LOOP for (int i = 0; i < 16; ++i)
    {
        float k = float (i), z = 26.0 - mod (hash1 (k + 5.0) * 26.0 + uBends.w, 26.0);
        if (z < 0.5 || z > t * rd.z) continue;
        vec2 w = (vec2 (hash1 (k + 17.0), hash1 (k + 29.0)) - 0.5) * 3.2 + middle (z);
        float size = max (0.012, 1.0 * pixelAt (z)), d = length (slope - w / z) * z;
        c += mix (uBeam, uAlt, hash1 (k + 41.0)) * (0.012 / size) * exp (-d * d / (size * size)) * (0.5 + 1.8 * uSound.z);
    }
    return vec4 (max (c, all3 (0.0)), smear);
}
)CODE";

} // namespace suite::gpu::shaders
