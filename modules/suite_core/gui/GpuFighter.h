// Fighter Jet's world for the graphics card: low through a canyon at dusk, a wingman ahead, seen from the cockpit.
// How high the mountains are is the scene's own rows of the spectrum; the rock itself is unevenness on top of them.
// The figures of the head-up display are drawn over it by the scene.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const fighterWorld = R"CODE(
#define uCells uData[0].zw          /* squares across, rows */
#define uGround uData[8]            /* half its width, z of the first row, the valley's share of the half, the eye's height */
#define uPulses uData[9]            /* where the beats' waves of light are (z; negative: none) */
#define uCam uData[10]              /* lean, x, how far the nose is up, the picture's width / height */
#define uPanel uData[11]            /* the instrument panel's height (/ the picture's), x and y of the wingman's bank, unused */
#define uBad uData[12].xyz
#define uWing uData[13]             /* the wingman: x, y, z, how hard he burns */
/* uTexture0: one point per corner of the squares: height / 16 */

CONSTANT vec3 SUN = vec3 (-0.8240, 0.3400, 0.4530);     // where the light comes from: low, from the left, a little ahead

vec3 amber ()             { return mix (uAlt, vec3 (1.0, 0.30, 0.09), 0.62); }

// the height of the land, and of the music under it
vec2 land (vec2 p, float lod)
{
    float u = mod ((p.x + uGround.x) / (2.0 * uGround.x) * uCells.x, 2.0 * uCells.x);
    u = uCells.x - abs (u - uCells.x);                              // (beyond its edges it goes on, mirrored)
    vec2 g = vec2 (u, clamp (p.y - uGround.y, 0.0, uCells.y - 1.001)), i = floor (g), f = g - i;
    f = f * f * (3.0 - 2.0 * f);
    float a = LOOK (0, (i + f + 0.5) / vec2 (uCells.x + 1.0, uCells.y), 0.0).r * 16.0;
    vec2 q = vec2 (p.x, p.y + uTime.y);
    float ridge = TILE (1, q * vec2 (0.041667, 0.041667), lod).g, rough = TILE (1, q * 0.125, lod + 1.0).g;
    float river = abs (p.x + 1.7 * sin (q.y * 0.104720) + 0.7 * sin (q.y * 0.261799));
    float bed = smoothstep (0.5, 3.2, river);
    return vec2 (a * (0.30 + 1.15 * ridge + 0.42 * (rough - 0.3)) + bed * (0.10 + 0.9 * rough * (0.5 + 0.12 * a)) - 0.10, a);
}

float shadow (vec3 p)
{
    float s = 1.0, t = 0.35;
    LOOP for (int i = 0; i < 8; ++i)
    {
        vec3 q = p + SUN * t;
        s = min (s, 5.0 * (q.y - land (q.xz, 1.0).x) / t);
        if (s < 0.02) break;
        t *= 1.72;
    }
    return clamp (s, 0.0, 1.0);
}

vec3 hazeAt (vec3 rd)
{
    float side = 0.5 + 0.5 * dot (normalize (rd.xz + vec2 (0.0, 1e-4)), normalize (SUN.xz));
    return mix (uBeam * vec3 (0.035, 0.045, 0.110) + vec3 (0.006, 0.014, 0.026), amber() * 0.30 + vec3 (0.010, 0.012, 0.024), pow (side, 4.0)) * (0.80 + 0.30 * uSound.x);
}

vec3 sky (vec3 rd)
{
    float e = max (rd.y, 0.0);
    vec3 h = hazeAt (rd), c = mix (h, uBeam * vec3 (0.008, 0.014, 0.050) + vec3 (0.0010, 0.0030, 0.0090), smoothstep (0.0, 0.40, e));
    c += amber() * 0.42 * exp (-e * 10.0) * pow (0.5 + 0.5 * dot (normalize (rd.xz + vec2 (0.0, 1e-4)), normalize (SUN.xz)), 2.0);
    if (rd.y > 0.01)
    {
        // high thin clouds, lit from below by what is left of the sun
        vec2 q = rd.xz / (rd.y + 0.10);
        q = vec2 (q.x * 0.8 + q.y * 0.3, q.y) * vec2 (0.055, 0.12) + vec2 (uTime.x * 0.0016, uTime.y * 0.0006);
        float n = TILE (1, q, 0.0).r, w = TILE (1, q * vec2 (2.0, 3.0) + 0.3, 0.0).b, cloud = smoothstep (0.50, 0.78, n * 0.7 + w * 0.36);
        c = mix (c, amber() * vec3 (0.62, 0.40, 0.40) * (0.35 + 0.9 * w) + h * 0.4, cloud * 0.75 * smoothstep (0.0, 0.14, e) * exp (-e * 1.4));
        c += vec3 (0.80, 0.90, 1.0) * stars (rd.xy / max (rd.z, 0.05) * 46.0) * smoothstep (0.16, 0.5, e) * (1.0 - cloud) * 0.7;
    }
    return c;
}

