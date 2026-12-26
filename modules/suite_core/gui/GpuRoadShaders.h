// Night Drive's world for the graphics card (see GpuScene.h), and what every world shares: the two languages, the
// glow and the film.  World units are metres: x to the right,
// y up from the road, z ahead of the camera.
// One text for both languages the cards speak: GLSL 1.50 (OpenGL 3.2: Mac, Linux) and HLSL 5.0 (Direct3D 11: Windows).
// What they say differently is behind a name defined twice below; every number a pass needs comes in uData.
#pragma once

namespace suite::gpu::shaders
{

static const char* const glsl = R"CODE(#version 150
#define LOOP
#define CONSTANT const
#define RESULT(T) out T
#define atan2_ atan
#define LOOK(i, uv, lod) textureLod (uTexture##i, uv, lod)
#define TILE(i, uv, lod) textureLod (uTexture##i, uv, lod)
#define FETCH(i, at) texelFetch (uTexture##i, ivec2 (at), 0)
uniform vec4 uData[64];
uniform sampler2D uTexture0, uTexture1, uTexture2;
out vec4 outColour;
vec4 shade (vec2 at);
void main() { outColour = shade (gl_FragCoord.xy); }
)CODE";

static const char* const glslVertex = R"CODE(#version 150
void main()
{
    vec2 p = vec2 (gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    gl_Position = vec4 (p, 0.0, 1.0);
}
)CODE";

// (row 0 of a picture is the first in memory in both: "up" and "down" never enter into it)
static const char* const hlsl = R"CODE(
#define vec2 float2
#define vec3 float3
#define vec4 float4
#define mix lerp
#define fract frac
#define mod(a, b) ((a) - (b) * floor ((a) / (b)))
#define LOOP [loop]
#define CONSTANT static const
#define RESULT(T) out T
#define atan2_ atan2
#define LOOK(i, uv, lod) uTexture##i.SampleLevel (uSmooth, uv, lod)
#define TILE(i, uv, lod) uTexture##i.SampleLevel (uAgain, uv, lod)     /* a picture that repeats (Device::feed) */
#define FETCH(i, at) uTexture##i.Load (int3 (int2 (at), 0))             /* one point as it is, not smoothed */
cbuffer Numbers : register (b0) { float4 uData[64]; };
Texture2D uTexture0 : register (t0);
Texture2D uTexture1 : register (t1);
Texture2D uTexture2 : register (t2);
SamplerState uSmooth : register (s0);
SamplerState uAgain : register (s1);
float4 shade (float2 at);
float4 pixel (float4 at : SV_Position) : SV_Target { return shade (at.xy); }
)CODE";

static const char* const hlslVertex = R"CODE(
float4 corner (uint i : SV_VertexID) : SV_Position { return float4 (i == 1 ? 3.0 : -1.0, i == 2 ? 3.0 : -1.0, 0.0, 1.0); }
)CODE";

static const char* const shared = R"CODE(
vec2 all2 (float a)       { return vec2 (a, a); }
vec3 all3 (float a)       { return vec3 (a, a, a); }
float hash1 (float n)  { n = fract (n * 0.1031); n *= n + 33.33; n *= n + n; return fract (n); }
float hash2 (vec2 p)   { vec3 q = fract (vec3 (p.xyx) * 0.1031); q += dot (q, q.yzx + 33.33); return fract ((q.x + q.y) * q.z); }
)CODE";

static const char* const roadHead = R"CODE(
#define uRes uData[0].xy            /* this pass, in pixels */
#define uNumCars int (uData[0].z)
#define uLens uData[1]              /* centre x, horizon, focal length, lean pivot y (all / height, y down) */
#define uCam uData[2]               /* x, lean, travelled, speed */
#define uTime uData[3]              /* seconds, oncoming traffic, unused, unused */
#define uSound uData[4]             /* level, low, high, beat */
#define uBeam uData[5].xyz
#define uAccent uData[6].xyz
#define uMoon uData[7].xyz          /* direction x, y; radius */
/* 8..23 the cars: x, z, brake, seed (negative: a lorry); 24..39 their paint; 40..45 the 24 bands */

CONSTANT float FAR = 420.0;
CONSTANT vec3 SODIUM = vec3 (1.0, 0.52, 0.17);
CONSTANT vec3 TAIL = vec3 (1.0, 0.055, 0.025);
CONSTANT vec3 HEAD = vec3 (1.0, 0.93, 0.80);

float bandAt (int i)      { return uData[40 + i / 4][i % 4]; }
float vnoise (vec2 p)
{
    vec2 i = floor (p), f = fract (p);
    f = f * f * (3.0 - 2.0 * f);
    return mix (mix (hash2 (i), hash2 (i + vec2 (1, 0)), f.x), mix (hash2 (i + vec2 (0, 1)), hash2 (i + vec2 (1, 1)), f.x), f.y);
}
float fbm (vec2 p)
{
    float v = 0.0, a = 0.5;
    LOOP for (int i = 0; i < 4; ++i) { v += a * vnoise (p); p = p * 2.03 + 17.1; a *= 0.5; }
    return v;
}

//------------------------------------------------------------------ the lights
// lamps of the median: one head over our side, one over the other
vec3 lampPos (int i)      { return vec3 (-6.4, 8.8, 42.0 - mod (uCam.z + 20.0, 42.0) + 42.0 * float (i - 1)); }

vec3 lampLight (vec3 p, vec3 n)
{
    float s = 0.0;
    // the nearest pole and its two neighbours: of the others, more than 60 m away, less than a thousandth arrives
    int near_ = int (clamp (floor ((p.z - lampPos (0).z) / 42.0 + 0.5), 1.0, 4.0));
    LOOP for (int i = 0; i < 3; ++i)
        LOOP for (int k = 0; k < 2; ++k)
        {
            vec3 l = lampPos (near_ + i - 1) - vec3 (4.4 * float (k), 0.0, 0.0) - p;
            float d2 = dot (l, l), d = sqrt (d2);
            float down = max (l.y / d, 0.0);                       // the lamp's own hood
            s += max (dot (n, l) / d, 0.0) * down * down / d2;
        }
    return SODIUM * s * (26.0 + 10.0 * uSound.y);
}

