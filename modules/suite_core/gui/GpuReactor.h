// Rust's world for the graphics card: the reactor of the processor's version (the same places, so that its lightning and
// its instruments lie right over it) with real depth: riveted plates, the heavy ring with an element for every band,
// electrodes whose shadows run outwards, turning rings, and the core as burning gas that lights it all.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const reactorWorld = R"CODE(
#define uMiddle uData[8]            /* the core's place on the picture (/ height, y down); a unit's size there; the eye's distance from the wall */
#define uEye uData[9]               /* the eye's place (in units, from the core), the core's radius, its heat */
#define uTurns uData[10]            /* the turning rings: three angles, and the beat's push */
#define uRods uData[11]             /* fuel rods: how far from the middle they begin and end, their foot and top (0: none) */
#define uRodsTall uData[12]         /* ...and in a tall window: left, right, foot, top (all in units from the core, y up) */
#define uSteel uData[13].xyz
#define uRing uData[14]             /* the ring: inner and outer radius, the electrodes' tips, the flange around it */
#define uPulse(i) uData[15 + (i) / 4][(i) % 4]     /* 15 .. 23: how loud it was, from now (0) back (35) */
CONSTANT float CORE = 0.20;         /* how far the core floats before the wall */
CONSTANT float DEEP = 0.085;        /* the shaft's floor, behind it */
CONSTANT float BLOCK = 0.052;       /* a side of a block on that floor */

vec3 glowing (float v)              // an element's light: from nothing over red to nearly white
{
    v = clamp (v, 0.0, 1.0);
    return mix (uAccent * v * 0.9, mix (uBeam, all3 (1.0), 0.10) * 1.75 * v, smoothstep (0.35, 1.0, v));
}

float ridge (float x, float w)      { return smoothstep (w, 0.0, abs (x)); }

CONSTANT vec2 PLATE = vec2 (0.52, 0.34);
vec2 plateOf (vec2 p)               // which plate this is on
{
    float row = floor (p.y / PLATE.y);
    return vec2 (floor ((p.x + mod (row, 2.0) * PLATE.x * 0.5) / PLATE.x), row);
}

// the wall: how far it stands out, plates with seams and rivets; around the ring the flange with its bolts
float plates (vec2 p, vec2 fromCore, float px)
{
    float far = length (fromCore), dents = 0.007 * TILE (1, p * 0.9, 0.0).r;
    if (far < uRing.w)
    {
        float turn = atan2_ (fromCore.y, fromCore.x) * 5.092958, on = (turn - floor (turn + 0.5)) * far / 5.092958, out_ = far - 0.5 * (uRing.y + uRing.w) - 0.001, b2 = on * on + out_ * out_;
        return dents + 0.016 * smoothstep (0.0, 0.003 + px, uRing.w - far) + (b2 < 0.0000774 ? sqrt (0.0000774 - b2) * 1.2 : 0.0);
    }
    vec2 size = PLATE;
    float row = floor (p.y / size.y);
    vec2 q = vec2 (p.x + mod (row, 2.0) * size.x * 0.5, p.y), f = fract (q / size) * size, e = min (f, size - f);
    float edge = min (e.x, e.y), h = 0.007 * smoothstep (0.0, 0.006 + px, edge) + dents;
    // rivets along the edges
    vec2 along = e.y < e.x ? vec2 (f.x, e.y) : vec2 (f.y, e.x);
    vec2 d = vec2 (mod (along.x, 0.062) - 0.031, along.y - 0.026);
    float r2 = dot (d, d), R = 0.0085;
    return h + (r2 < R * R ? sqrt (R * R - r2) : 0.0);
}

float ringShape (vec3 p)
{
    // a round, heavy tube around the core, with a slot along its front
    float mid = 0.5 * (uRing.x + uRing.y), w = 0.5 * (uRing.y - uRing.x);
    vec2 q = vec2 (length (p.xy) - mid, p.z - 0.012);
    return max (length (q) - w, -max (abs (q.x) - w * 0.40, w * 0.52 - q.y));
}

