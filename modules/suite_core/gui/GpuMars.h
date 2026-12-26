// Rust's world for the graphics card: Mars, where everything is rust, at the end of the day (the sky is blue only where
// the sun goes down).  A small rover crosses the plain, and on the horizon two machines hold a portal open (GpuGate.h).
// The rover and the stones are described once, here: the processor's version, where giants show the spectrum instead of the
// portal, shows pictures taken of them (tools/art/bake.cpp).
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

/** The rover and the stones as distances (metres; x: where it drives to, y: up, z: away from us), and how light falls on them. */
static const char* const marsThings = R"CODE(
#define uHead uData[9]              /* the head: turn, nod, the lid over its eyes, how bright its lamps are */
#define uBody uData[10]             /* the body: how high it stands, nose up, leaning, how far the wheels have turned */
#ifndef uPart
#define uPart uData[11].x           /* which part of all this is wanted (0: everything) */
#endif
#define uLens2 uData[11].y          /* the light in its eyes */
#define uFlag uData[1].w            /* the pennant's waves (0: none) */
#define uLegs(i) uData[55 + (i)]    /* its legs on our side (mars::Legs): pivot and knee, joint and front hub, middle and back hub, the tops of the springs; then the far side's */

float box (vec3 p, vec3 b, float r)
{
    vec3 q = abs (p) - b + r;
    return length (max (q, all3 (0.0))) + min (max (q.x, max (q.y, q.z)), 0.0) - r;
}
float rod_ (vec3 p, vec3 a, vec3 b, float r)
{
    vec3 d = b - a, q = p - a;
    return length (q - d * clamp (dot (q, d) / dot (d, d), 0.0, 1.0)) - r;
}
float disc (vec3 p, float R, float h, float r)              // a cylinder lying along z
{
    vec2 q = vec2 (length (p.xy) - R, abs (p.z) - h) + r;
    return min (max (q.x, q.y), 0.0) + length (max (q, all2 (0.0))) - r;
}
float cragged (vec3 p);                                     // unevenness, 0..1 (each user brings its own)
vec2 turned (vec2 p, float a)     { float c = cos (a), s = sin (a); return vec2 (c * p.x + s * p.y, c * p.y - s * p.x); }
vec2 nearer (vec2 a, float d, float what)   { return d < a.x ? vec2 (d, what) : a; }

CONSTANT float WHEEL = 0.275;

// a wheel: its tread, and what fills it
vec2 wheel (vec3 p, float turn, vec2 best)
{
    float far = length (p) - 0.36;
    if (far > best.x) return best;
    if (far > 0.25) return nearer (best, far, 4.0);
    float a = atan2_ (p.y, p.x) + turn, r = length (p.xy), outside = disc (p, WHEEL, 0.115, 0.028);
    float cleat = abs (fract (a * 3.183099 + abs (p.z) * 1.6) - 0.5);
    float tread = outside - 0.012 * smoothstep (0.30, 0.16, cleat) * smoothstep (WHEEL - 0.06, WHEEL - 0.02, r);
    float ring_ = max (tread, WHEEL - 0.040 - r);                                        // a hoop
    best = nearer (best, ring_ * 0.85, 4.0);
    float s = a * 0.795775 + (WHEEL - r) * 1.9, spoke = abs (s - floor (s + 0.5)) * r * 1.2566 - 0.016;
    best = nearer (best, max (max (spoke, abs (p.z + 0.02) - 0.028), r - WHEEL + 0.03) * 0.8, 2.0);
    best = nearer (best, disc (p, 0.085, 0.090, 0.02), 2.0);
    return nearer (best, disc (p - vec3 (0.0, 0.0, -0.085), 0.045, 0.02, 0.008), 7.0);
}

CONSTANT vec3 NECK = vec3 (0.53, 1.90, -0.06);

vec2 headShape (vec3 p, vec2 best)
{
    p -= NECK;
    p.xz = turned (p.xz, -uHead.x);
    float far = length (p) - 0.42;
    if (far > best.x) return best;
    if (far > 0.2) return nearer (best, far, 1.0);
    vec3 q = p;
    q.xy = turned (q.xy, uHead.y);
    q -= vec3 (0.045, 0.115, 0.0);
    best = nearer (best, rod_ (p, vec3 (0.0, -0.12, 0.0), vec3 (0.0, 0.05, 0.0), 0.040), 2.0);
    // the case, narrower to the back
    float shape = box (q, vec3 (0.165, 0.128, 0.235) - vec3 (0.0, 0.16, 0.30) * clamp (-q.x, 0.0, 0.2) * 0.9, 0.045);
    best = nearer (best, shape, 1.0);
    best = nearer (best, box (q - vec3 (0.150, -0.005, 0.0), vec3 (0.030, 0.100, 0.205), 0.028), 2.0);          // a dark face...
    vec3 e = q.zyx - vec3 (-0.085, 0.004, 0.185);                       // ...with two unlike eyes
    best = nearer (best, max (disc (e, 0.086, 0.040, 0.010), 0.064 - length (e.xy)), 7.0);
    best = nearer (best, length (e - vec3 (0.0, 0.0, -0.030)) - 0.066, 5.0);
    e = q.zyx - vec3 (0.105, 0.020, 0.180);
    best = nearer (best, max (disc (e, 0.050, 0.030, 0.008), 0.036 - length (e.xy)), 2.0);
    best = nearer (best, length (e - vec3 (0.0, 0.0, -0.012)) - 0.037, 5.5);
    // the lid: a brow over both, which says how it feels
    vec3 b = q - vec3 (0.160, 0.115, 0.0);
    b.xy = turned (b.xy, -uHead.z);
    best = nearer (best, box (b - vec3 (0.045, 0.004, 0.0), vec3 (0.085, 0.012, 0.215), 0.010), 7.0);
    // a little ear to hear with
    vec3 h = q - vec3 (-0.05, 0.13, 0.15);
    best = nearer (best, rod_ (h, all3 (0.0), vec3 (-0.03, 0.17, 0.0), 0.007), 2.0);
    return nearer (best, length (h - vec3 (-0.03, 0.18, 0.0)) - 0.020, 6.0);
}

// how far outside a box: what is further away than something already found need not be looked at
float off (vec3 p, vec3 middle_, vec3 h)     { return length (max (abs (p - middle_) - h, all3 (0.0))); }

