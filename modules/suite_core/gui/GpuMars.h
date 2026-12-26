// Rust's world for the graphics card: Mars, where everything is rust, at the end of the day (the sky is blue only where
// the sun goes down).  A small rover crosses the plain; the spectrum are mesas on the horizon.  The rover and the
// stones are described once, here: the processor's version shows pictures taken of them (tools/art/bake.cpp).
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

/** The rover and the stones as distances (metres; x: where it drives to, y: up, z: away from us), and how light falls on them. */
static const char* const marsThings = R"CODE(
#define uHead uData[9]              /* the head: turn, nod, the lid over its eyes, how bright its lamps are */
#define uBody uData[10]             /* the body: how high it stands, nose up, leaning, how far the wheels have turned */
#define uFeet uData[11]             /* how high the wheels stand on our side: front, middle, back; the lens' light */
#define uFeet2 uData[12]            /* ...and on the far side; which part of all this is wanted (0: everything) */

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

vec2 bodyShape (vec3 p, vec2 best)
{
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
    best = nearer (best, rod_ (p, vec3 (-0.52, 1.12, 0.10), vec3 (-0.52, 1.50, 0.10), 0.026), 2.0);
    if (length (d) - 0.45 < best.x)
    {
        vec3 look = vec3 (-0.36, 0.70, -0.6165);
        float up = dot (d, look), out_ = length (d - look * up);
        float bowl = max (max (abs (length (vec2 (out_, up - 0.62)) - 0.60) - 0.009, out_ - 0.30), up - 0.30);
        best = nearer (best, bowl * 0.9, 1.5);
        best = nearer (best, rod_ (d, look * 0.02, look * 0.20, 0.010), 2.0);
        best = nearer (best, length (d - look * 0.21) - 0.030, 7.0);
    }
    best = nearer (best, rod_ (p, vec3 (-0.70, 1.12, 0.36), vec3 (-0.76, 2.12, 0.36), 0.009), 2.0);
    // the mast, with a collar
    best = nearer (best, rod_ (p, vec3 (0.53, 1.10, -0.06), vec3 (0.53, 1.80, -0.06), 0.043), 1.0);
    best = nearer (best, disc ((p - vec3 (0.53, 1.14, -0.06)).xzy, 0.085, 0.035, 0.012), 2.0);
    best = nearer (best, disc ((p - vec3 (0.53, 1.50, -0.06)).xzy, 0.058, 0.030, 0.010), 7.0);
    best = nearer (best, rod_ (p, vec3 (0.47, 1.12, -0.10), vec3 (0.48, 1.74, -0.10), 0.011), 2.0);
    // the arm, folded before the nose
    vec3 s = p - vec3 (0.0, 0.0, -0.20);
    best = nearer (best, rod_ (s, vec3 (0.76, 0.84, 0.0), vec3 (1.12, 1.02, 0.0), 0.036), 1.0);
    best = nearer (best, rod_ (s, vec3 (1.12, 1.02, 0.03), vec3 (1.10, 0.68, 0.03), 0.030), 1.0);
    best = nearer (best, disc (s - vec3 (1.12, 1.02, 0.015), 0.055, 0.060, 0.012), 7.0);
    best = nearer (best, disc (s - vec3 (0.77, 0.845, 0.0), 0.062, 0.060, 0.012), 2.0);
    best = nearer (best, disc (s - vec3 (1.10, 0.66, 0.03), 0.085, 0.045, 0.015), 2.0);
    best = nearer (best, rod_ (s, vec3 (1.10, 0.66, 0.03), vec3 (1.20, 0.58, 0.03), 0.022), 7.0);
    // two lamps
    vec3 l = vec3 (p.x, p.y, abs (p.z)) - vec3 (0.745, 1.02, 0.34);
    return nearer (best, disc (l.zyx, 0.050, 0.045, 0.012), l.x > 0.036 ? 6.0 : 2.0);
}