float tips (vec3 p)
{
    // six electrodes: one of them, turned to where we are
    float a = atan2_ (p.y, p.x) - 0.523599, s = 1.047198;
    a = a - s * floor (a / s + 0.5);
    float r = length (p.xy);
    vec3 q = vec3 (cos (a) * r, sin (a) * r, p.z);
    // from the ring outwards and up to the core's height, thinner and thinner
    vec3 foot = vec3 (uRing.x + 0.015, 0.0, 0.03), tip = vec3 (uRing.z, 0.0, CORE), d = tip - foot;
    float k = clamp (dot (q - foot, d) / dot (d, d), 0.0, 1.0);
    float wide = mix (0.030, 0.006, k) + 0.007 * (step (abs (k - 0.38), 0.05) + step (abs (k - 0.10), 0.06));
    return length (q - foot - d * k) - wide;
}

float turning (vec3 p, float a, float b, float R, float w)
{
    // a thin ring around the core, turned about two axes
    p.z -= CORE;
    float ca = cos (a), sa = sin (a), cb = cos (b), sb = sin (b);
    p = vec3 (p.x, ca * p.y - sa * p.z, sa * p.y + ca * p.z);
    p = vec3 (cb * p.x + sb * p.z, p.y, cb * p.z - sb * p.x);
    return length (vec2 (length (p.xy) - R, p.z)) - w;
}

vec2 machine (vec3 p)               // the nearest thing before the wall, and what it is: 1 ring, 2 electrode, 3..5 the turning rings
{
    vec2 best = vec2 (ringShape (p), 1.0);
    float t = tips (p);
    if (t < best.x) best = vec2 (t, 2.0);
    float size = 1.0 + uTurns.w * 0.10;
    t = turning (p, uTurns.x, 1.15, 0.245 * size, 0.0042); if (t < best.x) best = vec2 (t, 3.0);
    t = turning (p, 0.7, uTurns.y, 0.205 * size, 0.0036); if (t < best.x) best = vec2 (t, 4.0);
    t = turning (p, uTurns.z, uTurns.z * 0.5, 0.166 * size, 0.0032); if (t < best.x) best = vec2 (t, 5.0);
    return best;
}

float bandOnRing (vec2 p)           // 0 the foot (low) .. 1 the top (high), on both sides
{
    return 1.0 - abs (atan2_ (p.x, p.y)) / 3.14159;
}

// the core's own light where it is not in the shade of the ring or the electrodes
vec3 coreLight (vec3 p, vec3 n, out float seen)
{
    vec3 l = vec3 (0.0, 0.0, CORE) - p;
    float d2 = dot (l, l), d = sqrt (d2);
    l /= d;
    seen = 1.0;
    float t = 0.012;
    LOOP for (int i = 0; i < 14; ++i)
    {
        vec3 q = p + l * t;
        float h = min (ringShape (q), tips (q));
        seen = min (seen, 0.5 + 0.5 * h / (0.05 * t + 0.002));
        t += clamp (h, 0.012, 0.08);
        if (seen < 0.0 || t > d - uEye.z) break;
    }
    seen = smoothstep (0.0, 1.0, clamp (seen, 0.0, 1.0));
    return mix (uAccent, uBeam, 0.55) * uEye.w * seen * max (dot (n, l), 0.0) * 0.066 / (d2 + 0.02);
}

// what the ring's elements add close to them
vec3 ringLight (vec3 p, vec3 n)
{
    float mid = 0.5 * (uRing.x + uRing.y), r = length (p.xy), off = r - mid;
    float lvl = bandsAt (bandOnRing (p.xy));
    return glowing (lvl) * 0.0016 / (off * off + (0.05 - p.z) * (0.05 - p.z) + 0.0016) * (0.4 + 0.6 * n.z);
}