vec2 hullShape (vec3 p, vec2 best)
{
    float away = off (p, vec3 (0.0, 0.93, 0.0), vec3 (0.83, 0.34, 0.49));
    if (away > best.x) return best;
    if (away > 0.10) return nearer (best, away, 3.0);
    // the hull: a chamfered box, its nose cut
    vec3 q = p - vec3 (0.0, 0.94, 0.0);
    float hull = max (box (q, vec3 (0.80, 0.175, 0.47), 0.035), (q.x * 0.78 + q.y * 0.62 - 0.635));
    hull = max (hull, (abs (q.z) * 0.80 - q.y * 0.60 - 0.425));
    // seams between its panels
    float seam = min (min (abs (q.x - 0.30), abs (q.x + 0.28)), abs (q.y + 0.03));
    best = nearer (best, hull + 0.006 * smoothstep (0.010, 0.004, seam), q.y < -0.03 ? 3.0 : 1.0);
    best = nearer (best, box (p - vec3 (-0.02, 0.73, 0.0), vec3 (0.64, 0.09, 0.34), 0.04), 3.0);
    best = nearer (best, box (p - vec3 (-0.06, 1.125, 0.0), vec3 (0.70, 0.016, 0.44), 0.010), 2.0);
    // on the deck: a sundial with colours to compare, a box, a hatch
    best = nearer (best, box (p - vec3 (0.10, 1.165, -0.27), vec3 (0.11, 0.035, 0.10), 0.012), 7.0);
    best = nearer (best, box (p - vec3 (0.10, 1.215, -0.27), vec3 (0.012, 0.030, 0.012), 0.004), 2.0);
    best = nearer (best, box (p - vec3 (-0.20, 1.19, 0.18), vec3 (0.17, 0.060, 0.15), 0.020), 1.0);
    // two lamps
    vec3 l = vec3 (p.x, p.y, abs (p.z)) - vec3 (0.745, 1.02, 0.34);
    return nearer (best, disc (l.zyx, 0.050, 0.045, 0.012), l.x > 0.036 ? 6.0 : 2.0);
}
vec2 mastShape (vec3 p, vec2 best)
{
    float away = off (p, vec3 (0.530, 1.46, -0.07), vec3 (0.10, 0.40, 0.09));
    if (away > best.x) return best;
    if (away > 0.08) return nearer (best, away, 1.0);
    best = nearer (best, rod_ (p, vec3 (0.53, 1.10, -0.06), vec3 (0.53, 1.80, -0.06), 0.043), 1.0);
    best = nearer (best, disc ((p - vec3 (0.53, 1.14, -0.06)).xzy, 0.085, 0.035, 0.012), 2.0);              // (its collar)
    best = nearer (best, disc ((p - vec3 (0.53, 1.50, -0.06)).xzy, 0.058, 0.030, 0.010), 7.0);
    return nearer (best, rod_ (p, vec3 (0.47, 1.12, -0.10), vec3 (0.48, 1.74, -0.10), 0.011), 2.0);
}
vec2 armShape (vec3 p, vec2 best)                           // folded before the nose
{
    float away = off (p, vec3 (0.965, 0.82, -0.19), vec3 (0.29, 0.31, 0.13));
    if (away > best.x) return best;
    if (away > 0.08) return nearer (best, away, 1.0);
    vec3 s = p - vec3 (0.0, 0.0, -0.20);
    best = nearer (best, rod_ (s, vec3 (0.76, 0.84, 0.0), vec3 (1.12, 1.02, 0.0), 0.036), 1.0);
    best = nearer (best, rod_ (s, vec3 (1.12, 1.02, 0.03), vec3 (1.10, 0.68, 0.03), 0.030), 1.0);
    best = nearer (best, disc (s - vec3 (1.12, 1.02, 0.015), 0.055, 0.060, 0.012), 7.0);
    best = nearer (best, disc (s - vec3 (0.77, 0.845, 0.0), 0.062, 0.060, 0.012), 2.0);
    best = nearer (best, disc (s - vec3 (1.10, 0.66, 0.03), 0.085, 0.045, 0.015), 2.0);
    return nearer (best, rod_ (s, vec3 (1.10, 0.66, 0.03), vec3 (1.20, 0.58, 0.03), 0.022), 7.0);
}
vec2 bodyShape (vec3 p, vec2 best)
{
    best = hullShape (p, best);
    // the power source behind: a barrel with fins, tilted
    vec3 r = p - vec3 (-1.00, 1.12, 0.0);
    r.xy = turned (r.xy, -0.60);
    if (length (r) - 0.5 < best.x)
    {
        float a = atan2_ (r.y, r.z), fr = length (r.yz), k = floor (a * 1.591549 + 0.5) / 1.591549;
        best = nearer (best, disc (r.zyx, 0.135, 0.24, 0.03), 2.0);
        float fin = max (max (abs (fr * sin (a - k)) - 0.010, fr - 0.265), abs (r.x) - 0.20);
        best = nearer (best, fin * 0.9, 2.0);
        best = nearer (best, disc (r.zyx - vec3 (0.0, 0.0, -0.25), 0.09, 0.02, 0.008), 7.0);
    }
    // the dish that listens to the Earth
    vec3 d = p - vec3 (-0.52, 1.52, 0.10);
    if (length (d) - 0.45 < best.x)
    {
        best = nearer (best, rod_ (p, vec3 (-0.52, 1.12, 0.10), vec3 (-0.52, 1.50, 0.10), 0.026), 2.0);
        vec3 look = vec3 (-0.36, 0.70, -0.6165);
        float up = dot (d, look), out_ = length (d - look * up);
        float bowl = max (max (abs (length (vec2 (out_, up - 0.62)) - 0.60) - 0.009, out_ - 0.30), up - 0.30);
        best = nearer (best, bowl * 0.9, 1.5);
        best = nearer (best, rod_ (d, look * 0.02, look * 0.20, 0.010), 2.0);
        best = nearer (best, length (d - look * 0.21) - 0.030, 7.0);
    }
    best = nearer (best, rod_ (p, vec3 (-0.70, 1.12, 0.36), vec3 (-0.76, 2.12, 0.36), 0.009), 2.0);
    best = mastShape (p, best);
    return armShape (p, best);
}