// the wingman: a slim jet with two engines.  Local: x to the right, y up, z towards his nose
float jet (vec3 p)
{
    float a = abs (p.x);
    float r = 0.175 * (1.0 - pow (clamp ((p.z - 0.05) / 1.75, 0.0, 1.0), 1.7)) * (1.0 - 0.22 * clamp ((-p.z - 0.6) / 0.9, 0.0, 1.0));
    float d = max (length (vec2 (p.x * 0.82, p.y)) - r, abs (p.z - 0.1) - 1.65) * 0.75;
    d = min (d, max (length (vec2 (a - 0.13, p.y + 0.01)) - 0.115, abs (p.z + 0.85) - 0.75));                               // engines
    d = min (d, length (vec3 (p.x * 1.3, p.y - 0.13, (p.z - 0.72) * 0.34)) - 0.105);                                        // canopy
    d = min (d, max (max (abs (p.y) - 0.016, a - 1.15), max ((p.z - 0.55 + 1.02 * a) * 0.70, -0.88 - 0.05 * a - p.z)));      // wings
    d = min (d, max (max (abs (p.y) - 0.012, a - 0.66), max ((p.z + 0.92 + 0.80 * a) * 0.78, -1.62 - 0.20 * a - p.z)));      // tail planes
    float f = a - 0.26 - 0.32 * p.y;
    d = min (d, max (max (abs (f) - 0.013, max (p.y - 0.58, -p.y)), max ((p.z + 0.62 + 0.85 * p.y) * 0.76, -1.42 - 0.12 * p.y - p.z)));      // fins
    return d;
}

vec3 banked (vec3 v, float way)      { return vec3 (uPanel.y * v.x + way * uPanel.z * v.y, uPanel.y * v.y - way * uPanel.z * v.x, v.z); }

// a short bright stroke in the air between two places in front of us (seen at `slope`)
float stroke (vec2 slope, vec3 a, vec3 b, float size, float last)
{
    if (a.z < 0.3 || b.z < 0.3) return 0.0;
    vec2 p = a.xy / a.z, q = b.xy / b.z, d = p - q;
    float s = clamp (dot (slope - q, d) / max (dot (d, d), 1e-7), 0.0, 1.0), z = mix (b.z, a.z, s);
    if (z > last) return 0.0;
    float off = length (slope - q - d * s) * z, w = max (size, pixelAt (z));
    return size / w * exp (-off * off / (w * w)) * (0.25 + 0.75 * s);
}
)CODE";