vec3 metal (vec3 base, float rusty, vec3 p, vec3 n, vec3 rd)
{
    float seen;
    vec3 core = coreLight (p, n, seen), l = normalize (vec3 (0.0, 0.0, CORE) - p), h = normalize (l - rd);
    vec3 lamp = mix (uAlt, all3 (1.0), 0.45) * max (dot (n, normalize (vec3 (-0.55, 0.75, 0.6))), 0.0) * 0.17;        // a weak lamp, up on the left
    vec3 c = base * (core + ringLight (p, n) + lamp + all3 (0.012));
    float d2 = dot (vec3 (0.0, 0.0, CORE) - p, vec3 (0.0, 0.0, CORE) - p);
    c += mix (uAccent, uBeam, 0.7) * uEye.w * seen * pow (max (dot (n, h), 0.0), mix (70.0, 14.0, rusty)) * (1.0 - 0.85 * rusty) * 0.055 / (d2 + 0.03);
    return c;
}

vec3 rod (vec2 p, float lvl, float y, float w)
{
    // one fuel rod from the front: a tube of glass, the burning part up to its level
    float x = p.x / w, round_ = sqrt (max (1.0 - x * x, 0.0));
    vec3 c = all3 (0.012) + mix (uAlt, all3 (1.0), 0.5) * 0.10 * smoothstep (0.18, 0.0, abs (x + 0.55));
    float lit = smoothstep (0.012, -0.012, y - lvl);
    vec3 fire = glowing (0.38 + 0.62 * lvl * (0.55 + 0.45 * clamp (y / max (lvl, 0.02), 0.0, 1.0)));
    c += fire * lit * (0.25 + 0.75 * round_) * (0.85 + 0.3 * TILE (1, vec2 (p.x * 2.0, p.y * 1.2 - uTime.x * 0.12), 0.0).b);
    c += mix (uBeam, all3 (1.0), 0.6) * 2.2 * lvl * exp (-abs (y - lvl) * 90.0);
    return c;
}