// a spring round a rod from a to b (both as far away): five coils, whatever its length
vec2 spring (vec3 p, vec3 a, vec3 b, vec2 best)
{
    vec3 d = b - a, q = p - a;
    float len = length (d.xy), far = rod_ (p, a, b, 0.0);
    if (far - 0.075 > best.x) return best;
    if (far > 0.12) return nearer (best, far - 0.07, 7.0);
    vec2 u = d.xy / len;
    float along = dot (q.xy, u), side = dot (q.xy, vec2 (-u.y, u.x));
    best = nearer (best, max (far - 0.021, along - len * 0.62), 1.0);                                       // the damper's tube, and its piston
    best = nearer (best, far - 0.012, 2.0);
    float from = 0.10 * len, step_ = len * 0.80 / 5.0, t = (along - from) / step_ - atan2_ (q.z, side) / 6.2831853;
    float turn = clamp (floor (t + 0.5), 0.0, 5.0), off = (t - turn) * step_;
    best = nearer (best, (length (vec2 (length (vec2 (side, q.z)) - 0.047, off)) - 0.0135) * 0.75, 7.0);
    best = nearer (best, disc (vec3 (side, q.z, along - from + 0.012), 0.062, 0.008, 0.004), 2.0);
    return nearer (best, disc (vec3 (side, q.z, along - len * 0.90 - 0.012), 0.062, 0.008, 0.004), 2.0);
}
// the six legs: a long beam on each side that rocks about the body, a short one behind it that carries two wheels
vec2 legs (vec3 p, vec2 best)
{
    vec3 near_ = vec3 (max (abs (p.x) - 0.90, 0.0), max (abs (p.y - 0.62) - 0.52, 0.0), max (abs (abs (p.z) - 0.54) - 0.09, 0.0));
    float away = length (near_);
    if (away > best.x) return best;
    if (away > 0.15) return nearer (best, away, 2.0);
    int k = p.z < 0.0 ? 0 : 4;
    vec4 a = uLegs (k), b = uLegs (k + 1), c = uLegs (k + 2), t = uLegs (k + 3);
    p.z = abs (p.z);
    float z = 0.565;
    vec3 front = vec3 (b.zw, z), middle_ = vec3 (c.xy, z), back = vec3 (c.zw, z), pivot = vec3 (a.xy, z - 0.05), joint = vec3 (b.xy, z - 0.02), knee = vec3 (a.zw, z - 0.03);
    float beam = min (rod_ (p, pivot, knee, 0.032), rod_ (p, knee, front, 0.030));
    beam = min (beam, rod_ (p, pivot, joint, 0.032));
    beam = min (beam, min (rod_ (p, joint, middle_, 0.027), rod_ (p, joint, back, 0.027)));
    best = nearer (best, beam, 2.0);
    best = nearer (best, disc (p - pivot, 0.075, 0.050, 0.012), 7.0);
    best = nearer (best, disc (p - joint, 0.050, 0.045, 0.010), 7.0);
    best = nearer (best, disc (p - knee, 0.046, 0.042, 0.010), 1.0);
    vec2 f = mix (a.xy, a.zw, 0.75), r = mix (a.xy, b.xy, 0.75);
    best = spring (p, vec3 (t.xy, z), vec3 (f, z), best);
    return spring (p, vec3 (t.zw, z), vec3 (r, z), best);
}
vec2 wheels (vec3 p, vec2 best)
{
    float above = p.y - 0.80;
    if (above > 0.25) return nearer (best, above, 4.0);
    int k = p.z < 0.0 ? 0 : 4;
    vec4 b = uLegs (k + 1), c = uLegs (k + 2);
    p.z = abs (p.z);
    LOOP for (int i = 0; i < 3; ++i)
    {
        vec3 q = p - vec3 (i == 0 ? b.zw : (i == 1 ? c.xy : c.zw), 0.68);
        q.z = -q.z;
        best = wheel (q, uBody.w, best);
    }
    return best;
}

vec3 toBody (vec3 p)                // the body rides on its legs
{
    p.y -= uBody.x;
    vec3 q = p - vec3 (0.0, 0.8, 0.0);
    q.xy = turned (q.xy, uBody.y);
    q.zy = turned (q.zy, uBody.z);
    return q + vec3 (0.0, 0.8, 0.0);
}

float pennant (vec3 p)              // on its aerial, in the wind
{
    p -= vec3 (-0.752, 2.08, 0.36);
    float along = 0.961 * p.x + 0.274 * p.z, q = clamp (along / 0.46, 0.0, 1.0), across = 0.961 * p.z - 0.274 * p.x + 0.055 * q * sin (q * 6.0 - uFlag);
    vec2 d = vec2 (abs (p.y) - 0.090 * (1.0 - q), abs (across) - 0.006);
    return max (max (d.x, d.y), max (-along, along - 0.46)) * 0.75;
}

vec2 rover (vec3 p)
{
    vec2 best = vec2 (100.0, 0.0);
    float part = uPart;
    if (part < 0.5 || part > 2.5) best = wheels (p, best);
    if (part < 0.5 || part > 2.5) best = legs (p, best);
    vec3 q = toBody (p);
    if (part < 1.5 || part > 2.5) best = bodyShape (q, best);
    if (part < 0.5 && uFlag > 0.0) best = nearer (best, max (pennant (q), length (q - vec3 (-0.52, 2.08, 0.42)) - 0.40), 7.0);
    if (part < 0.5 || part > 1.5) best = headShape (q, best);
    return best;
}

// the helicopter, without its rotors
vec2 drone (vec3 p)
{
    vec2 b = vec2 (box (p - vec3 (0.0, 0.30, 0.0), vec3 (0.13, 0.095, 0.13), 0.03), 1.0);
    b = nearer (b, box (p - vec3 (0.0, 0.245, 0.0), vec3 (0.135, 0.030, 0.135), 0.02), 3.0);
    b = nearer (b, length (p - vec3 (0.125, 0.30, -0.04)) - 0.045, 5.0);
    b = nearer (b, rod_ (p, vec3 (0.0, 0.38, 0.0), vec3 (0.0, 0.70, 0.0), 0.016), 2.0);
    b = nearer (b, box (p - vec3 (0.0, 0.72, 0.0), vec3 (0.10, 0.010, 0.07), 0.006), 7.0);
    vec3 q = vec3 (abs (p.x), p.y, abs (p.z));
    b = nearer (b, rod_ (q, vec3 (0.10, 0.22, 0.10), vec3 (0.27, 0.0, 0.27), 0.011), 2.0);
    return b;
}