// the six legs: a long beam on each side that rocks about the body, a short one behind it that carries two wheels
vec2 legs (vec3 p, vec2 best)
{
    vec3 feet = p.z < 0.0 ? uFeet.xyz : uFeet2.xyz;
    p.z = abs (p.z);
    float z = 0.565;
    vec3 front = vec3 (0.80, 0.275 + feet.x, z), middle_ = vec3 (-0.10, 0.275 + feet.y, z), back = vec3 (-0.80, 0.275 + feet.z, z);
    vec3 pivot = vec3 (0.12, 0.86 + 0.35 * (feet.x + feet.y), z - 0.05), joint = vec3 (-0.45, 0.66 + 0.5 * (feet.y + feet.z), z - 0.02), knee = vec3 (0.74, 0.70 + feet.x, z - 0.03);
    float beam = min (rod_ (p, pivot, knee, 0.032), rod_ (p, knee, front, 0.030));
    beam = min (beam, rod_ (p, pivot, joint, 0.032));
    beam = min (beam, min (rod_ (p, joint, middle_, 0.027), rod_ (p, joint, back, 0.027)));
    best = nearer (best, beam, 2.0);
    best = nearer (best, disc (p - pivot, 0.075, 0.050, 0.012), 7.0);
    return nearer (best, disc (p - joint, 0.050, 0.045, 0.010), 7.0);
}
vec2 wheels (vec3 p, vec2 best)
{
    vec3 feet = p.z < 0.0 ? uFeet.xyz : uFeet2.xyz;
    p.z = abs (p.z);
    LOOP for (int i = 0; i < 3; ++i)
    {
        vec3 at = vec3 (i == 0 ? 0.80 : (i == 1 ? -0.10 : -0.80), 0.275 + (i == 0 ? feet.x : (i == 1 ? feet.y : feet.z)), 0.68);
        vec3 q = p - at;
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

vec2 rover (vec3 p)
{
    vec2 best = vec2 (100.0, 0.0);
    float part = uFeet2.w;
    if (part < 0.5 || part > 2.5) best = wheels (p, best);
    if (part < 0.5 || part > 2.5) best = legs (p, best);
    vec3 q = toBody (p);
    if (part < 1.5 || part > 2.5) best = bodyShape (q, best);
    if (part < 0.5 || part > 1.5) best = headShape (q, best);
    return best;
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

// a mesa, one step wide: its flat top at y = 0, steep walls, and at the foot of each wall a slope of what fell from it
float bench (vec3 p, float seed)                              // which wall this is (whole), and how far down it (the rest)
{
    return max (-p.y / (1.30 + 0.55 * hash1 (seed + 5.0)) + 0.34 * (cragged (vec3 (p.x * 1.6, seed * 3.0, p.z * 1.6)) - 0.5) * smoothstep (0.3, 1.2, -p.y), 0.0);
}
float rubble (float k)      { float f = fract (k); return smoothstep (0.40, 0.52, f) * smoothstep (1.0, 0.93, f); }
float mesa (vec3 p, float seed)
{
    float k = bench (p, seed), half_ = 0.385 + 0.095 * (floor (k) + smoothstep (0.42, 1.0, fract (k))), slope = rubble (k);
    vec3 c = vec3 (p.x, p.y * 0.55, p.z) * 1.7 + seed * 7.3;
    float crag = cragged (c) - 0.5, fine = cragged (c * 4.1 + 5.0) - 0.5;
    // buttresses and clefts down the walls; beds of harder stone that stand out
    float rib_ = abs (cragged (vec3 (p.x * 2.6, p.y * 0.16, p.z * 2.6) + seed * 3.1) - 0.5) * 2.0;
    float bed = cragged (vec3 (seed * 2.0, p.y * 4.6, seed)) - 0.5;
    vec2 q = abs (p.xz) - vec2 (half_, half_ * 0.8) + 0.16;
    float d = length (max (q, all2 (0.0))) + min (max (q.x, q.y), 0.0) - 0.16;
    d += (crag * 0.26 + bed * 0.085 + 0.085 * smoothstep (0.22, 0.0, rib_)) * (1.0 - 0.7 * slope) + fine * 0.07;
    return max (d, p.y + 0.05 * crag + 0.02 * fine) * 0.6;
}
)CODE";

} // namespace suite::gpu::shaders
