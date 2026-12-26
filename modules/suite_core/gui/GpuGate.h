// The portal of Rust's world for the graphics card: a tear in the evening sky that opens as far as the sound is loud, in
// the shape that the sound has on an X-Y screen (upright for mono, broad for a wide mix, lying down when the channels
// work against each other), and through it a world that has not rusted.  Two old machines hold it open, one for each
// channel; in silence they let go of it.  In a wide window what it was a moment ago stands beside it, smaller and smaller.
// Between marsAir and marsWorld (GpuMars.h); scene::marsFrame gives the numbers, the figure itself comes as uTexture2.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const marsGate = R"CODE(
#define uGate uData[40]             /* its middle, how far it may reach each way (all / height, y down), how far open it is (0: shut .. 1) */
#define uGateMore uData[41]         /* its light, how many stand beside it on each side, from the first of those to the next (/ height), how firmly it is held (0: asleep .. 1) */
#define uFigure(i) uData[42 + (i)]  /* 42..45 its shape, and what that was a moment ago, three times: the long axis (right, up), half its length, half its width (1: as far as it may reach) */
#define uKeeper(i) uData[46 + (i)]  /* 46..51 for each of the two: near elbow and hand; far elbow and hand (in its own units, from its waist, towards the portal); its head's tilt, how loud its channel is (0..1), its eyes' light, - */
#define uSizes uData[13]            /* how large its figure is drawn, now and those three times before */
CONSTANT float REACH = 0.55;        /* half the portal's height in the keepers' units */
CONSTANT float ASIDE = 0.74;        /* how far from its middle they stand */

vec3 gateLight ()           { return mix (uAlt, vec3 (0.42, 0.80, 1.0), 0.55); }
// the haze with the portal's light in it: what is far away above the horizon and below it turns into the same
vec3 hazeLit (float x)      { return hazeAt (x) + gateLight () * uGateMore.x * 0.16 * exp (-abs (x - uGate.x) / max (uGate.z, 0.001) * 1.6); }

// how far a place is outside the tear (inside: less than 0); all in its reach.  Pointed while it is narrow, round when broad
float tear (vec2 q, vec4 f)
{
    float a = max (f.z, 0.002), b = max (f.w, 0.001), across = abs (q.x * f.y - q.y * f.x), up = abs (q.x * f.x + q.y * f.y), along = up / a;
    float lean = sqrt (1.0 + 4.0 * b * b * min (along * along, 1.0) / (a * a));
    float lens_ = along < 1.0 ? (across - b * (1.0 - along * along)) / lean : length (vec2 (across / lean, up - a));
    vec2 e = vec2 (across / b, along);
    float k = length (e), round_ = k * (k - 1.0) / max (length (vec2 (e.x / b, e.y / a)), 0.001);
    return mix (lens_, k < 0.02 ? -b : round_, smoothstep (0.25, 0.80, b / a));
}

// the other side: water, green hills, clouds
vec3 beyond (vec2 q)
{
    float up = q.y + 0.16, drift = uTime.x * 0.0045;
    vec3 c;
    vec2 sun = vec2 (0.20, 0.46);
    if (up > 0.0)
    {
        c = mix (vec3 (0.72, 0.90, 0.88), vec3 (0.055, 0.27, 0.56), clamp (pow (up, 0.55) * 1.10, 0.0, 1.0));
        float cloud = TILE (1, vec2 (q.x * 0.16 + drift, up * 0.42 + 0.13), 0.0).b * 0.62 + TILE (1, vec2 (q.x * 0.47 + drift * 1.7, up * 1.25), 0.0).b * 0.38;
        c = mix (c, vec3 (1.0, 0.97, 0.92), 0.85 * smoothstep (0.50, 0.70, cloud) * smoothstep (0.02, 0.16, up));
        float far = length (q - sun);
        c += vec3 (1.0, 0.88, 0.66) * (0.55 * exp (-far * 6.0) + 3.0 * smoothstep (0.066, 0.052, far));
        float ridge = 0.045 + 0.17 * hills (q.x * 0.34 + 1.3, 0.53, 1.0), near_ = -0.01 + 0.14 * hills (q.x * 0.5 + 0.4, 0.21, 1.6);
        c = mix (c, mix (vec3 (0.16, 0.36, 0.34), vec3 (0.30, 0.52, 0.42), ridge * 4.0 - up * 6.0), smoothstep (0.008, -0.008, up - ridge));
        c = mix (c, vec3 (0.035, 0.135, 0.060) * (0.7 + 1.1 * TILE (1, q * 1.9, 0.0).b), smoothstep (0.008, -0.008, up - near_));
    }
    else
    {
        float z = 0.11 / (0.014 - up), wave = TILE (1, vec2 (q.x * z * 0.55, z * 0.30 + uTime.x * 0.010), clamp (z * 0.5, 0.0, 5.0)).a * 0.6 + TILE (1, vec2 (q.x * z * 0.23 + 0.3, z * 0.16 - uTime.x * 0.006), clamp (z * 0.3, 0.0, 5.0)).b * 0.4;
        c = mix (vec3 (0.010, 0.115, 0.150), vec3 (0.42, 0.72, 0.76), pow (clamp (1.0 + up * 1.7, 0.0, 1.0), 4.0)) * (0.62 + 0.75 * wave);
        c += vec3 (1.0, 0.90, 0.70) * 2.6 * smoothstep (0.52, 0.72, wave) * exp (-abs (q.x - sun.x) * (5.0 + 3.0 * up)) * exp (up * 1.1);
    }
    return c * (0.36 + 0.42 * uSound.x);
}