// a stone: a lump, split along flat faces, half sunk in the sand
float stone (vec3 p, float seed, float size)
{
    vec3 q = p / size;
    float d = length (q * vec3 (0.90, 1.05, 0.95)) - 0.52;
    LOOP for (int i = 0; i < 13; ++i)
    {
        float k = float (i) + seed * 17.0, up = 1.0 - 2.0 * (float (i) + 0.5) / 13.0, round_ = float (i) * 2.39996 + 6.0 * hash1 (k + 3.0);
        up = up * 0.62 + 0.36;
        float across = sqrt (max (1.0 - up * up, 0.0));
        vec3 n = vec3 (across * cos (round_), up, across * sin (round_));
        d = max (d, dot (q, n) - 0.24 - 0.20 * hash1 (k + 91.0));
    }
    return (d + (cragged (q * 1.7 + seed) - 0.5) * 0.085) * size * 0.75;
}
)CODE";

/** The scene itself: scene::marsFrame says where everything is (the same places as in the processor's version).  First
    what is far away. */
static const char* const marsAir = R"CODE(
#define uGone uData[8]              /* how far we have come over the plain (metres, right and away, coming round every 80), night, eye's height */
#define uSky uData[14]              /* the sun: place and size of things around it (/ height); how loud it is */
#define uDrone uData[15]            /* the helicopter: place, size (/ height), how much it flies */
#define uMore uData[16]             /* its rotors' turn, -, dust behind the wheels, how far along its way (0..1.65) */
#define uStones(i) uData[17 + (i)]  /* 17..38: where stones lie (metres right of and beyond the rover), their size, which */

CONSTANT vec3 KEY = vec3 (-0.6262, 0.5010, -0.5975);
CONSTANT vec3 RIM = vec3 (-0.6509, 0.3037, 0.6958);
#define uHighLamp vec3 (1.0, 0.16, 0.05)
CONSTANT float CH = 0.867819, SH = 0.496880;        /* the way it drives */

float cragged (vec3 p)      { return mix (TILE (1, p.xy * 0.11 + p.z * vec2 (0.043, 0.071), 0.0).b, TILE (1, p.zy * 0.11 + p.x * vec2 (0.057, 0.031) + 0.37, 0.0).b, 0.5); }
vec3 toRover (vec3 p)       { return vec3 (CH * p.x - SH * p.z, p.y, CH * p.z + SH * p.x); }
vec3 fromRover (vec3 p)     { return vec3 (CH * p.x + SH * p.z, p.y, CH * p.z - SH * p.x); }

vec3 hazeAt (float x)       // what far things turn into; bluer towards the sun
{
    vec3 day = mix (vec3 (0.33, 0.145, 0.062), vec3 (0.30, 0.30, 0.31), 0.55 * exp (-abs (x - uSky.x) / uSky.z * 1.7)) * (0.80 + 0.35 * uSky.w);
    return mix (day, vec3 (0.030, 0.024, 0.040), uGone.z);
}

float hills (float x, float seed, float k)
{
    float v = TILE (1, vec2 (x * 0.17 * k + seed, seed), 0.0).r * 0.62 + TILE (1, vec2 (x * 0.55 * k + seed, seed * 2.0), 0.0).b * 0.38;
    return pow (v, 2.4);
}

vec3 skyAt (vec2 p)         // p: on the picture (/ height, y down)
{
    vec2 d = (p - uSky.xy) / uSky.z;
    float up = (uLens.y - p.y) / uSky.z, v = (uLens.y - p.y) / uLens.y, away = sqrt (d.x * d.x * 0.62 + d.y * d.y);
    float cloud = clamp ((TILE (1, vec2 (p.x / uSky.z * 0.16 + up * 0.10 + uTime.x * 0.0004, up * 0.95), 0.0).b * 0.65 + TILE (1, vec2 (p.x / uSky.z * 0.42, up * 2.3 + 0.4), 0.0).b * 0.35 - 0.52) * 3.4, 0.0, 1.0) * clamp (up * 3.0, 0.0, 1.0);
    vec3 blue = mix (vec3 (0.42, 0.66, 0.90), uAlt, 0.4);
    vec3 c = mix (vec3 (0.42, 0.185, 0.082), vec3 (0.165, 0.060, 0.030), clamp (pow (max (v, 0.0), 0.75) * 1.25, 0.0, 1.0));
    c = mix (c, vec3 (0.034, 0.014, 0.013), clamp ((v - 0.35) * 1.35, 0.0, 1.0));
    c = mix (c, blue, 0.90 * exp (-away * 4.6) + 0.10 * exp (-away * 1.5));
    c = mix (c, mix (vec3 (0.50, 0.26, 0.15), blue * 1.15, exp (-away * 2.6)), cloud * 0.22);
    c *= 0.80 + 0.35 * uSky.w;
    c += (vec3 (0.85, 0.95, 1.0) * (0.40 + 1.0 * uSky.w) * exp (-away * 17.0) + all3 (6.0) * smoothstep (0.032, 0.027, away)) * max (0.0, 1.0 - 1.2 * uGone.z);
    if (uGone.z > 0.002)
    {
        vec3 n = mix (vec3 (0.026, 0.013, 0.014), vec3 (0.0022, 0.0022, 0.0055), clamp (pow (max (v, 0.0), 0.6) * 1.2, 0.0, 1.0)) + vec3 (0.010, 0.017, 0.030) * exp (-away * 3.4);
        n += (stars (p / uSky.z * 34.0) * 1.2 + stars (p / uSky.z * 61.0 + 7.0) * 0.6) * vec3 (0.85, 0.92, 1.1) * clamp (up * 7.0, 0.0, 1.0);
        vec2 home = (p - vec2 (uSky.x + (uRes.x / uRes.y - uSky.x) * 0.20, uLens.y * 0.42)) / uSky.z, m = (p - vec2 (uSky.x + (uRes.x / uRes.y - uSky.x) * 0.62, uLens.y * 0.26)) / uSky.z;
        n += vec3 (0.45, 0.75, 1.3) * (1.6 * smoothstep (0.0065, 0.004, length (home)) + 0.10 * exp (-length (home) * 90.0));
        float R = length (m) / (0.034 * (0.86 + 0.24 * TILE (1, normalize (m + 0.0001) * 0.13, 0.0).r) * (1.0 + 0.20 * m.x * m.x / max (dot (m, m), 1e-6)));
        if (R < 1.0) n = vec3 (0.42, 0.36, 0.30) * (0.12 + 0.88 * clamp (0.55 - 14.0 * m.x + 6.0 * m.y, 0.0, 1.0)) * (0.65 + 0.7 * TILE (1, m * 6.0, 0.0).b);
        c = mix (c, n, uGone.z);
    }
    // hills far off, and a broken ridge before them
    float h1 = 0.015 + 0.30 * hills (p.x / uSky.z, 0.31, 1.0) - up, h2 = -0.020 + 0.24 * hills (p.x / uSky.z, 0.87, 1.7) - up, px = 1.0 / (uRes.y * uSky.z);
    c = mix (c, mix (hazeAt (p.x) * 0.72, vec3 (0.0075, 0.0052, 0.0085), uGone.z), smoothstep (-px, px, h1));
    c = mix (c, mix (hazeAt (p.x) * 0.50, vec3 (0.0040, 0.0028, 0.0048), uGone.z), smoothstep (-px, px, h2));
    return c;
}

)CODE";