static const char* const fighterCockpit = R"CODE(
//------------------------------------------------------------------ inside: the panel, the head-up glass, the canopy's frame
vec4 cockpit (vec2 px)
{
    float A = uCam.w, H = uPanel.x, u = px.x - uLens.x, one = 1.0 / uRes.y, small = min (1.0, A);
    float edgeX = u / (0.5 * A), hump = smoothstep (0.32 * small, 0.15 * small, abs (u));
    float top = 1.0 - H * (0.80 - (0.12 + 0.14 * small) * edgeX * edgeX + (0.09 + 0.11 * small) * hump);
    vec3 c = all3 (0.0);
    float cover = 0.0;
    vec3 lampG = uBeam * (0.10 + 0.05 * uSound.x), dusk = amber();
    // the canopy's frame: an arch we sit under.  As round as it is wide, on two nearly straight legs where the window is
    // taller than that (stretched to the window's height it was a bullet's nose)
    {
        float tall = smoothstep (1.9, 1.0, A), a = A * mix (0.505, 0.468, tall), b = min (1.09, a * 1.06), y0 = mix (-0.07, -0.035, tall) + b;
        vec2 e = vec2 (u / a, min (px.y - y0, 0.0) / b);
        float leg = a + (0.50 * A - a) * clamp ((px.y - y0) / max (1.0 - H - y0, 0.05), 0.0, 1.0);
        float d = px.y < y0 ? (length (e) - 1.0) * min (a, b) : abs (u) - leg, w = 0.017 * min (1.0, 0.45 + 0.55 * A);
        float arch = smoothstep (w + one, w - one, abs (d));
        float round_ = d / w;
        vec3 metal = vec3 (0.010, 0.012, 0.013) + dusk * 0.10 * smoothstep (-0.1, 0.9, round_ * sign (-u) ) * smoothstep (1.0, 0.3, px.y) + uBeam * 0.012 * smoothstep (0.2, 1.0, -round_);
        c = mix (c, metal, arch); cover = max (cover, arch);
    }
    // the head-up glass on its two posts
    {
        float gx = 0.25 * small, gt = max (0.215, 1.0 - H - 3.1 * gx), dx = abs (abs (u) - gx * (1.0 - 0.10 * (px.y - gt)));
        bool within = px.y > gt && px.y < top + 0.02;
        float post = within ? smoothstep (0.0030 + one, 0.0020, dx) : 0.0;
        float lip = abs (u) < gx * 1.002 ? smoothstep (0.0022 + one, 0.0010, abs (px.y - gt - 0.010 * (u / gx) * (u / gx))) : 0.0;
        float frame = max (post, lip * 0.75);
        c = mix (c, vec3 (0.016, 0.018, 0.019) + dusk * 0.05 + uBeam * 0.10 * lip, frame); cover = max (cover, frame);
        float glass = within && abs (u) < gx ? 1.0 : 0.0;
        if (cover < 0.01 && glass > 0.0) { c = uBeam * (0.007 + 0.012 * smoothstep (0.03, 0.0, abs (fract ((u + px.y * 0.35) * 2.1) - 0.5))); cover = -0.10; }       // (a breath of green, nearly clear)
    }
    if (px.y > top - 2.0 * one)
    {
        float in_ = smoothstep (top - one, top + one, px.y), deep = (px.y - top) / max (H, 0.01);
        // the shield over the instruments: stitched black, its rim against the last light
        float grain = TILE (1, px * 5.0, 0.0).a;
        vec3 k = vec3 (0.0060, 0.0065, 0.0070) * (0.6 + 0.8 * grain);
        k += (dusk * (0.16 - 0.10 * edgeX) + hazeAt (vec3 (0.0, 0.0, 1.0)) * 0.3) * exp (-deep * 26.0) * (0.7 + 0.5 * grain);
        float seam = abs (deep - 0.085) * H / one, stitch = step (0.45, fract (u * 46.0));
        k += vec3 (0.05, 0.055, 0.05) * smoothstep (1.3, 0.4, seam) * stitch * smoothstep (0.09, 0.14, H);
        float face = smoothstep (0.215, 0.235, deep);
        if (face > 0.0)
        {
            // the panel in its shade, lit by its own screens
            float y0 = 1.0 - H * 0.62, h = H * 0.56;                                     // the screens' top and height
            vec3 p = vec3 (0.0050, 0.0058, 0.0062) * (0.7 + 0.6 * grain) * smoothstep (0.20, 0.42, deep);
            float wide = min (h * 1.45, 0.27 * A), gapX = 0.5 * wide + min (0.10 * A, h * 0.95);
            LOOP for (int i = -1; i < 2; ++i)
            {
                float w = i == 0 ? min (h * 0.80, 0.16 * A) : wide, cx = float (i) * (0.5 * (min (h * 0.80, 0.16 * A) + wide) + 0.022 * small);
                vec2 q = vec2 ((u - cx) / (0.5 * w), (px.y - y0) / (0.5 * h) - 1.0);          // -1..1 on the screen
                vec2 d2 = (abs (q) - 1.0) * vec2 (0.5 * w, 0.5 * h);
                float d = max (d2.x, d2.y);
                p += lampG * 0.10 * exp (-max (d, 0.0) * 30.0);
                p = mix (p, vec3 (0.013, 0.014, 0.015) + dusk * 0.012 * step (q.y, -0.98), smoothstep (0.010, 0.007, d));       // its frame
                if (d < 0.0)
                {
                    float px1 = one / (0.5 * h);
                    vec3 s = uBeam * 0.010;
                    if (i < 0)
                    {
                        // the 24 bands
                        float n = 24.0, x = (q.x * 0.94 + 1.0) * 0.5 * n, v = bandAt (int (clamp (x, 0.0, n - 1.0))), y = 0.5 - 0.5 * q.y;
                        float bar = step (0.14, fract (x)) * step (fract (x), 0.86) * step (y * 1.10 - 0.05, v) * step (0.05, y) * step (abs (q.x), 0.94);
                        s += mix (uBeam, uAlt, smoothstep (0.55, 0.85, y)) * bar * 0.55 * (0.6 + 0.4 * step (0.25, fract (y * 14.0)));
                    }
                    else if (i > 0)
                    {
                        // the radar: a fan of light sweeping, the mountains' echoes in it
                        vec2 f = vec2 (q.x * w / h, 1.0 - q.y);
                        float rr = length (f) * 0.52, aa = atan2_ (f.x, f.y), beam = sin (uTime.x * 1.9) * 0.95;
                        float in2 = smoothstep (1.0, 0.98, rr) * smoothstep (1.0, 0.97, abs (aa));
                        float after = exp (-abs (aa - beam) * 3.0);
                        float echo = LOOK (0, vec2 ((aa * 1.6 * rr + 0.5), clamp (rr * 0.42, 0.0, 1.0)), 0.0).r * 16.0;
                        s += uBeam * in2 * (0.05 * after + 0.55 * exp (-abs (aa - beam) * 60.0) + 0.42 * smoothstep (1.4, 4.0, echo) * (0.30 + after));
                        s += uBeam * 0.16 * in2 * smoothstep (2.2 * px1, 0.6 * px1, abs (fract (rr * 3.0 + 0.5) - 0.5) / 3.0);
                    }
                    else
                    {
                        // the horizon ball
                        vec2 f = q * vec2 (w / h, 1.0);
                        float cs = cos (-uCam.x), sn = sin (-uCam.x), y = sn * f.x + cs * f.y - uCam.z * 5.0, rr = length (f) / min (w / h, 1.0);
                        vec3 ball = y < 0.0 ? mix (uBeam, vec3 (0.10, 0.35, 0.55), 0.6) * 0.16 : uAlt * 0.09;
                        ball += all3 (0.45) * smoothstep (2.0 * px1, 0.5 * px1, abs (y));
                        ball += all3 (0.16) * smoothstep (1.8 * px1, 0.5 * px1, abs (abs (y) - 0.30)) * step (abs (cs * f.x - sn * f.y), 0.25);
                        s = mix (s, ball, smoothstep (0.92 + px1, 0.92 - px1, rr));
                        s += uAlt * 0.8 * smoothstep (1.8 * px1, 0.6 * px1, abs (f.y)) * step (abs (f.x), 0.42) * step (0.14, abs (f.x));
                    }
                    s += all3 (0.012) * smoothstep (0.2, 0.0, abs (q.x * 0.7 + q.y * 0.5 + 0.55));      // the glass over it
                    if (uTime.w > 0.5) s += uBad * 0.05;
                    p = s * (1.0 - 0.25 * dot (q, q) * 0.5);
                }
            }
            k = mix (k, p, face);
            k += lampG * 0.10 * smoothstep (0.24, 0.215, deep) * smoothstep (0.17, 0.215, deep);
        }
        if (uTime.w > 0.5) k += uBad * 0.06 * exp (-deep * 5.0) * (0.5 + 0.5 * sin (uTime.x * 37.7));
        c = mix (max (cover, 0.0) > 0.0 ? c : all3 (0.0), k, in_);
        cover = max (cover, in_);
    }
    return vec4 (c, cover);
}