// one tear, over what is behind it.  `old`: which of the four shapes; `there`: how much of it is not lost in the haze
vec3 oneGate (vec2 p, vec3 c, vec2 middle_, float R, int old, float there)
{
    vec2 q = (p - middle_) / R * vec2 (1.0, -1.0);
    if (abs (q.x) > 1.9 || abs (q.y) > 1.7) return c;
    vec4 f = uFigure (old);
    if (f.z < 0.012) return c;
    // its edge is never still
    float loose = min (f.w * 1.6, 0.30), wob = (TILE (1, q * 0.19 + vec2 (uTime.x * 0.017, -uTime.x * 0.026), 0.0).b - 0.5) * 0.42 + (TILE (1, q * 0.61 - vec2 (uTime.x * 0.045, uTime.x * 0.031), 0.0).b - 0.5) * 0.20;
    float d = tear (q, f) + wob * loose * (0.65 + 0.7 * uSound.w), px = 1.0 / (R * uRes.y), light = uGateMore.x * there, out_ = max (d, 0.0);
    vec3 glow = gateLight ();
    c += glow * light * (0.20 * exp (-out_ * 13.0) + 0.085 * exp (-out_ * 3.2)) * smoothstep (1.05, 0.15, out_);
    if (d < px)
    {
        // (seen through a wall that has some depth, and that glows)
        vec3 w = beyond (q * 0.94);
        float wall = smoothstep (-0.13, 0.0, d), streak = TILE (1, vec2 (atan2_ (q.y, q.x) * 0.9, d * 2.2 - uTime.x * 0.10), 0.0).b;
        w = mix (w, glow * (0.10 + 1.1 * streak * streak) * (0.4 + 0.8 * light), wall * wall * 0.80);
        vec4 now = LOOK (2, q * 0.4 / max (old == 0 ? uSizes.x : (old == 1 ? uSizes.y : (old == 2 ? uSizes.z : uSizes.w)), 0.03) + 0.5, 0.0);
        float trace = old == 0 ? now.r : (old == 1 ? now.g : (old == 2 ? now.b : now.a));
        w = w * (1.0 - 0.35 * trace) + mix (glow, all3 (1.0), 0.45) * trace * trace * (0.95 + 0.35 * light);
        c = mix (c, w, smoothstep (px, -px, d) * mix (1.0, there, 0.6));
    }
    float thick = 0.010 + 0.010 * uSound.w + 0.7 * px;
    return c + mix (glow, all3 (1.0), 0.55) * exp (-d * d / (thick * thick)) * (0.5 + 1.0 * light) * there;
}