/** ...and what is near (after marsGate). */
static const char* const marsWorld = R"CODE(
// from where to where a ray may meet the rover: a box round all it is, however it swings (the second is less than the first: never)
vec2 roverBox (vec3 o, vec3 d)
{
    vec3 inv = vec3 (1.0 / (abs (d.x) < 1e-5 ? 1e-5 : d.x), 1.0 / (abs (d.y) < 1e-5 ? 1e-5 : d.y), 1.0 / (abs (d.z) < 1e-5 ? 1e-5 : d.z));
    vec3 a = (vec3 (-1.42, -0.02, -0.86) - o) * inv, b = (vec3 (1.36, 2.52, 0.86) - o) * inv, low = min (a, b), high = max (a, b);
    return vec2 (max (max (low.x, low.y), max (low.z, 0.0)), min (high.x, min (high.y, high.z)));
}
// a stone's flat faces met by a ray (all from its middle, in its own size): where it goes in (1e5: never), and which way that
// face looks.  The same stones as stone() above, worked out at once instead of felt for step by step
float stoneFaces (vec3 o, vec3 d, float seed, RESULT(vec3) n)
{
    vec3 k = vec3 (0.90, 1.05, 0.95), a = o * k, b = d * k;
    float A = dot (b, b), B = dot (a, b), D = B * B - A * (dot (a, a) - 0.2704);
    n = vec3 (0.0, 1.0, 0.0);
    if (D < 0.0) return 1e5;
    float in_ = (-B - sqrt (D)) / A, out_ = (-B + sqrt (D)) / A;
    n = (a + b * in_) * k;
    LOOP for (int i = 0; i < 13; ++i)
    {
        float m = float (i) + seed * 17.0, up = 0.62 - 1.24 * (float (i) + 0.5) / 13.0 + 0.36, round_ = float (i) * 2.39996 + 6.0 * hash1 (m + 3.0), across = sqrt (max (1.0 - up * up, 0.0));
        vec3 f = vec3 (across * cos (round_), up, across * sin (round_));
        float against = dot (d, f), t = (0.24 + 0.20 * hash1 (m + 91.0) - dot (o, f)) / (abs (against) < 1e-5 ? 1e-5 : against);
        if (against > 0.0) out_ = min (out_, t);
        else if (t > in_) { in_ = t; n = f; }
    }
    return in_ < out_ ? in_ : 1e5;
}

float sandHeight (vec2 g, float px)                     // ripples and lumps, metres
{
    float bend = TILE (1, g * 0.025, 0.0).r, ph = dot (g, vec2 (2.7375, 0.975)) + bend * 7.0, f = fract (ph), wave = f < 0.68 ? f / 0.68 : (1.0 - f) / 0.32;
    float where = clamp ((TILE (1, g * 0.0125 + 0.4, 0.0).r - 0.42) * 5.0, 0.0, 1.0) * smoothstep (0.16, 0.05, px);
    float lod = log2 (max (px * 256.0 * 0.40, 1.0));
    return wave * wave * 0.022 * where + 0.060 * TILE (1, g * 0.05, 0.0).r + 0.060 * TILE (1, g * 0.40, lod).b + 0.012 * TILE (1, g * 1.6, lod + 2.0).a;
}