vec4 shade (vec2 at)
{
    vec2 px = vec2 (at.x, uRes.y - at.y) / uRes.y;
    vec4 inside = cockpit (px);
    if (inside.w > 0.996) return vec4 (inside.xyz, 0.0);
    vec2 slope = slopeAt (px, uCam.x);
    vec3 rd = normalize (vec3 (slope, 1.0)), ro = vec3 (uCam.y, uGround.w, 0.0);
    // the land: strides that shrink as the ray comes close to it
    float t = 0.4, before = 0.0, gap = 1.0, last = 1e4;
    bool there = false;
    LOOP for (int i = 0; i < 90; ++i)
    {
        vec3 p = ro + rd * t;
        if (t > 95.0 || (p.y > 15.0 && rd.y > 0.0)) break;
        float g = p.y - land (p.xz, 0.0).x;
        if (g < 0.0012 * t + 0.001)
        {
            // (between the last two places)
            t = g < 0.0 ? mix (before, t, gap / max (gap - g, 1e-4)) : t;
            there = true;
            break;
        }
        before = t; gap = g;
        t += clamp (g * 0.46, 0.022 + 0.004 * t, 4.0);
    }
    vec3 c = all3 (0.0);
    float smear = 0.0;
    if (there)
    {
        last = t * rd.z;
        vec3 p = ro + rd * t;
        // which way it faces: heights a little to each side
        float e = 0.07 + 1.6 * pixelAt (t), lod = clamp (log2 (pixelAt (t) * 11.0 + 1e-4), 0.0, 5.0);
        vec3 h = all3 (0.0);
        float music = 0.0;
        LOOP for (int i = 0; i < 3; ++i)
        {
            vec2 one = land (p.xz + (i == 0 ? all2 (0.0) : (i == 1 ? vec2 (e, 0.0) : vec2 (0.0, e))), lod);
            if (i == 0) { h.x = one.x; music = one.y; } else if (i == 1) h.y = one.x; else h.z = one.x;
        }
        vec3 n = normalize (vec3 (h.x - h.y, e, h.x - h.z));
        vec2 q = vec2 (p.x, p.z + uTime.y);
        float fine = TILE (1, q * 0.5, lod + 1.0).a, veins = TILE (1, vec2 (q.x + q.y * 0.3, p.y * 2.5) * 0.125, lod + 1.0).b;
        float water = smoothstep (0.02, -0.03, p.y), flat_ = smoothstep (0.45, 0.80, n.y);
        // green in the valleys, bare rock on the slopes, pale crests
        vec3 rock = mix (vec3 (0.110, 0.085, 0.060), vec3 (0.260, 0.190, 0.120), veins) * (0.65 + 0.7 * fine);
        vec3 grass = mix (vec3 (0.022, 0.060, 0.026), uBeam * vec3 (0.10, 0.085, 0.08), 0.5) * (0.5 + 1.0 * fine);
        vec3 skin = mix (rock, grass, flat_ * smoothstep (5.0, 1.2, p.y));
        skin = mix (skin, vec3 (0.42, 0.36, 0.28) * (0.8 + 0.4 * fine), smoothstep (5.5, 9.0, p.y) * (0.35 + 0.65 * flat_));
        float sun = max (dot (n, SUN), 0.0);
        if (sun > 0.0) sun *= shadow (p + n * 0.05);
        vec3 light = amber() * 5.4 * sun + (uBeam * vec3 (0.10, 0.12, 0.26) + vec3 (0.03, 0.05, 0.10)) * (0.35 + 0.65 * n.y) + amber() * 0.10 * max (-n.x, 0.0);
        light += amber() * 1.4 * uWing.w * exp (-dot (p - ro - uWing.xyz, p - ro - uWing.xyz) * 0.10);
        c = skin * light;
        // the river keeps the sky's light
        if (water > 0.0)
        {
            vec3 r = normalize (vec3 (rd.x + (TILE (1, q * 0.9, lod).b - 0.5) * 0.12, abs (rd.y) + 0.02, rd.z));
            c = mix (c, sky (r) * (0.25 + 0.75 * pow (1.0 - max (-rd.y, 0.0), 4.0)) * 1.3, water);
        }
        // what the jet's own radar draws on the land: height lines, and the beats' waves running towards us
        float wave = 0.0;
        LOOP for (int i = 0; i < 4; ++i) wave = max (wave, uPulses[i] > 0.0 ? 1.0 - abs (uPulses[i] - p.z) / 1.8 : 0.0);
        float step_ = 1.2, f = abs (fract (p.y / step_ + 0.5) - 0.5) * step_, w = pixelAt (t) * max (length (n.xz), 0.25) * 1.2;
        float lines = smoothstep (w + 0.022, 0.4 * w, f) * min (1.0, 0.05 / max (w, 1e-4)) * smoothstep (0.25, 0.5, p.y);
        float side = abs (mod (p.x / uGround.x + 1.0, 4.0) - 2.0), live = bandsAt ((abs (1.0 - side) - uGround.z) / (1.0 - uGround.z));
        c += mix (uBeam, uAlt, smoothstep (2.0, 6.5, p.y)) * lines * (0.08 + 0.55 * live * live + 1.6 * wave);
        // the air between: more of it low down
        float air = 1.0 - exp (-t * (0.0070 + 0.0080 * exp (-max (p.y, 0.0) * 0.7)));
        c = mix (c, hazeAt (rd), air);
        smear = 1.0 / max (t * rd.z, 2.5);
    }
    else c = sky (rd);
    // the wingman
    if (uWing.z > 0.0)
    {
        vec3 o = -uWing.xyz;
        float b = dot (o, rd), k = b * b - dot (o, o) + 3.6;
        if (k > 0.0)
        {
            float s = -b - sqrt (k), far_ = -b + sqrt (k), d = 1.0, px1 = pixelAt (max (s, 1.0));
            vec3 lo = banked (o, 1.0), ld = banked (rd, 1.0);
            LOOP for (int i = 0; i < 44; ++i)
            {
                d = jet (lo + ld * s);
                if (d < 0.5 * px1 || s > far_) break;
                s += max (d, 0.3 * px1);
            }
            if (d < px1 && s * rd.z < last)
            {
                vec3 p = lo + ld * s, n = all3 (0.0);
                LOOP for (int i = 0; i < 4; ++i)
                {
                    vec3 e = vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0, i == 2 || i == 3 ? 1.0 : -1.0) * 0.5773;
                    n += e * jet (p + e * 0.006);
                }
                n = banked (normalize (n), -1.0);
                float seam = smoothstep (0.012, 0.004, abs (fract (p.z * 2.6) - 0.5) * 0.38) * 0.35;
                vec3 body = vec3 (0.105, 0.120, 0.128) * (1.0 - seam);
                vec3 j = body * (amber() * 4.6 * max (dot (n, SUN), 0.0) + (hazeAt (rd) * 1.6 + uBeam * 0.05) * (0.6 + 0.4 * n.y));
                j += hazeAt (reflect (rd, n)) * 0.5 * pow (1.0 - abs (dot (rd, n)), 4.0);
                // the two nozzles, and their lamps
                float hot = p.z < -1.585 ? smoothstep (0.112, 0.075, length (vec2 (abs (p.x) - 0.13, p.y + 0.01))) : 0.0;
                j = mix (j, mix (amber(), vec3 (1.0, 0.86, 0.66), 0.55) * (0.8 + 6.5 * uWing.w), hot);
                float tip = smoothstep (0.06, 0.02, length (vec2 (abs (p.x) - 1.12, (p.z + 0.80) * 0.7)));
                j += (p.x < 0.0 ? uBad : uBeam) * tip * 1.6 * (0.5 + 0.5 * step (0.5, fract (uTime.x * 0.9)));
                c = mix (j, hazeAt (rd), 1.0 - exp (-s * 0.012));
                smear = 0.0; last = s * rd.z;
            }
        }
        // his flames and, when he pulls, the air his wing tips tear
        LOOP for (int i = 0; i < 4; ++i)
        {
            float side = i % 2 == 0 ? 1.0 : -1.0;
            bool flame = i < 2;
            vec3 a = uWing.xyz + banked (flame ? vec3 (0.13 * side, -0.01, -1.60) : vec3 (1.14 * side, 0.0, -0.9), -1.0);
            vec3 b = uWing.xyz + banked (flame ? vec3 (0.13 * side, -0.01, -1.75 - 1.5 * uWing.w) : vec3 (1.14 * side, 0.0, -5.5), -1.0);
            float s = stroke (slope, a, b, flame ? 0.085 : 0.022, flame ? last + 0.3 : last);
            c += flame ? mix (amber(), vec3 (0.45, 0.60, 1.0), 0.25) * s * (0.4 + 3.4 * uWing.w) : all3 (0.30) * s * smoothstep (0.012, 0.05, uCam.z);
        }
    }
    float veil = max (inside.w, 0.0);
    c = inside.w < 0.0 ? c * vec3 (0.93, 0.99, 0.94) + inside.xyz : mix (max (c, all3 (0.0)), inside.xyz, veil);
    return vec4 (c, smear * (1.0 - veil));
}
)CODE";

} // namespace suite::gpu::shaders