// a part of a keeper: its picture (0..1300 x 0..1150), 400 points for a unit; l: from its joint
vec4 partOf (vec2 l, vec2 corner, vec2 joint, vec2 size)
{
    vec2 a = vec2 (l.x - joint.x, joint.y - l.y) * 400.0;
    if (a.x < 1.0 || a.y < 1.0 || a.x > size.x - 1.0 || a.y > size.y - 1.0) return vec4 (0.0, 0.0, 0.0, 0.0);
    return LOOK (0, (corner + a) / vec2 (1300.0, 1150.0), max (0.0, log2 (400.0 * REACH / (uGate.z * uRes.y)) - 0.30));
}
vec3 overLit (vec3 c, vec4 paint, vec4 look, vec2 way, float mirror, vec2 l, float eyes)
{
    if (paint.a < 0.01) return c;
    vec3 m = pow (paint.rgb / paint.a, all3 (2.2)), g = look.rgb / max (look.a, 0.01);
    vec2 t = g.xy * 2.0 - 1.0;
    t = vec2 (t.x * way.x - t.y * way.y, t.x * way.y + t.y * way.x);
    vec3 n = vec3 (t.x * mirror, t.y, -sqrt (max (1.0 - dot (t, t), 0.0)));
    float day = 1.0 - uGone.z;
    vec3 light = vec3 (1.00, 0.80, 0.60) * 1.45 * max (dot (n, vec3 (-0.798, 0.339, -0.499)), 0.0) * day * (0.8 + 0.3 * uSky.w)
               + vec3 (0.42, 0.66, 1.0) * 0.55 * max (dot (n, RIM), 0.0) * day + mix (vec3 (0.34, 0.15, 0.08), vec3 (0.50, 0.42, 0.40), 0.5 + 0.5 * n.y) * 0.62 * day + vec3 (0.050, 0.066, 0.115) * uGone.z;
    // the portal's light on them
    vec2 to = vec2 ((ASIDE - l.x) * mirror, 0.60 - l.y);
    light += gateLight () * uGateMore.x * 3.4 * max (dot (n, normalize (vec3 (to, -0.22))), 0.0) / (0.55 + 2.4 * dot (to, to));
    vec3 own = m * light + vec3 (0.30, 0.95, 1.20) * smoothstep (0.30, 0.75, g.b) * eyes;
    return mix (c, own, paint.a);
}
vec2 along (vec2 l, vec2 from, vec2 way)     { l -= from; return vec2 (dot (l, way), l.y * way.x - l.x * way.y); }

vec3 keeperOver (vec2 p, vec3 c, int who)
{
    float U = uGate.z / REACH, mirror = who == 0 ? 1.0 : -1.0;
    vec2 l = vec2 ((p.x - uGate.x) * mirror / U + ASIDE, (uLens.y - p.y) / U);
    if (l.x < -0.75 || l.x > 1.15 || l.y > 1.30 || l.y < -0.12) return c;
    vec3 before = c;
    vec4 near_ = uKeeper (who * 3), far = uKeeper (who * 3 + 1), more = uKeeper (who * 3 + 2);
    // the far arm, the body, the head, the near arm.  (Where each picture lies: MarsPictures.h, keeper)
    vec2 S = vec2 (0.224, 0.575), way = normalize (far.xy - S), a = along (l, S, way);
    vec2 armC = who == 0 ? vec2 (420.0, 710.0) : vec2 (420.0, 810.0), armN = armC + vec2 (300.0, 0.0), handC = who == 0 ? vec2 (0.0, 910.0) : vec2 (680.0, 910.0), handN = who == 0 ? vec2 (340.0, 910.0) : vec2 (0.0, 1030.0);
    c = overLit (c, partOf (a, armC, vec2 (-0.12, 0.125), vec2 (300.0, 100.0)), partOf (a, armN, vec2 (-0.12, 0.125), vec2 (300.0, 100.0)), way, mirror, l, 0.0);
    way = normalize (far.zw - far.xy); a = along (l, far.xy, way);
    c = overLit (c, partOf (a, handC, vec2 (-0.10, 0.150), vec2 (340.0, 120.0)), partOf (a, handN, vec2 (-0.10, 0.150), vec2 (340.0, 120.0)), way, mirror, l, 0.0);
    vec2 bodyC = who == 0 ? vec2 (0.0, 0.0) : vec2 (840.0, 0.0), bodyN = who == 0 ? vec2 (420.0, 0.0) : vec2 (0.0, 440.0);
    c = overLit (c, partOf (l, bodyC, vec2 (-0.525, 1.0), vec2 (420.0, 440.0)), partOf (l, bodyN, vec2 (-0.525, 1.0), vec2 (420.0, 440.0)), vec2 (1.0, 0.0), mirror, l, 0.0);
    // the lamps on its chest: how loud its channel is, seven steps of three decibels
    vec2 k = vec2 (l.x - 0.155, l.y - 0.422) / vec2 (0.0165, 0.0262);
    float step_ = floor (k.y + 0.5);
    if (step_ > -0.5 && step_ < 6.5 && abs (k.x) < 1.2)
    {
        float on = step (step_ + 0.5, more.y * 7.0), r = length (vec2 (k.x, (k.y - step_) * 2.6));
        vec3 colour = step_ > 5.5 ? uHighLamp : (step_ > 3.5 ? vec3 (1.0, 0.62, 0.12) : gateLight ());
        c = mix (c, colour * (0.05 + 2.4 * on), smoothstep (1.05, 0.75, r));
    }
    vec2 neck = vec2 (0.02, 0.665), tilt = vec2 (cos (more.x), sin (more.x));
    a = along (l, neck, tilt);
    vec2 headC = who == 0 ? vec2 (420.0, 440.0) : vec2 (820.0, 440.0);
    c = overLit (c, partOf (a, headC, vec2 (-0.25, 0.546), vec2 (200.0, 270.0)), partOf (a, headC + vec2 (200.0, 0.0), vec2 (-0.25, 0.546), vec2 (200.0, 270.0)), tilt, mirror, l, more.z);
    S = vec2 (-0.224, 0.575); way = normalize (near_.xy - S); a = along (l, S, way);
    c = overLit (c, partOf (a, armC, vec2 (-0.12, 0.125), vec2 (300.0, 100.0)), partOf (a, armN, vec2 (-0.12, 0.125), vec2 (300.0, 100.0)), way, mirror, l, 0.0);
    way = normalize (near_.zw - near_.xy); a = along (l, near_.xy, way);
    c = overLit (c, partOf (a, handC, vec2 (-0.10, 0.150), vec2 (340.0, 120.0)), partOf (a, handN, vec2 (-0.10, 0.150), vec2 (340.0, 120.0)), way, mirror, l, 0.0);
    // far away as it is
    c = mix (c, hazeAt (p.x), 0.10 * step (0.0001, dot (abs (c - before), all3 (1.0))));
    // sand has blown up against it
    float mound = 0.010 + 0.100 * exp (-l.x * l.x * 7.0) + 0.030 * (TILE (1, vec2 (l.x * 0.45 + float (who) * 0.4, 0.3), 0.0).r - 0.5) + 0.035 * smoothstep (-0.1, 0.5, l.x * mirror) * exp (-l.x * l.x * 5.0);
    float slope = mix (1.04, 0.60, smoothstep (-0.30, 0.42, l.x * mirror)) * (0.80 + 0.45 * TILE (1, l * vec2 (0.9, 3.0), 0.0).b);
    vec3 sand = vec3 (0.40, 0.150, 0.066) * slope * (1.0 - 0.93 * uGone.z) + gateLight () * uGateMore.x * 0.10 * exp (-3.0 * abs (ASIDE - l.x));
    return mix (c, mix (sand, hazeAt (p.x), 0.30), smoothstep (mound, mound - 0.012, l.y) * smoothstep (0.74, 0.30, abs (l.x)));
}