vec3 lampGloss (vec3 p, vec3 r, float tight)
{
    vec3 c = all3 (0.0);
    LOOP for (int i = 0; i < 6; ++i)
        c += SODIUM * pow (max (dot (r, normalize (lampPos (i) - p)), 0.0), tight);
    return c;
}

// our own headlights: a wide low beam with its cut-off, brighter to the kerb side
float headlight (vec3 p)
{
    vec3 q = p - vec3 (uCam.x, 0.62, -1.4);
    if (q.z < 0.5) return 0.0;
    float ax = q.x / q.z, ay = q.y / q.z;
    float cut = smoothstep (0.045 + max (ax, 0.0) * 0.12, -0.03, ay);
    float beam = exp (-ax * ax * 9.0) * cut + 0.035 * exp (-ax * ax * 4.0 - ay * ay * 14.0);
    return beam * 190.0 / (q.z * q.z + 40.0);
}

//------------------------------------------------------------------ sky and city
vec3 skyGlow()            { return mix (SODIUM, uBeam, 0.35); }

vec3 sky (vec3 rd, bool full)
{
    float e = max (rd.y, 0.0);
    vec3 c = mix (vec3 (0.020, 0.013, 0.034), vec3 (0.0012, 0.0020, 0.0060), smoothstep (0.0, 0.42, e));
    vec3 glow = skyGlow();
    c += glow * (0.055 + 0.05 * uSound.y) * exp (-e * 11.0);
    if (! full) return c;
    vec2 slope = rd.xy / max (rd.z, 0.05);
    float cover = 0.0;
    if (rd.y > 0.0 && rd.z > 0.0)
    {
        // low clouds, lit from below by the city
        vec2 q = rd.xz / (rd.y + 0.16) * 0.9 + vec2 (uCam.x * 0.004 + uTime.x * 0.012, uTime.x * 0.02);
        float n = fbm (q * 1.3);
        cover = smoothstep (0.42, 0.78, n);
        c += glow * cover * (0.018 + 0.030 * smoothstep (0.5, 0.9, fbm (q * 2.7 + 5.0))) * exp (-e * 3.2);
        // stars where it is clear
        vec2 g = slope * 90.0, id = floor (g);
        float h = hash2 (id);
        vec2 at = vec2 (hash2 (id + 3.1), hash2 (id + 7.7)) * 0.6 + 0.2;
        float tw = 0.7 + 0.3 * sin (uTime.x * (1.0 + 3.0 * h) + 40.0 * h);
        c += vec3 (0.75, 0.82, 1.0) * step (0.93, h) * smoothstep (0.16, 0.0, length (fract (g) - at)) * tw * (0.08 + 0.75 * pow (hash2 (id + 19.0), 4.0)) * (1.0 - cover) * smoothstep (0.05, 0.25, slope.y);
        // the moon, its face and its halo in the haze
        vec2 m = (slope - uMoon.xy) / uMoon.z;
        float d = length (m);
        float seas = smoothstep (0.42, 0.68, vnoise (m * 1.7 + 9.0)) * 0.5 + 0.22 * vnoise (m * 4.6 + 3.0);
        float round_ = sqrt (max (1.0 - d * d * 0.55, 0.0));
        c = mix (c, vec3 (1.0, 0.93, 0.78) * (0.60 - 0.36 * seas) * round_, smoothstep (1.03, 0.97, d) * (1.0 - 0.55 * cover));
        c += vec3 (0.9, 0.82, 0.66) * 0.055 * exp (-max (d - 1.0, 0.0) * 0.7);
    }
    return c;
}

// the skyline: three rows of towers; the lit windows rise with the 24 bands, low notes on the left
vec3 city (vec3 rd, vec3 behind)
{
    if (rd.z <= 0.05) return behind;
    float u = rd.x / rd.z, y = rd.y / rd.z;
    if (y > 0.22 || y < -0.01) return behind;
    vec3 c = behind;
    float pel = 1.0 / (uRes.y * uLens.z);           // the size of one point of the screen, out there
    LOOP for (int k = 0; k < 3; ++k)
    {
        float fk = float (k);
        float w = 0.034 + 0.012 * fk;
        float x = u + uCam.x * (0.0010 + 0.0016 * fk) + 7.0 * fk;
        float id = floor (x / w), fx = fract (x / w);
        float h1 = hash1 (id + 31.0 * fk), h2 = hash1 (id * 1.7 + 11.0 + fk);
        float height = (0.028 + 0.105 * h1 * h2) * (1.25 - 0.25 * fk);
        height *= mix (1.0, 0.72, step (0.55, abs (fx - 0.5) * 2.0) * step (0.5, h2));      // set-backs
        float gap = 0.04 + 0.10 * h2;
        float inside = clamp ((min (fx - gap, 1.0 - gap * 0.4 - fx) * w) / pel + 0.5, 0.0, 1.0) * clamp ((height - y) / pel + 0.5, 0.0, 1.0);
        if (inside > 0.0)
        {
            vec3 wall = mix (vec3 (0.0065, 0.0060, 0.0110), vec3 (0.0022, 0.0021, 0.0038), fk * 0.5) + skyGlow() * 0.010 * exp (-y * 40.0);
            float nx = 7.0 + floor (4.0 * h1), ny = 210.0;
            vec2 g = vec2 (fx * nx, y * ny), wi = floor (g), wf = fract (g);
            float r = hash2 (wi + id * 13.0 + fk * 71.0);
            float pane = step (0.22, wf.x) * step (wf.x, 0.80) * step (0.25, wf.y) * step (wf.y, 0.75);
            float fine = clamp (uRes.y * uLens.z * w / nx * 0.55 - 0.4, 0.0, 1.0);          // too small to tell apart: their average
            pane = mix (0.29, pane, fine);
            float band = bandAt (int (clamp ((u * 0.62 + 0.5) * 24.0, 0.0, 23.0)));
            float played = smoothstep (0.02, -0.02, y / height - band * 1.05);
            vec3 warm = mix (vec3 (1.0, 0.70, 0.36), vec3 (0.72, 0.84, 1.0), mix (0.22, step (0.78, hash1 (r * 91.0)), fine));
            vec3 tower = wall + warm * pane * mix (0.087, step (0.66, r) * (0.12 + 0.16 * r), fine);
            tower += mix (uBeam, SODIUM, 0.25) * pane * played * mix (0.70, step (0.30, r), fine) * 0.75;
            // the red light on the tall ones
            // the damp air between: the rows behind are paler, and all of it towards the ground
            tower = mix (tower, skyGlow() * (0.050 + 0.03 * uSound.y) + vec3 (0.006, 0.005, 0.010), clamp (0.42 - 0.16 * fk + 0.30 * exp (-y * 34.0) + 0.45 * exp (-max (y, 0.0) * 150.0), 0.0, 0.94));
            c = mix (c, tower, inside);
            c += TAIL * 2.0 * step (0.6, h1 * h2) * smoothstep (0.0035, 0.0, length (vec2 ((fx - 0.5) * w, y - height + 0.002)));
        }
    }
    return c;
}