vec4 shade (vec2 at)
{
    vec2 s = (vec2 (at.x, uRes.y - at.y) / uRes.y - uMiddle.xy) * vec2 (1.0, -1.0) / uMiddle.z;        // on the wall, in units from the core
    vec3 ro = vec3 (uEye.xy, uMiddle.w), rd = normalize (vec3 (s, 0.0) - ro);
    float px = 1.0 / (uMiddle.z * uRes.y), wall = -ro.z / rd.z;
    // what stands before the wall
    float t = (0.44 - ro.z) / rd.z, what = 0.0;
    vec2 near_ = (ro + rd * t).xy;
    if (length (near_) < uRing.y + 0.09)
        LOOP for (int i = 0; i < 64; ++i)
        {
            vec2 h = machine (ro + rd * t);
            if (h.x < px * 0.5) { what = h.y; break; }
            t += h.x * 0.9;
            if (t > wall) break;
        }
    vec3 c, p = ro + rd * (what > 0.5 ? t : wall);
    if (what > 0.5)
    {
        vec3 n = all3 (0.0);
        LOOP for (int i = 0; i < 4; ++i)
        {
            vec3 e = 0.0012 * vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0);
            n += e * machine (p + e).x;
        }
        n = normalize (n);
        float grain = TILE (1, p.xy * 2.1 + p.z, 0.0).b, rusty = smoothstep (0.42, 0.62, TILE (1, p.xy * 0.8 + 0.3, 0.0).r);
        if (what < 1.5)
        {
            c = metal (mix (uSteel * 1.5, vec3 (0.22, 0.085, 0.030), rusty * 0.8) * (0.5 + grain), rusty, p, n, rd);
            // in the slot: the elements, one for each band on both sides
            float mid = 0.5 * (uRing.x + uRing.y), w = 0.5 * (uRing.y - uRing.x), m = bandOnRing (p.xy) * 24.0;
            if (abs (length (p.xy) - mid) < w * 0.42)
            {
                float lvl = bandAt (int (min (m, 23.0))), gap = smoothstep (0.06, 0.12, min (fract (m), 1.0 - fract (m)));
                c = all3 (0.006) + (glowing (lvl) * 1.15 + uAccent * 0.012) * gap * (0.75 + 0.5 * grain);
            }
        }
        else if (what < 2.5)
        {
            c = metal (uSteel * 3.0 * (0.6 + 0.8 * grain), 0.25, p, n, rd);
            float hot = smoothstep (uRing.z + 0.045, uRing.z - 0.01, length (p.xy));
            c += mix (uAlt, all3 (1.0), 0.4) * hot * (0.5 + 1.6 * uSound.z);
        }
        else
        {
            vec3 own = what < 3.5 ? uBeam : (what < 4.5 ? uAlt : uAccent);
            c = own * (0.42 + 0.9 * uSound.w) + metal (all3 (0.3), 0.0, p, n, rd);
        }
    }
    else
    {
        float inner = uRing.x * 0.985;
        if (length (p.xy) < inner)
        {
            // the shaft inside the ring: down to its floor, laid with the blocks over the fuel, or to its side
            vec3 q = ro + rd * ((-DEEP - ro.z) / rd.z);
            float grainy = TILE (1, q.xy * 2.6, 0.0).a;
            if (length (q.xy) < inner)
            {
                vec2 id = floor (q.xy / BLOCK + 0.5), f = q.xy / BLOCK - id, a = abs (f);
                float own = hash2 (id + 40.0), coat = hash2 (id * 1.7 + 11.0), edge = 0.5 - max (a.x, a.y) - 0.045, soft = px / BLOCK;
                bool one = length (id) * BLOCK < inner - 0.62 * BLOCK && edge > 0.0;
                float shut = 0.22 + 0.78 * smoothstep (0.0, 0.10, inner - length (q.xy));
                if (one)
                {
                    vec3 n = vec3 (0.0, 0.0, 1.0);
                    float slope = smoothstep (0.12 + soft, 0.12 - soft, edge), r = length (f), rim = smoothstep (0.06 + soft, 0.03, abs (r - 0.27));
                    n.xy += (a.x > a.y ? vec2 (sign (f.x), 0.0) : vec2 (0.0, sign (f.y))) * slope * 0.9 + f / max (r, 0.01) * rim * 0.7;
                    n = normalize (n + vec3 (TILE (1, q.xy * 0.9, 0.0).rb - 0.5, 0.0) * 0.12);
                    vec3 skin = coat < 0.62 ? uSteel * 1.5 : (coat < 0.72 ? vec3 (0.075, 0.088, 0.080) : (coat < 0.82 ? vec3 (0.27, 0.150, 0.036) : (coat < 0.91 ? vec3 (0.075, 0.115, 0.150) : vec3 (0.20, 0.050, 0.022))));
                    float rusty = clamp ((TILE (1, q.xy * 0.8 + 0.3, 0.0).r - 0.40) * 3.4, 0.0, 1.0);
                    skin = mix (skin, vec3 (0.24, 0.085, 0.028), rusty * 0.8) * (0.75 + 0.55 * own) * (0.45 + 1.1 * grainy);
                    c = metal (skin * 1.5, rusty, vec3 (q.xy, 0.0), n, rd) * shut;
                    // each beat leaves the core and runs outwards over them
                    float at_ = clamp (length (id) * BLOCK / inner, 0.0, 1.0) * 35.0, v = mix (uPulse (int (at_)), uPulse (min (int (at_) + 1, 35)), fract (at_)) * (0.62 + 0.55 * own);
                    c += glowing (0.30 + 0.70 * v) * v * (0.30 + 0.9 * smoothstep (0.24, 0.16, r)) * (1.0 - 0.6 * slope) * 0.9;
                }
                else c = metal (uSteel * 0.35 * (0.5 + grainy), 0.5, vec3 (q.xy, 0.0), vec3 (0.0, 0.0, 1.0), rd) * shut;
            }
            else
            {
                float qa = dot (rd.xy, rd.xy), qb = dot (ro.xy, rd.xy), qc = dot (ro.xy, ro.xy) - inner * inner, k = (-qb + sqrt (max (qb * qb - qa * qc, 0.0))) / max (qa, 1e-5);
                vec3 u = ro + rd * k;
                c = metal (uSteel * 1.2 * (0.5 + TILE (1, vec2 (atan2_ (u.y, u.x) * 2.0, u.z * 3.0), 0.0).a), 0.4, vec3 (u.xy * 0.99, u.z), vec3 (-normalize (u.xy), 0.0), rd) * smoothstep (-DEEP * 1.1, 0.0, u.z);
            }
        }
        else
        {
        // the wall
        vec2 w = p.xy + vec2 (17.0, 11.0);
        float e = max (px, 0.0010), h0 = plates (w, p.xy, px), hx = plates (w + vec2 (e, 0.0), p.xy + vec2 (e, 0.0), px), hy = plates (w + vec2 (0.0, e), p.xy + vec2 (0.0, e), px);
        vec3 n = normalize (vec3 (h0 - hx, h0 - hy, e));
        float patch_ = TILE (1, w * 0.55, 0.0).r, run = TILE (1, vec2 (w.x * 1.6, w.y * 0.11), 0.0).b, grain = TILE (1, w * 2.6, 0.0).a;
        float rusty = clamp ((patch_ * 0.9 + run * 0.9 - 0.80) * 4.2, 0.0, 1.0), loose = clamp ((patch_ * run - 0.24) * 14.0, 0.0, 1.0);
        // no two plates alike, some once painted
        bool flange = length (p.xy) < uRing.w;
        vec2 id = plateOf (w);
        float own = flange ? 0.6 : hash2 (id + 3.0), coat = flange ? 0.0 : hash2 (id * 1.3 + 9.0);
        vec3 skin = coat < 0.60 ? uSteel * 1.35 + vec3 (0.010, 0.014, 0.018) : (coat < 0.80 ? vec3 (0.070, 0.085, 0.078) : vec3 (0.095, 0.088, 0.045));
        vec3 base = mix (skin, vec3 (0.30, 0.095, 0.026), rusty * (0.80 + 0.35 * own)) * (0.70 + 0.55 * own);
        base = mix (base, vec3 (0.52, 0.22, 0.055), loose * 0.7) * (0.45 + 1.1 * grain);
        c = metal (base * 1.5, rusty, vec3 (p.xy, 0.0), n, rd);
        // the flange stands on it, and the corners of the room are dark
        if (! flange) c *= 0.30 + 0.70 * smoothstep (0.0, 0.07, length (p.xy) - uRing.w);
        vec2 corner = at / uRes.xy * 2.0 - 1.0;
        c *= 1.0 - 0.50 * smoothstep (0.62, 1.37, length (corner));
        }
    }

    // fuel rods, where there is room for them: before the wall, their light on it
    vec4 box = uRods.y > 0.0 ? vec4 (sign (s.x) > 0.0 ? uRods.x : -uRods.y, sign (s.x) > 0.0 ? uRods.y : -uRods.x, uRods.zw) : uRodsTall;
    if (box.y != 0.0 || box.x != 0.0)
    {
        float many = uRods.y > 0.0 ? 12.0 : 24.0, first = uRods.y > 0.0 && s.x > 0.0 ? 12.0 : 0.0, pitch = (box.y - box.x) / many;
        float m = (s.x - box.x) / pitch, y = (s.y - box.z) / max (box.w - box.z, 0.01), cap = 0.030;
        if (m > -0.8 && m < many + 0.8 && y > -0.4 && y < 1.4)
        {
            float i = clamp (floor (m), 0.0, many - 1.0), lvl = bandAt (int (first + i));
            float wide = min (pitch * 0.34, 0.075), x = (m - i - 0.5) * pitch;
            bool rail = s.y > box.w - cap || s.y < box.z + cap;
            if (what < 0.5)
            {
                // the light of the nearest three
                LOOP for (int k = -1; k < 2; ++k)
                {
                    float j = i + float (k);
                    if (j < 0.0 || j > many - 1.0) continue;
                    float l = bandAt (int (first + j)), dx = (m - j - 0.5) * pitch, dy = max (max (y - l, -y), 0.0) * (box.w - box.z);
                    c += glowing (l) * 0.0011 / (dx * dx + dy * dy + 0.004) * 0.35;
                }
            }
            if (m > 0.0 && m < many && y > 0.0 && y < 1.0)
            {
                if (rail)
                {
                    float v = s.y > box.w - cap ? (s.y - box.w + cap) / cap : (s.y - box.z) / cap;
                    c = metal (uSteel * 2.6 * (0.6 + 0.8 * TILE (1, s * 1.7, 0.0).a), 0.3, vec3 (s, 0.06), normalize (vec3 (0.0, v * 2.0 - 1.0, 0.9)), rd) + uSteel * 0.10 * v;
                }
                else if (abs (x) < wide) c = rod (vec2 (x + i * 0.37, s.y), lvl, (s.y - box.z - cap) / max (box.w - box.z - 2.0 * cap, 0.01), wide);
                else c *= 0.55;
            }
        }
    }

    // the core: gas that burns, looked through step by step
    {
        vec3 m = vec3 (0.0, 0.0, CORE), o = ro - m;
        float R = uEye.z * 2.3, b = dot (o, rd), q = b * b - dot (o, o) + R * R;
        if (q > 0.0)
        {
            q = sqrt (q);
            float from = -b - q, to = min (-b + q, what > 0.5 ? t : wall), len = (to - from) / 22.0, thick = 0.0;
            float jitter = hash2 (at + fract (uTime.x) * 53.0);
            vec3 fire = all3 (0.0);
            LOOP for (int i = 0; i < 22; ++i)
            {
                float k = from + (float (i) + jitter) * len;
                if (k > to) break;
                vec3 u = (o + rd * k) / uEye.z;
                float far = length (u), swirl = 1.0 / (0.4 + far);
                float a = TILE (1, u.xy * 0.062 + u.z * vec2 (0.035, 0.026) + vec2 (u.y, -u.x) * swirl * 0.050 + vec2 (uTime.x * 0.031, -uTime.x * 0.023), 0.0).b;
                float d = TILE (1, u.yx * 0.125 + u.z * vec2 (-0.050, 0.070) - vec2 (uTime.x * 0.052, uTime.x * 0.040), 0.0).b;
                float dense = clamp (1.10 - far * 0.80 + (a + d - 1.0) * (1.6 + 2.6 * far), 0.0, 1.0) * smoothstep (2.3, 1.6, far);
                dense *= dense * len / uEye.z * 4.2;
                float hot = clamp (1.02 - far * 0.60 + (a + d - 1.0) * 1.9, 0.0, 1.0);
                fire += (1.0 - thick) * dense * mix (uAccent * 0.40, mix (uBeam, all3 (1.0), 0.75 * smoothstep (0.70, 1.0, hot)) * 1.45, smoothstep (0.30, 0.95, hot));
                thick += (1.0 - thick) * min (dense, 1.0);
            }
            c = c * (1.0 - 0.85 * thick) + fire * (0.72 + 0.30 * uEye.w);
        }
        // its light in the damp air
        float k = clamp (-b, 0.0, wall), d = length (o + rd * k);
        c += mix (uAccent, uBeam, 0.35) * uEye.w * 0.0026 / (d * d + 0.012);
    }
    // steam that drifts up before it all
    float fog = TILE (1, s * vec2 (0.21, 0.16) + vec2 (uTime.x * 0.006, -uTime.x * 0.021), 0.0).r * TILE (1, s * 0.37 + vec2 (-uTime.x * 0.009, -uTime.x * 0.034), 0.0).b;
    c += (mix (uAccent, uBeam, 0.6) * uEye.w * 0.05 / (dot (s, s) + 0.12) + uAlt * 0.02) * smoothstep (0.18, 0.46, fog) * 0.55;
    return vec4 (max (c, all3 (0.0)), 0.0);
}
)CODE";

} // namespace suite::gpu::shaders