// everything above the horizon
vec3 gateOver (vec2 p)
{
    vec2 q = (p - uGate.xy) / uGate.z * vec2 (1.0, -1.0), bent = p;
    if (uGate.w > 0.01 && dot (q, q) < 4.0)
    {
        // what is close to its edge is seen bent around it
        float d = tear (q, uFigure (0));
        bent -= q * vec2 (1.0, -1.0) * uGate.z * 0.16 * uGate.w * exp (-max (d, 0.0) * 7.0);
    }
    vec3 c = skyAt (bent);
    if (uGateMore.y > 0.5)
    {
        // what it was a moment ago
        float off = (abs (p.x - uGate.x) - uGate.z / REACH * 1.80) / uGateMore.z, k = clamp (floor (off + 0.5), 0.0, uGateMore.y - 1.0), size = uGate.z * (0.80 - 0.13 * k);
        vec2 at_ = vec2 (uGate.x + (p.x < uGate.x ? -1.0 : 1.0) * (uGate.z / REACH * 1.80 + k * uGateMore.z), uLens.y - size * 1.10);
        c = oneGate (p, c, at_, size, int (k) + 1, 0.80 - 0.16 * k);
    }
    c = oneGate (p, c, uGate.xy, uGate.z, 0, 1.0);
    c = keeperOver (p, c, 0);
    c = keeperOver (p, c, 1);
    float low = 1.0 - clamp ((uLens.y - p.y) / (uGate.z * 0.42), 0.0, 1.0), mist = pow (low, 2.4) * (0.62 + 0.6 * (TILE (1, vec2 (p.x / uSky.z * 0.55 + uTime.x * 0.004, low * 0.2), 0.0).b - 0.5));
    // (whatever stands there, dunes and mountains, has gone into it where the plain begins: no line between them)
    return mix (c, hazeLit (p.x), clamp (max (mist, smoothstep (0.72, 0.985, low)), 0.0, 1.0));
}

// its light on the plain (x: on the picture; below: how far under the horizon, both / height; n: which way the sand faces), and on the rover
vec3 gateOnSand (float x, float below, vec3 n)
{
    float R = max (uGate.z, 0.001), aside = (x - uGate.x) / R, down = below / R;
    float spread = exp (-abs (aside) / (0.55 + 1.5 * down)) * exp (-down * 1.05);
    return gateLight () * uGateMore.x * spread * (0.45 + 3.4 * max (dot (n, normalize (vec3 (-aside * 0.5, 0.22, 1.0))), 0.0));
}
)CODE";

} // namespace suite::gpu::shaders