//------------------------------------------------------------------ cars, as solids
float sdBox (vec3 p, vec3 b, float r)  { vec3 q = abs (p) - b + r; return length (max (q, 0.0)) + min (max (q.x, max (q.y, q.z)), 0.0) - r; }
float sdWheel (vec3 p, float r, float w) { vec2 q = vec2 (length (p.yz) - r, abs (p.x) - w); return min (max (q.x, q.y), 0.0) + length (max (q, 0.0)) - 0.02; }
float smin (float a, float b, float k)  { float h = clamp (0.5 + 0.5 * (b - a) / k, 0.0, 1.0); return mix (b, a, h) - k * h * (1.0 - h); }

// p: x from the middle, y from the road, z from the rear bumper forwards
float sdCar (vec3 p, float seed, bool lorry)
{
    p.x = abs (p.x);
    if (lorry)
    {
        float d = sdBox (p - vec3 (0.0, 2.22, 4.6), vec3 (1.25, 1.52, 4.6), 0.05);
        d = min (d, sdBox (p - vec3 (0.0, 1.75, 10.6), vec3 (1.2, 1.35, 1.0), 0.15));
        d = min (d, sdBox (p - vec3 (0.0, 0.62, 5.0), vec3 (0.45, 0.14, 5.0), 0.03));
        d = min (d, sdBox (p - vec3 (0.0, 0.52, 0.12), vec3 (1.15, 0.09, 0.08), 0.03));
        d = min (d, sdWheel (p - vec3 (0.98, 0.48, 1.4), 0.46, 0.2));
        d = min (d, sdWheel (p - vec3 (0.98, 0.48, 2.6), 0.46, 0.2));
        return min (d, sdWheel (p - vec3 (0.98, 0.48, 10.4), 0.46, 0.2));
    }
    float tall = 0.10 * step (0.62, hash1 (seed + 3.0));                       // some are taller: estates and SUVs
    vec3 b = p;
    b.x *= 1.0 + 0.05 * smoothstep (0.7, 0.0, b.z) + 0.07 * smoothstep (3.4, 4.5, b.z) + 0.05 * smoothstep (0.55, 0.95, b.y);
    float body = sdBox (b - vec3 (0.0, 0.60, 2.22), vec3 (0.93, 0.335 + 0.3 * tall, 2.22), 0.16);
    vec3 c = p - vec3 (0.0, 1.10 + tall, 1.95 + tall);
    float up = clamp ((c.y + 0.3) / 0.62, 0.0, 1.0);
    c.x *= 1.0 + 0.24 * up;
    c.z *= 1.0 + 0.55 * up * (1.0 - 3.0 * tall);
    float cabin = sdBox (c, vec3 (0.80, 0.335 + tall, 1.50), 0.13) * 0.72;
    float d = smin (body, cabin, 0.07);
    // wheels in their arches
    float archA = length (p.yz - vec2 (0.33, 0.86)) - 0.365, archB = length (p.yz - vec2 (0.33, 3.58)) - 0.365;
    d = max (d, -max (min (archA, archB), 0.70 - p.x));
    d = min (d, sdWheel (p - vec3 (0.77, 0.33, 0.86), 0.32, 0.11));
    d = min (d, sdWheel (p - vec3 (0.77, 0.33, 3.58), 0.32, 0.11));
    return min (d, sdBox (p - vec3 (0.98, 1.0, 2.95), vec3 (0.11, 0.07, 0.05), 0.04));
}

vec3 carNormal (vec3 p, float seed, bool lorry)
{
    vec3 n = all3 (0.0);
    LOOP for (int i = 0; i < 4; ++i)
    {
        vec3 e = 0.004 * vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0);
        n += e * sdCar (p + e, seed, lorry);
    }
    return normalize (n);
}
)CODE";

static const char* const roadBody = R"CODE(
//------------------------------------------------------------------ what a ray meets
struct Hit { float t; int what; vec3 n; vec3 q; int id; };       // what: 0 sky, 1 ground, 2 car, 3 barrier, 4 rail, 5 steel, 6 sign

Hit hit (float t, int what, vec3 n, vec3 q, int id)  { Hit h; h.t = t; h.what = what; h.n = n; h.q = q; h.id = id; return h; }