// the plain where the ray meets it; what stands before the sun there, and how open it lies (the rover, the stones)
vec3 plain (vec3 ro, vec3 rd, float t, float shade_, float open)
{
    vec3 p = ro + rd * t;
    vec2 g = p.xz + uGone.xy;
    float px = pixelAt (t), e = max (px * 1.2, 0.006), h0 = sandHeight (g, px);
    vec3 n = normalize (vec3 (h0 - sandHeight (g + vec2 (e, 0.0), px), e, h0 - sandHeight (g + vec2 (0.0, e), px)));
    float tone = TILE (1, g * 0.0125, 0.0).r, patch_ = TILE (1, g * 0.0375 + 0.2, 0.0).b, lod = log2 (max (px * 256.0 * 2.2, 1.0)), grain = TILE (1, g * 2.2, lod).a;
    vec3 base = mix (vec3 (0.30, 0.078, 0.027), vec3 (0.46, 0.158, 0.066), patch_ * 0.75 + 0.25 * grain) * (0.55 + 0.90 * tone);
    // pebbles: a dark stone here and there in each of two grids
    LOOP for (int i = 0; i < 2; ++i)
    {
        float cell = i == 0 ? 80.0 / 364.0 : 80.0 / 944.0;
        vec2 q = g / cell + float (i) * 17.3, id = floor (q);
        id = mod (id, i == 0 ? 364.0 : 944.0);
        float r = hash2 (id + 3.0), R = 0.10 + 0.24 * hash2 (id + 9.0);
        vec2 c = fract (q) - 0.5 - (vec2 (hash2 (id + 5.0), hash2 (id + 7.0)) - 0.5) * 0.5;
        if (r > (i == 0 ? 0.30 : 0.42) || px > cell * 0.5) continue;
        float d = length (c), show_ = 1.0 - smoothstep (0.2, 0.5, px / cell);
        base *= 1.0 - 0.45 * show_ * smoothstep (R * 1.5, R * 0.5, length ((c - vec2 (R * 0.7, R * 0.6)) * vec2 (0.8, 1.0)));               // (its shadow)
        if (d < R) { n = normalize (mix (n, vec3 (c.x / R, 0.75, c.y / R), show_)); base = mix (base, vec3 (0.15, 0.060, 0.034) * (0.7 + 0.8 * grain), show_); }
    }
    // the tracks behind its wheels
    vec3 o = toRover (p);
    float side = abs (abs (o.z) - 0.68), track = smoothstep (0.125 + px, 0.095 - px, side) * step (o.x, 0.75);
    if (track > 0.0)
    {
        float cleat = abs (fract ((o.x + uMore.w) / 0.165) - 0.5);
        base *= 1.0 - track * (0.30 + 0.30 * smoothstep (0.30, 0.12, cleat) * smoothstep (0.14, 0.04, px));
        n.x += track * (cleat < 0.25 ? 0.18 : 0.0);
    }
    float sun = max (dot (n, KEY), 0.0) * shade_;
    // under the rover
    vec2 u = abs (o.xz) - vec2 (0.75, 0.55);
    open *= 1.0 - 0.55 * smoothstep (0.55, -0.3, length (max (u, all2 (0.0))) + min (max (u.x, u.y), 0.0));
    float day = 1.0 - uGone.z;
    vec3 light = (vec3 (1.00, 0.84, 0.66) * 1.75 * sun + vec3 (0.42, 0.66, 1.0) * 0.85 * max (dot (n, RIM), 0.0) * open + vec3 (0.55, 0.36, 0.27) * 0.85 * open) * (0.80 + 0.30 * uSky.w) * day + vec3 (0.12, 0.16, 0.29) * uGone.z * (0.35 + 0.65 * max (dot (n, RIM), 0.0)) * open;
    float seen_ = rd.x / rd.z * uLens.z + uLens.x, below = uLens.z * uGone.w / (t * rd.z);
    light += gateOnSand (seen_, below, n) * open;
    return mix (base * light, hazeLit (seen_), 1.0 - exp (-max (t - 6.0, 0.0) * 0.026));
}

// how a surface of the rover, the helicopter or a stone looks (as in tools/art/bake.cpp)
float stroke_ (vec2 p, vec2 a, vec2 b)      { vec2 d = b - a, q = p - a; return length (q - d * clamp (dot (q, d) / dot (d, d), 0.0, 1.0)); }
float name_ (vec2 p, float px)              // HZR, and three bars: on its side
{
    p = (p - vec2 (-0.66, 0.90)) / 0.125;           // (letters one high)
    float d = min (min (stroke_ (p, vec2 (0.0, 0.0), vec2 (0.0, 1.0)), stroke_ (p, vec2 (0.55, 0.0), vec2 (0.55, 1.0))), stroke_ (p, vec2 (0.0, 0.5), vec2 (0.55, 0.5)));
    d = min (d, min (min (stroke_ (p, vec2 (0.95, 1.0), vec2 (1.50, 1.0)), stroke_ (p, vec2 (1.50, 1.0), vec2 (0.95, 0.0))), stroke_ (p, vec2 (0.95, 0.0), vec2 (1.50, 0.0))));
    d = min (d, min (min (stroke_ (p, vec2 (1.90, 0.0), vec2 (1.90, 1.0)), stroke_ (p, vec2 (1.90, 1.0), vec2 (2.28, 1.0))), min (stroke_ (p, vec2 (1.90, 0.5), vec2 (2.28, 0.5)), stroke_ (p, vec2 (2.15, 0.5), vec2 (2.45, 0.0)))));
    d = min (d, stroke_ (p, vec2 (2.42, 0.62), vec2 (2.42, 0.88)));
    float x = p.x - 5.6;
    if (x > -0.2 && x < 1.3) d = min (d, stroke_ (vec2 (x - 0.42 * floor (x / 0.42 + 0.5), p.y), vec2 (0.0, 0.12), vec2 (0.0, 0.72)));
    return smoothstep (0.13 + px * 4.0, 0.13 - px * 4.0, d);
}
vec3 surface (vec3 p, vec3 own, vec3 n, vec3 rd, float what, float sun, float ao, float px)
{
    vec3 m;
    float gloss = 24.0, shine = 0.12, dust = clamp (n.y * 0.9 + 0.1, 0.0, 1.0) * 0.55 + 0.10, r1 = cragged (own * 5.0), r2 = TILE (1, own.xy * 1.9 + own.z, 0.0).a;
    vec3 glow = all3 (0.0);
    if (what < 1.75)
    {
        m = vec3 (0.74, 0.69, 0.61); gloss = 40.0; shine = 0.18;
        if (own.z < -0.462 && own.z > -0.48 && what < 1.25) m = mix (m, vec3 (0.42, 0.055, 0.016), 0.86 * name_ (own.xy, px));
    }
    else if (what < 2.5)  { m = vec3 (0.115, 0.110, 0.108); gloss = 50.0; shine = 0.35; }
    else if (what < 3.5)
    {
        vec3 c = own * 3.2;
        n = normalize (n + (vec3 (TILE (1, c.xy, 0.0).b, TILE (1, c.zy + 0.3, 0.0).b, TILE (1, c.xz + 0.6, 0.0).b) - 0.5) * 1.5);
        m = vec3 (0.74, 0.30, 0.075); gloss = 34.0; shine = 1.0; dust *= 0.45;
    }
    else if (what < 4.5)  { m = vec3 (0.21, 0.20, 0.195); gloss = 26.0; shine = 0.30; dust = dust * 0.7 + 0.35 * r1; }
    else if (what < 5.8)  { m = vec3 (0.010, 0.028, 0.045); gloss = 420.0; shine = 3.0; dust = 0.0; }
    else if (what < 6.5)  { m = vec3 (1.0, 0.93, 0.80); dust = 0.0; glow = vec3 (1.0, 0.80, 0.50) * (what < 6.2 ? uHead.w : 0.35); }
    else if (what < 7.5)  { m = vec3 (0.80, 0.155, 0.028); gloss = 40.0; shine = 0.25; dust *= 0.7; }
    else                  { m = mix (vec3 (0.105, 0.052, 0.034), vec3 (0.235, 0.115, 0.070), r1) * (0.5 + r2); gloss = 10.0; shine = 0.03; dust = 0.75 * smoothstep (0.55, 0.95, n.y); }
    dust *= 0.55 + 0.9 * r1;
    if (what < 7.5) dust += 0.30 * smoothstep (0.75, 0.25, own.y) * r1;
    m = mix (m, vec3 (0.52, 0.235, 0.115), clamp (dust * 0.85, 0.0, 0.85)) * (0.86 + 0.28 * r2);
    shine *= 1.0 - 0.7 * clamp (dust, 0.0, 1.0);
    float day = 1.0 - uGone.z, rim = max (dot (n, RIM), 0.0) * (0.4 + 0.6 * ao), edge = pow (1.0 - max (dot (-rd, n), 0.0), 3.5);
    sun *= max (dot (n, KEY), 0.0);
    vec3 sky = mix (vec3 (0.42, 0.19, 0.105), vec3 (0.66, 0.50, 0.43), 0.5 + 0.5 * n.y) * (0.30 + 0.70 * ao) * ao * 0.92;
    vec3 c = m * ((vec3 (1.00, 0.84, 0.66) * 1.75 * sun + vec3 (0.42, 0.66, 1.0) * 1.05 * rim + sky) * day + vec3 (0.13, 0.17, 0.30) * uGone.z * (0.30 + 1.3 * rim) * ao);
    c += shine * (vec3 (1.0, 0.88, 0.72) * pow (max (dot (n, normalize (KEY - rd)), 0.0), gloss) * min (sun * 2.0, 1.0) * 1.5 * day + vec3 (0.50, 0.74, 1.0) * pow (max (dot (n, normalize (RIM - rd)), 0.0), gloss) * (0.8 * day + 0.10 * uGone.z) * ao);
    c += vec3 (0.48, 0.60, 0.72) * edge * 0.16 * ao * (day + 0.08);
    c += gateLight () * uGateMore.x * (m * 1.5 * max (dot (n, vec3 (0.0, 0.196, 0.981)), 0.0) + 0.24 * edge) * (0.3 + 0.7 * ao);          // (the portal is behind it)
    if (what > 4.5 && what < 5.8)
    {
        vec3 r = reflect (rd, n);
        c += mix (vec3 (0.30, 0.13, 0.07), vec3 (0.70, 0.55, 0.47), smoothstep (-0.1, 0.5, r.y)) * (0.10 + 0.5 * edge) * day;
        c += mix (vec3 (0.12, 0.55, 0.85), uAlt, 0.4) * (0.55 + 0.9 * uLens2) * pow (max (dot (-rd, n), 0.0), 3.0) * (day + 0.12 * uGone.z);
    }
    return c + glow;
}