Hit trace (vec3 ro, vec3 rd, int steps)
{
    Hit h = hit (FAR, 0, all3 (0.0), all3 (0.0), -1);
    if (rd.y < -1e-4)
    {
        float t = -ro.y / rd.y;
        if (t < h.t) h = hit (t, 1, vec3 (0, 1, 0), all3 (0.0), -1);
    }
    // the concrete barrier (its face leans back a little) and the guard rail
    if (rd.x < -1e-4)
    {
        float t = (-7.9 - ro.x) / rd.x;
        float y = ro.y + rd.y * t;
        if (t > 0.0 && t < h.t && y < 0.86 && y > 0.0) h = hit (t, 3, normalize (vec3 (1.0, 0.18, 0.0)), all3 (0.0), -1);
    }
    if (rd.x > 1e-4)
    {
        float t = (8.3 - ro.x) / rd.x;
        float y = ro.y + rd.y * t;
        if (t > 0.0 && t < h.t)
        {
            float z = ro.z + rd.z * t + uCam.z;
            if (y > 0.50 && y < 0.82) h = hit (t, 4, normalize (vec3 (-1.0, 1.6 * cos ((y - 0.66) * 19.0), 0.0)), all3 (0.0), -1);
            else if (y > 0.0 && y <= 0.50 && abs (mod (z + 2.0, 4.0) - 2.0) < 0.06) h = hit (t, 5, vec3 (-1, 0, 0), all3 (0.0), -1);
        }
    }
    // lamp posts
    LOOP for (int i = 0; i < 6; ++i)
    {
        vec3 l = lampPos (i);
        vec2 o = ro.xz - vec2 (-8.6, l.z), d = rd.xz;
        float a = dot (d, d), b = dot (o, d), c = dot (o, o) - 0.012, disc = b * b - a * c;
        if (disc > 0.0)
        {
            float t = (-b - sqrt (disc)) / a, y = ro.y + rd.y * t;
            if (t > 0.0 && t < h.t && y > 0.0 && y < 9.0) h = hit (t, 5, normalize (vec3 (o.x + d.x * t, 0.0, o.y + d.y * t)), all3 (0.0), -1);
        }
        // the arms, out to both heads
        if (abs (rd.z) > 1e-4)
        {
            float t = (l.z - ro.z) / rd.z;
            vec3 p = ro + rd * t;
            if (t > 0.0 && t < h.t && abs (p.x + 8.6) < 2.4 && abs (p.y - 9.0 + 0.09 * abs (p.x + 8.6)) < 0.07) h = hit (t, 5, vec3 (0, 0, -1), all3 (0.0), -1);
        }
    }
    // the gantry with its two signs
    {
        float gz = 520.0 - mod (uCam.z + 380.0, 520.0);
        float t = (gz - ro.z) / rd.z;
        vec3 p = ro + rd * t;
        if (t > 0.0 && t < h.t && gz < 300.0)
        {
            LOOP for (int k = 0; k < 2; ++k)
            {
                vec2 s = vec2 (p.x - (k == 0 ? -3.6 : 3.8), p.y - 5.35) / vec2 (2.9, 0.95);
                if (abs (s.x) < 1.0 && abs (s.y) < 1.0) h = hit (t, 6, vec3 (0, 0, -1), vec3 (s * 0.5 + 0.5, float (k)), k);
            }
            float truss = min (abs (p.y - 6.75), abs (p.y - 6.35)) - 0.06;
            truss = min (truss, abs (abs (fract (p.x * 0.8) - 0.5) * 0.9 - (p.y - 6.33)) - 0.035);
            bool beam = p.y > 6.28 && p.y < 6.82 && abs (p.x - 0.1) < 8.9 && truss < 0.0;
            bool leg = (abs (p.x + 8.75) < 0.16 || abs (p.x - 8.95) < 0.16) && p.y > 0.0 && p.y < 6.82;
            if (h.t > t && (beam || leg)) h = hit (t, 5, vec3 (0, 0, -1), all3 (0.0), -1);
        }
    }
    // the traffic: a box around each, then its real shape
    vec3 inv = 1.0 / (rd + all3 (1e-6));
    LOOP for (int i = 0; i < uNumCars; ++i)
    {
        bool lorry = uData[8 + i].w < 0.0;
        float seed = abs (uData[8 + i].w), len = lorry ? 11.8 : 4.5;
        vec3 o = ro - vec3 (uData[8 + i].x, 0.0, uData[8 + i].y);
        vec3 a = (vec3 (lorry ? -1.35 : -1.12, 0.0, -0.05) - o) * inv, b = (vec3 (lorry ? 1.35 : 1.12, lorry ? 3.8 : 1.66, len) - o) * inv;
        vec3 lo = min (a, b), hi = max (a, b);
        float t0 = max (max (max (lo.x, lo.y), lo.z), 0.02), t1 = min (min (min (hi.x, hi.y), hi.z), h.t);
        if (t0 >= t1) continue;
        float t = t0, close = 0.0015 + 0.35 * t0 / (uLens.z * uRes.y);       // (a third of a pixel at that distance)
        LOOP for (int s = 0; s < steps; ++s)
        {
            float d = sdCar (o + rd * t, seed, lorry);
            if (d < close)
            {
                h.t = t; h.what = 2; h.id = i; h.q = o + rd * t;
                h.n = carNormal (h.q, seed, lorry);
                break;
            }
            t += d * 0.9;
            if (t > t1) break;
        }
    }
    return h;
}

// the soft dark patch under every car
float underCars (vec3 p)
{
    float s = 1.0;
    LOOP for (int i = 0; i < uNumCars; ++i)
    {
        bool lorry = uData[8 + i].w < 0.0;
        float len = lorry ? 11.6 : 4.4, w = lorry ? 1.2 : 0.9;
        vec2 q = abs (p.xz - vec2 (uData[8 + i].x, uData[8 + i].y + len * 0.5)) - vec2 (w, len * 0.5);
        float d = length (max (q, 0.0)) + min (max (q.x, q.y), 0.0);
        s *= 1.0 - 0.92 * smoothstep (0.55, -0.35, d);
    }
    return s;
}

// red light the tail lamps throw on the road behind them
vec3 tailWash (vec3 p)
{
    vec3 c = all3 (0.0);
    LOOP for (int i = 0; i < uNumCars; ++i)
    {
        vec3 l = vec3 (uData[8 + i].x, 0.8, uData[8 + i].y) - p;
        if (l.z > 0.0) c += TAIL * (0.35 + 1.9 * uData[8 + i].z) * l.y / (dot (l, l) + 0.6) * smoothstep (0.0, 0.8, l.z);
    }
    return c;
}