vec3 corner4 (int i)        { return vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0); }       // (where a slope is felt)

vec4 shade (vec2 at)
{
    vec2 px = vec2 (at.x, uRes.y - at.y) / uRes.y, s = slopeAt (px, 0.0);
    vec3 ro = vec3 (0.0, uGone.w, -9.0), rd = normalize (vec3 (s, 1.0)), c;
    float ground = rd.y < -0.0005 ? -ro.y / rd.y : 1e5, near_ = ground, what = 0.0, sun = 1.0, ao = 1.0, sunHere = 1.0, open = 1.0, fine = 0.0;
    vec3 hit = all3 (0.0), n = all3 (0.0), own = all3 (0.0), from = rd;
    vec2 u = (px - uDrone.xy) / uDrone.z * vec2 (1.0, -1.0);
    bool flies = abs (u.x) < 0.75 && abs (u.y) < 0.75;

    // the helicopter, before everything else: felt for, then four times round the place for its slope
    if (flies)
    {
        vec3 o = vec3 (u.x, u.y + 0.72, -2.0), d = normalize (vec3 (0.0, -0.18, 1.0)), q, f = all3 (0.0), g = all3 (0.0);
        float t = 1.2, w = 0.0, close = 0.7 / (uDrone.z * uRes.y);
        int k = -1;
        q = toRover (o + d * t);
        LOOP for (int i = 0; i < 31; ++i)
        {
            vec2 h = drone (q);
            if (k >= 0)
            {
                g += corner4 (k) * h.x;
                if (++k > 3) break;
                q = f + 0.004 * corner4 (k);
                continue;
            }
            if (h.x < close) { w = h.y; f = q; k = 0; q = f + 0.004 * corner4 (0); continue; }
            t += h.x;
            if (t > 3.0 || i > 25) break;
            q = toRover (o + d * t);
        }
        if (w > 0.5 && k > 3) { what = w; hit = f; own = f + vec3 (0.0, 1.0, 0.0); n = fromRover (normalize (g)); from = d; fine = close; }
    }
    bool byAir = what > 0.5;

    // stones: the one that the ray meets first, and what they take of the light where it meets the plain
    vec2 at_ = ro.xz + rd.xz * ground;
    if (! byAir && ground < 900.0) LOOP for (int i = 0; i < 22; ++i)
    {
        vec4 g = uStones (i);
        if (g.z <= 0.0) continue;
        vec2 r = at_ - g.xy;
        if (dot (r, r) < g.z * g.z * 9.0)
        {
            float a = dot (r, vec2 (0.7235, 0.6903)), b = dot (r, vec2 (-0.6903, 0.7235)), R = g.z * 0.40;
            sunHere *= 1.0 - 0.92 * smoothstep (1.15, 0.55, length (vec2 (a > 0.0 ? a / (R * 2.7) : a / R, b / R)));
            open *= 1.0 - 0.55 * smoothstep (1.7, 0.6, length (r) / R);
        }
        vec3 o = ro - vec3 (g.x, g.z * 0.10, g.y), f;
        float e = dot (o, rd);
        if (e * e - dot (o, o) + g.z * g.z * 0.36 < 0.0) continue;
        float t = stoneFaces (o / g.z, rd, g.w, f) * g.z;
        if (t > near_ + 0.02) continue;
        near_ = t; what = 8.0; own = (o + rd * t) / g.z; n = f; fine = g.w;
    }
    if (what > 7.5 && ! byAir)
    {
        // (its faces are rough)
        vec3 q = own * 1.7 + fine;
        float here = cragged (q);
        n = normalize (normalize (n) + 2.9 * (vec3 (cragged (q + vec3 (0.05, 0.0, 0.0)), cragged (q + vec3 (0.0, 0.05, 0.0)), cragged (q + vec3 (0.0, 0.0, 0.05))) - here));
        hit = ro + rd * near_;
        ao = smoothstep (-0.05, 0.25, own.y + 0.10);
    }

    // the rover.  All that is asked of its shape is asked in one walk, for it is a large thing to describe and stands in the
    // program once: first it is felt for along the ray, then seven times round the place (its slope, how open it lies), then
    // on towards the sun from wherever the ray ended, on the rover, on a stone or on the plain
    if (! byAir)
    {
        vec3 o = toRover (ro), d = toRover (rd), sunward = toRover (KEY), q = o, place = all3 (0.0), slope = all3 (0.0);
        vec2 meets = roverBox (o, d);
        float t = meets.x, end = min (meets.y, near_), close = 0.35 * pixelAt (8.0), sum = 0.0, k = 1.0;
        int doing = meets.y > meets.x && t < end ? 0 : 3, round_ = 0;       // 0 feeling for it, 1 round the place, 2 towards the sun, 3 about to
        q = o + d * t;
        LOOP for (int i = 0; i < 108; ++i)
        {
            if (doing == 3)
            {
                if (what < 0.5 && ground > 900.0) break;                    // (the sky)
                if (what < 0.5 || what > 7.5) place = toRover (ro + rd * near_ + vec3 (0.0, 0.01, 0.0));
                o = place; d = sunward;
                meets = roverBox (o, d);
                if (meets.y <= meets.x) break;
                t = max (0.02, meets.x); end = meets.y; doing = 2;
                q = o + d * t;
            }
            vec2 h = rover (q);
            if (doing == 0)
            {
                if (h.x < close) { what = h.y; near_ = t; own = q; doing = 1; q = own + 0.0016 * corner4 (0); }
                else
                {
                    t += h.x * 0.9;
                    if (t > end || i > 71) doing = 3;
                    q = o + d * t;
                }
            }
            else if (doing == 1)
            {
                if (round_ < 4) slope += corner4 (round_) * h.x;
                else { float far = 0.05 * float (round_ - 3) * float (round_ - 3); sum += (far - h.x) * (1.25 - 0.25 * float (round_ - 3)); }
                ++round_;
                if (round_ == 4) slope = normalize (slope);
                if (round_ < 4) q = own + 0.0016 * corner4 (round_);
                else if (round_ < 7) q = own + slope * (0.05 * float (round_ - 3) * float (round_ - 3));
                else
                {
                    if (dot (slope, sunward) <= 0.0) { k = 0.0; break; }
                    place = own + slope * 0.012; doing = 3;
                }
            }
            else
            {
                k = min (k, 0.5 + 0.5 * h.x / (0.06 * t + 0.004));
                t += clamp (h.x, 0.02, 0.35);
                if (k < 0.0 || t > end) break;
                q = o + d * t;
            }
        }
        sun = smoothstep (0.0, 1.0, clamp (k, 0.0, 1.0));
        if (round_ > 3) { hit = ro + rd * near_; n = fromRover (slope); ao = clamp (1.0 - 1.35 * sum, 0.0, 1.0); own = toBody (own); }
    }

    if (what > 0.5)
    {
        c = surface (hit, own, n, from, what, sun, ao, byAir ? fine : pixelAt (near_));
        if (! byAir) c = mix (c, hazeAt (px.x), 1.0 - exp (-max (near_ - 6.0, 0.0) * 0.026));
    }
    else if (ground < 900.0) c = plain (ro, rd, ground, sun * sunHere, open);
    else c = gateOver (px);

    // its rotors
    if (flies) LOOP for (int k = 0; k < 2; ++k)
    {
        vec2 h = (u - vec2 (0.0, 0.250 + 0.075 * float (k))) / vec2 (0.62, 0.085);
        float R = length (h), swing = cos (uMore.x * (k == 0 ? 1.0 : -1.13) + float (k) * 1.2), line_ = abs (u.y - 0.250 - 0.075 * float (k) - u.x * 0.10 * (k == 0 ? 1.0 : -1.0)) - 0.014, close = 0.7 / (uDrone.z * uRes.y);
        c = mix (c, vec3 (0.62, 0.45, 0.34) * (1.0 - 0.9 * uGone.z), 0.24 * uDrone.w * smoothstep (1.0, 0.9, R));
        if (abs (u.x) < 0.62 * abs (swing)) c = mix (c, vec3 (0.02, 0.013, 0.011), (0.55 + 0.4 * (1.0 - uDrone.w)) * smoothstep (close, -close, line_));
    }

    // dust behind the wheels: thickest where the ray passes close to the tracks
    if (uMore.z > 0.01)
    {
        vec3 o = toRover (ro), d = toRover (rd);
        LOOP for (int i = 0; i < 2; ++i)
        {
            float side = i == 0 ? -0.68 : 0.68, t = clamp ((side - o.z) / (abs (d.z) < 0.02 ? 0.02 : d.z), 0.0, near_);
            vec3 p = o + d * t;
            float back = -0.75 - p.x, high = 0.16 + 0.17 * back, puff = TILE (1, vec2 (p.x * 0.16 + uTime.y, p.y * 0.20 - uTime.x * 0.02 + float (i) * 0.4), 0.0).b;
            if (back < -0.35 || t >= near_ - 0.001) continue;
            float thick = uMore.z * smoothstep (-0.35, 0.3, back) * exp (-max (back, 0.0) * 0.55) * exp (-max (p.y, 0.0) / max (high, 0.05)) * smoothstep (0.30, 0.72, puff + 0.10);
            c = mix (c, mix (vec3 (0.52, 0.26, 0.135), hazeAt (px.x), 0.35) * (1.0 - 0.93 * uGone.z), clamp (thick, 0.0, 0.75));
        }
    }
    return vec4 (max (c, all3 (0.0)), 0.0);
}
)CODE";

} // namespace suite::gpu::shaders