vec3 carColour (Hit h, vec3 p, vec3 rd, vec3 lamps, float ours)
{
    vec4 car = uData[8 + h.id];
    bool lorry = car.w < 0.0;
    float seed = abs (car.w);
    vec3 q = h.q, n = h.n;
    vec3 base = uData[24 + h.id].xyz;
    float gloss = 1.0, ax = abs (q.x);
    vec3 glow = all3 (0.0);
    bool rear = n.z < -0.45 && q.z < 1.0;
    float on = 1.0 + 4.5 * car.z;
    if (lorry)
    {
        base = vec3 (0.42, 0.43, 0.45) * (0.75 + 0.25 * hash1 (seed));
        gloss = 0.25;
        if (q.y < 0.72) { base = all3 (0.012); gloss = 0.1; }
        if (rear && q.y > 0.72)
        {
            base *= 1.0 - 0.75 * smoothstep (0.03, 0.01, ax);                                    // the doors, their bars
            base *= 1.0 - 0.5 * smoothstep (0.035, 0.02, abs (ax - 0.62));
            if (q.y < 0.90) base = mix (vec3 (0.55, 0.02, 0.015), all3 (0.7), step (0.5, fract (q.x * 1.7)));
        }
        if (rear && q.y > 0.42 && q.y < 0.62)
        {
            glow = TAIL * on * smoothstep (0.02, 0.0, abs (ax - 0.98) - 0.13);
            if (ax < 0.26) base = vec3 (0.65, 0.55, 0.12);
        }
    }
    else
    {
        float tall = 0.10 * step (0.62, hash1 (seed + 3.0));
        bool wheel = q.y < 0.68 && ax > 0.64 && (abs (q.z - 0.86) < 0.36 || abs (q.z - 3.58) < 0.36);
        bool window = q.y > 0.97 + tall * 1.4 && q.y < 1.38 + 1.7 * tall && n.y < 0.80;
        if (wheel)
        {
            float r = min (length (q.yz - vec2 (0.33, 0.86)), length (q.yz - vec2 (0.33, 3.58)));
            base = r < 0.21 ? all3 (0.25) : all3 (0.010);
            gloss = r < 0.21 ? 0.6 : 0.05;
        }
        else if (window)          { base = vec3 (0.004, 0.005, 0.007); gloss = 1.6; }
        else if (q.y < 0.36)      { base = all3 (0.010); gloss = 0.15; }
        if (rear && ! window)
        {
            // three families of tail lamps: two blocks, two rings, one full-width bar
            float kind = floor (hash1 (seed + 9.0) * 3.0), y = q.y - 0.80 - tall, lamp;
            if (kind < 0.5)      lamp = smoothstep (0.012, 0.0, max (abs (ax - 0.68) - 0.17, abs (y) - 0.055));
            else if (kind < 1.5) lamp = smoothstep (0.012, 0.0, abs (length (vec2 (mod (ax - 0.40, 0.21) - 0.105, y)) - 0.066) - 0.016) * step (0.40, ax) * step (ax, 0.82);
            else                 lamp = smoothstep (0.010, 0.0, max (ax - 0.84, abs (y) - 0.017)) + smoothstep (0.012, 0.0, max (abs (ax - 0.74) - 0.10, abs (y + 0.03) - 0.05));
            base = mix (base, vec3 (0.10, 0.004, 0.003), smoothstep (0.03, 0.0, max (max (ax - 0.86, 0.48 - ax), abs (y) - 0.075)));
            glow = TAIL * min (lamp, 1.0) * on * 1.7;
            if (ax < 0.25 && abs (q.y - 0.56) < 0.055) { base = vec3 (0.55, 0.55, 0.50); gloss = 0.1; glow += all3 (0.07); }     // the plate and its little lamp
            base *= 1.0 - 0.7 * smoothstep (0.012, 0.004, abs (q.y - 0.68)) * step (ax, 0.80);                                 // the boot's edge
        }
        if (n.z < -0.2 && window) glow += TAIL * car.z * 2.6 * smoothstep (0.012, 0.0, max (ax - 0.17, abs (q.y - 1.34 - 1.6 * tall) - 0.012));
    }
    vec3 r = reflect (rd, n);
    float f = 0.04 + 0.96 * pow (1.0 - max (dot (-rd, n), 0.0), 5.0);
    vec3 c = base * (vec3 (0.010, 0.010, 0.016) + lamps + HEAD * ours * max (-n.z, 0.0) * 0.55);
    c += gloss * (f * (sky (r, false) * 3.0) + (0.25 + f) * lampGloss (p, r, 420.0) * 1.6 + f * lampGloss (p, r, 24.0) * 0.12);
    return c + glow;
}

)CODE";

static const char* const roadSurface = R"CODE(
vec3 road (vec3 p, float dist, out float wet)
{
    float wz = p.z + uCam.z;
    vec2 q = vec2 (p.x, wz);
    wet = 0.0;
    float px = dist / (uLens.z * uRes.y);                    // a pixel's size here
    bool ours = p.x > -7.6 && p.x < 7.9;
    bool theirs = p.x < -9.3 && p.x > -24.5;
    if (! ours && ! theirs)
    {
        float g = vnoise (q * 3.0) * 0.6 + vnoise (q * 0.7) * 0.4;
        return p.x > 8.0 ? vec3 (0.020, 0.030, 0.014) * (0.4 + g) : all3 (0.030) * (0.6 + 0.6 * g);
    }
    // asphalt: grain close by, tyre tracks and repairs further out
    float grain = mix (0.5, vnoise (q * 55.0) * 0.6 + vnoise (q * 19.0) * 0.4, clamp (0.05 / px, 0.0, 1.0));
    float lane = (p.x + 7.2) / 3.6, track = abs (abs (fract (lane) - 0.5) - 0.24);
    float worn = smoothstep (0.13, 0.02, track);
    float patches = fbm (q * vec2 (0.42, 0.055));
    vec3 c = vec3 (0.030, 0.030, 0.034) * (0.55 + 0.9 * grain) * (0.85 + 0.35 * patches) * (1.0 - 0.18 * worn);
    // it rained: a film everywhere, water standing in the tracks
    wet = 0.30 + 0.70 * smoothstep (0.40, 0.66, patches * 0.75 + 0.22 * worn);
    // paint: dashes every 12 m (longer the faster we go), solid lines at the edges
    float len = 3.0 + min (3.0, uCam.w * 0.035);
    float paint = 0.0;
    if (ours)
    {
        float soft = max (px * 0.8, 0.006);
        float dx = min (min (abs (p.x), abs (p.x - 3.6)), abs (p.x + 3.6));
        float dash = mod (wz, 12.0);
        float sz = max (px * 6.0, 0.05);
        paint = smoothstep (0.07 + soft, 0.07 - soft, dx) * smoothstep (0.0, sz, dash) * smoothstep (len + sz, len, dash);
        paint += smoothstep (0.09 + soft, 0.09 - soft, min (abs (p.x + 7.2), abs (p.x - 7.4)));
        paint = min (paint, 1.0) * (0.70 + 0.30 * grain);
        // the cat's eyes between the dashes give our own light back
        float eye = length (vec2 (dx, (mod (wz - len - (12.0 - len) * 0.5 + 6.0, 12.0) - 6.0) * 0.25));
        c += HEAD * 2.2 * smoothstep (0.05 + soft, 0.0, eye) * smoothstep (70.0, 12.0, dist) * exp (-pow ((p.x - uCam.x) / max (p.z, 1.0) * 3.0, 2.0));
    }
    c = mix (c, vec3 (0.55, 0.55, 0.50), paint);
    wet *= 1.0 - 0.45 * paint;
    return c;
}

vec3 surface (Hit h, vec3 ro, vec3 rd, out float wet)
{
    wet = 0.0;
    if (h.what == 0) return city (rd, sky (rd, true));
    vec3 p = ro + rd * h.t;
    // (each light in one place: the compilers copy a function into every place that calls it)
    vec3 lamps = lampLight (p, h.n), tails = tailWash (p);
    float ours = headlight (p);
    if (h.what == 2) return carColour (h, p, rd, lamps, ours);
    if (h.what == 1)
    {
        vec3 base = road (p, h.t, wet);
        return base * (vec3 (0.010, 0.010, 0.018) + lamps * 1.15 + HEAD * ours * 1.3 + tails * 1.6) * underCars (p);
    }
    float wz = p.z + uCam.z;
    if (h.what == 3)
    {
        vec3 base = vec3 (0.20, 0.195, 0.185) * (0.6 + 0.5 * fbm (vec2 (wz * 0.7, p.y * 3.0))) * (1.0 - 0.5 * smoothstep (0.05, 0.0, abs (mod (wz, 6.0) - 3.0)));
        base *= 0.55 + 0.45 * smoothstep (0.0, 0.5, p.y);
        vec3 c = base * (vec3 (0.010, 0.010, 0.018) + lamps + HEAD * ours * 0.35 + tails * 0.8);
        float eye = length (vec2 (mod (wz + 4.0, 8.0) - 4.0, p.y - 0.70));
        return c + vec3 (1.0, 0.62, 0.10) * 2.4 * smoothstep (0.07 + h.t * 0.0012, 0.0, eye) * smoothstep (130.0, 20.0, h.t);
    }
    if (h.what == 4)
    {
        vec3 c = vec3 (0.30, 0.31, 0.33) * (vec3 (0.012, 0.012, 0.02) + lamps + HEAD * ours * 0.5 + tails);
        c += (0.10 + 0.5 * pow (1.0 - abs (dot (rd, h.n)), 4.0)) * lampGloss (p, reflect (rd, h.n), 60.0) * 0.5;
        float eye = length (vec2 (mod (wz + 4.0, 8.0) - 4.0, p.y - 0.66));
        return c + vec3 (1.0, 0.10, 0.05) * 2.0 * smoothstep (0.07 + h.t * 0.0012, 0.0, eye) * smoothstep (130.0, 20.0, h.t);
    }
    if (h.what == 6)
    {
        float lod = log2 (max (h.t / (uLens.z * uRes.y) * 130.0, 1.0));             // 130 texels a metre
        vec3 tex = LOOK (0, vec2 (h.q.x, (1.0 - h.q.y + h.q.z) * 0.5), lod).rgb;
        tex *= tex;
        // the sheeting sends our headlights straight back
        return tex * (0.25 + 2.6 * smoothstep (190.0, 25.0, h.t));
    }
    return vec3 (0.10, 0.105, 0.115) * (all3 (0.02) + lamps + HEAD * ours * max (-h.n.z, 0.0) * 0.6);
}

)CODE";

static const char* const roadLights = R"CODE(
//------------------------------------------------------------------ lights as points: their shine in the air and on the wet road
// `m`: seen directly (1) or mirrored by the road (-1).  A streak on wet asphalt is narrow and long.
float spark (vec3 l, vec3 ro, vec2 slope, float m, float size, float len)
{
    vec3 v = vec3 (l.x, m * l.y, l.z) - ro;
    if (v.z < 0.4) return 0.0;
    vec2 d = (slope - v.xy / v.z) * v.z;
    float w = max (size, 1.1 * v.z / (uLens.z * uRes.y));
    float dim = size / w;                                       // smaller than a pixel: fainter, never flickering
    float dy = d.y / (len * v.z + w), far = m > 0.0 ? dot (d, d) / (w * w) : d.x * d.x / (w * w * 1.6) + dy * dy;
    return far > 12.0 ? 0.0 : dim * exp (-far);                 // (nearly every point is beside nearly every light)
}

vec3 lightsOnTheWay (vec3 ro, vec3 rd, float m, float t)
{
    vec2 slope = rd.xy / max (rd.z, 0.02);
    float last = t * rd.z + ro.z;
    vec3 c = all3 (0.0);
    LOOP for (int i = 0; i < uNumCars; ++i)
    {
        bool lorry = uData[8 + i].w < 0.0;
        float z = uData[8 + i].y - 0.03, e = (0.9 + 5.0 * uData[8 + i].z) * smoothstep (205.0, 150.0, z);
        if (z < 0.5 || (m > 0.0 && z > last + 0.3) || (m < 0.0 && z < last)) continue;
        LOOP for (int k = -1; k < 2; k += 2)
        {
            vec3 l = vec3 (uData[8 + i].x + float (k) * (lorry ? 0.98 : 0.70), lorry ? 0.55 : 0.82, z);
            c += TAIL * e * (m > 0.0 ? 0.9 * spark (l, ro, slope, m, 0.11, 0.0) : 1.35 * spark (l, ro, slope, m, 0.17, 0.045));
        }
    }
    LOOP for (int i = 0; i < 6; ++i)
    {
        vec3 l = lampPos (i);
        LOOP for (int k = 0; k < 2; ++k)
        {
            vec3 q = l - vec3 (4.4 * float (k), 0.1, 0.0);
            if (q.z < 1.0 || (m < 0.0 && q.z < last) || (m > 0.0 && q.z > last + 0.5)) continue;
            c += SODIUM * (m > 0.0 ? 7.0 * spark (q, ro, slope, m, 0.26, 0.0) : 0.75 * spark (q, ro, slope, m, 0.36, 0.09));
        }
    }
    // the other carriageway: headlights coming at us, more of them the louder it is
    LOOP for (int i = 0; i < 7; ++i)
    {
        float fi = float (i), r = hash1 (fi + 40.0);
        float show = smoothstep (r * 0.9, r * 0.9 + 0.12, uTime.y);
        if (show <= 0.0) continue;
        float z = 260.0 - mod (uCam.z + uTime.x * (24.0 + 7.0 * r) + 260.0 * hash1 (fi + 77.0), 260.0);
        if ((m > 0.0 && z > last) || z < 3.0) continue;
        float x = r > 0.5 ? -12.6 : -16.4;
        show *= smoothstep (260.0, 200.0, z);
        LOOP for (int k = -1; k < 2; k += 2)
        {
            vec3 l = vec3 (x + 0.66 * float (k), 0.98, z);
            c += HEAD * show * (m > 0.0 ? 4.2 * spark (l, ro, slope, m, 0.14, 0.0) : 0.30 * spark (l, ro, slope, m, 0.25, 0.05));
        }
    }
    return c;
}

// light scattered by the damp air under each lamp, exactly integrated along the ray
vec3 air (vec3 ro, vec3 rd, float t)
{
    float s = 0.0;
    LOOP for (int i = 0; i < 6; ++i)
    {
        vec3 l = lampPos (i) - vec3 (0.0, 0.5, 0.0);
        vec3 q = ro - l;
        float b = dot (rd, q), c = dot (q, q), k = 1.0 / sqrt (max (c - b * b, 0.05));
        float close = k * (atan ((t + b) * k) - atan (b * k));
        float y = ro.y + rd.y * clamp (-b, 0.0, t) - l.y;               // mostly below the head
        s += close * smoothstep (1.2, -2.5, y) * exp (-l.z * 0.006);
    }
    return SODIUM * s * (0.034 + 0.030 * uSound.y);
}

vec4 shade (vec2 at)
{
    // the same lens as the processor's version, leaning about the same point
    vec2 px = vec2 (at.x, uRes.y - at.y) / uRes.y;
    // what is inside the car first: behind it there is nothing to draw
    vec4 inside = cabin (px, at);
    if (inside.w >= 0.996) return vec4 (inside.xyz, 0.0);
    vec2 d = px - vec2 (uLens.x, uLens.w);
    float cs = cos (-uCam.y), sn = sin (-uCam.y);
    px = vec2 (uLens.x, uLens.w) + vec2 (cs * d.x - sn * d.y, sn * d.x + cs * d.y);
    vec3 rd = normalize (vec3 ((px.x - uLens.x) / uLens.z, (uLens.y - px.y) / uLens.z, 1.0));
    vec3 ro = vec3 (uCam.x, 1.25, 0.0);

    // the ray, and once more from wet asphalt
    vec3 haze = mix (vec3 (0.013, 0.010, 0.020), skyGlow() * 0.055, 0.45 + 0.2 * uSound.y);
    Hit h = hit (FAR, 0, all3 (0.0), all3 (0.0), -1);
    vec3 c = all3 (0.0), from = ro, along = rd;
    vec2 q = all2 (0.0), ripple = all2 (0.0);
    float wet = 0.0, mirror = 0.035 + 0.965 * pow (1.0 - max (-rd.y, 0.0), 6.0);
    LOOP for (int bounce = 0; bounce < 2; ++bounce)
    {
        Hit m = trace (from, along, bounce == 0 ? 72 : 24);
        float film;
        vec3 seen = surface (m, from, along, film);
        if (bounce == 1)
        {
            seen = mix (seen, haze, 1.0 - exp (-m.t * 0.006));
            c = c * (1.0 - 0.45 * wet) + seen * mirror * wet * 0.85;
            break;
        }
        h = m; c = seen; wet = film;
        if (h.what != 1 || wet <= 0.0) break;
        vec3 p = ro + rd * h.t;
        q = vec2 (p.x, p.z + uCam.z);
        float close = clamp (14.0 / h.t, 0.0, 1.0);
        ripple = (vec2 (vnoise (q * 9.0), vnoise (q * 9.0 + 31.0)) - 0.5) * 0.035;
        if (close > 0.15) ripple += (vec2 (vnoise (q * 46.0), vnoise (q * 46.0 + 13.0)) - 0.5) * 0.05 * close;       // (further away too fine to be seen)
        vec3 n = normalize (vec3 (ripple.x * 0.5, 1.0, ripple.y) * vec3 (1.25 - wet, 1.0, 1.25 - wet));
        along = reflect (rd, n);
        along.y = abs (along.y) + 1e-3;
        from = p + vec3 (0.0, 0.01, 0.0);
    }
    // the lights: mirrored by the asphalt, or straight
    bool onRoad = h.what == 1;
    vec3 sparks = all3 (0.0);
    if (! onRoad || wet > 0.0)
        sparks = lightsOnTheWay (ro, onRoad ? normalize (rd + vec3 (ripple.x * 0.10, 0.0, 0.0)) : rd, onRoad ? -1.0 : 1.0, h.what == 0 ? FAR : h.t);
    if (onRoad) c += sparks * wet * (0.30 + 0.9 * mirror) * (0.75 + 0.5 * vnoise (q * vec2 (7.0, 1.6)));
    float fog = 1.0 - exp (-max (h.t - 6.0, 0.0) * 0.0062);
    if (h.what != 0) c = mix (c, haze, fog);
    if (! onRoad) c += sparks;
    c += air (ro, rd, min (h.t, 260.0));
    // how much of it smears while the shutter is open: what stands still, by 1 / distance; the sky and the traffic (at our pace) do not
    float still = h.what == 0 || h.what == 2 ? 0.0 : 1.0 / max (h.t * rd.z, 2.2);
    c = mix (max (c, all3 (0.0)), inside.xyz, inside.w);
    return vec4 (c, still * (1.0 - inside.w));
}
)CODE";

/** Halves (or quarters) a picture; the first time only what is bright passes. */
static const char* const shrink = R"CODE(
#define uOut uData[0].xy      /* size of this pass */
#define uTexel uData[0].zw    /* of the source */
#define uCut uData[1].x
vec4 shade (vec2 at)
{
    vec2 uv = at / uOut;
    vec3 c = all3 (0.0);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
        {
            vec3 s = min (LOOK (0, uv + (vec2 (x, y) * 2.0 - 1.0) * uTexel, 0.0).rgb, all3 (12.0));
            float l = max (s.r, max (s.g, s.b));
            c += s * (uCut > 0.0 ? clamp ((l - uCut) / max (l, 1e-3), 0.0, 1.0) : 1.0);
        }
    return vec4 (c * 0.25, 1.0);
}
)CODE";

static const char* const blur = R"CODE(
#define uOut uData[0].xy
#define uStep uData[0].zw
vec4 shade (vec2 at)
{
    vec2 uv = at / uOut;
    vec3 c = LOOK (0, uv, 0.0).rgb * 0.227027;
    c += (LOOK (0, uv + uStep * 1.384615, 0.0).rgb + LOOK (0, uv - uStep * 1.384615, 0.0).rgb) * 0.316216;
    c += (LOOK (0, uv + uStep * 3.230769, 0.0).rgb + LOOK (0, uv - uStep * 3.230769, 0.0).rgb) * 0.070270;
    return vec4 (c, 1.0);
}
)CODE";

/** The film: glow, a little motion blur towards the edges, exposure, vignette, and noise against banding. */
static const char* const film = R"CODE(
#define uOut uData[0].xy
#define uVanish uData[0].zw   /* where what comes at us comes from, 0..1, y down */
#define uLook uData[1]        /* how far we move while the shutter is open, exposure, seconds, beat */
#define uSource uData[2]      /* the size of the picture it comes from; that against this one's */
// between the points of a coarser picture: along the curve through its neighbours, never beyond them (straight from one to
// the next looks out of focus).  By five looks, the card smoothing in each (Catmull-Rom)
vec3 sharp (vec2 uv)
{
    vec2 p = uv * uSource.xy, c = floor (p - 0.5) + 0.5, f = p - c;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2, m = (c + w2 / w12) / uSource.xy, a = (c - 1.0) / uSource.xy, b = (c + 2.0) / uSource.xy;
    vec3 s = LOOK (0, m, 0.0).rgb * w12.x * w12.y;
    s += LOOK (0, vec2 (m.x, a.y), 0.0).rgb * w12.x * w0.y + LOOK (0, vec2 (a.x, m.y), 0.0).rgb * w0.x * w12.y;
    s += LOOK (0, vec2 (b.x, m.y), 0.0).rgb * w3.x * w12.y + LOOK (0, vec2 (m.x, b.y), 0.0).rgb * w12.x * w3.y;
    s /= w12.x * w12.y + w12.x * w0.y + w0.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    vec2 t = 1.0 / uSource.xy, o = c / uSource.xy;
    vec3 n0 = LOOK (0, o, 0.0).rgb, n1 = LOOK (0, o + vec2 (t.x, 0.0), 0.0).rgb, n2 = LOOK (0, o + vec2 (0.0, t.y), 0.0).rgb, n3 = LOOK (0, o + t, 0.0).rgb;
    return clamp (s, min (min (n0, n1), min (n2, n3)), max (max (n0, n1), max (n2, n3)));
}
vec3 curve (vec3 x)   { return clamp ((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
vec4 shade (vec2 at)
{
    // rows are read back from the top
    vec2 place = at / uOut;
    vec2 uv = vec2 (place.x, 1.0 - place.y);
    vec2 v = vec2 (uVanish.x, 1.0 - uVanish.y);
    vec2 away = uv - v;
    vec4 here = LOOK (0, uv, 0.0);
    vec2 stride = away * min (here.a * uLook.x, 0.30);
    vec3 c = here.rgb;
    if (uSource.z < 0.97 && length (stride * uOut) <= 3.0) c = sharp (uv);
    if (length (stride * uOut) > 1.0)
    {
        float jitter = hash2 (at + fract (uLook.z) * 61.0) - 0.5, n = 1.0;
        for (int i = 0; i < 8; ++i)
        {
            vec4 s = LOOK (0, uv + stride * ((float (i) + jitter) / 7.0 - 0.5), 0.0);
            float w = step (0.0001, s.a);                  // (a car or the sky does not smear into the road)
            c += s.rgb * w; n += w;
        }
        c /= n;
    }
    c += LOOK (1, uv, 0.0).rgb * 0.38 + LOOK (2, uv, 0.0).rgb * (0.42 + 0.14 * uLook.w);
    c = curve (c * uLook.y);
    c = pow (c, all3 (1.0 / 2.2));
    vec2 q = place - 0.5;
    c *= 1.0 - 0.42 * dot (q, q);
    c += (hash2 (at + 17.0 + fract (uLook.z * 7.0) * 113.0) - 0.5) * (1.6 / 255.0);
    return vec4 (c, 1.0);
}
)CODE";

} // namespace suite::gpu::shaders
