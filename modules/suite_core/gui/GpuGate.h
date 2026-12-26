// The portal of Rust's world for the graphics card: a tear in the evening sky that opens as far as the sound is loud, in
// the shape that the sound has on an X-Y screen (upright for mono, broad for a wide mix, lying down when the channels
// work against each other), and through it a world that has not rusted.  Two old excavators hold it open, one for each
// channel: they pull it apart with all their weight, and in silence they let go of it.
// Between marsAir and marsWorld (GpuMars.h); scene::marsFrame gives the numbers, the figure itself comes as uTexture2.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const marsGate = R"CODE(
#define uGate uData[40]             /* its middle, how far it may reach each way (all / height, y down), how far open it is (0: shut .. 1) */
#define uGateMore uData[41]         /* its light, how large its figure is drawn, -, how firmly it is held (0: asleep .. 1) */
#define uFigure uData[42]           /* its shape: the long axis (right, up), half its length, half its width (1: as far as it may reach) */
#define uKeeper(i) uData[46 + (i)]  /* 46..51 for each of the two: near elbow and hand; far elbow and hand (in its own units, from its waist, towards the portal); its head's tilt, how loud its channel is (0..1), its eyes' light, how far it leans back */
CONSTANT float REACH = 0.55;        /* half the portal's height in the keepers' units */
CONSTANT float ASIDE = 0.80;        /* how far from its middle they stand */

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

// the tear, over what is behind it
vec3 gate (vec2 q, vec3 c)
{
    vec4 f = uFigure;
    if (f.z < 0.012) return c;
    // its edge is never still
    float loose = min (f.w * 1.6, 0.30), wob = (TILE (1, q * 0.19 + vec2 (uTime.x * 0.017, -uTime.x * 0.026), 0.0).b - 0.5) * 0.42 + (TILE (1, q * 0.61 - vec2 (uTime.x * 0.045, uTime.x * 0.031), 0.0).b - 0.5) * 0.20;
    float d = tear (q, f) + wob * loose * (0.65 + 0.7 * uSound.w), px = 1.0 / (uGate.z * uRes.y), light = uGateMore.x, out_ = max (d, 0.0);
    vec3 glow = gateLight ();
    c += glow * light * (0.20 * exp (-out_ * 13.0) + 0.085 * exp (-out_ * 3.2)) * smoothstep (1.05, 0.15, out_);
    if (d < px)
    {
        // (seen through a wall that has some depth, and that glows)
        vec3 w = beyond (q * 0.94);
        float wall = smoothstep (-0.13, 0.0, d), streak = TILE (1, vec2 (atan2_ (q.y, q.x) * 0.9, d * 2.2 - uTime.x * 0.10), 0.0).b;
        w = mix (w, glow * (0.10 + 1.1 * streak * streak) * (0.4 + 0.8 * light), wall * wall * 0.80);
        float trace = LOOK (2, q * 0.4 / max (uGateMore.y, 0.03) + 0.5, 0.0).r;
        w = w * (1.0 - 0.35 * trace) + mix (glow, all3 (1.0), 0.45) * trace * trace * (0.95 + 0.35 * light);
        c = mix (c, w, smoothstep (px, -px, d));
    }
    float thick = 0.010 + 0.010 * uSound.w + 0.7 * px;
    return c + mix (glow, all3 (1.0), 0.55) * exp (-d * d / (thick * thick)) * (0.5 + 1.0 * light);
}

// a part of a keeper over what is there: `l`: from the joint it turns on, `way`: where its right is; its colour and, beside it,
// which way it faces, how much sun gets there and what glows lie at `colour` and `look` on the sheet (1904 x 1600, 560 points for a unit)
vec2 along (vec2 l, vec2 from, vec2 way)     { l -= from; return vec2 (dot (l, way), l.y * way.x - l.x * way.y); }
vec3 part (vec3 c, vec2 l, vec2 joint, vec2 size, vec2 colour, vec2 look, vec2 way, float mirror, vec2 to, float glows)
{
    vec2 a = vec2 (l.x - joint.x, joint.y - l.y) * 560.0;
    float lod = max (0.0, log2 (560.0 * REACH / (uGate.z * uRes.y)) - 0.30), edge = 0.5 + exp2 (lod);         // (as coarse as it is seen, the next part would bleed in)
    if (a.x < edge || a.y < edge || a.x > size.x - edge || a.y > size.y - edge) return c;
    vec4 paint = LOOK (0, (colour + a) / vec2 (1904.0, 1600.0), lod);
    if (paint.a < 0.01) return c;
    vec4 g = LOOK (0, (look + a) / vec2 (1904.0, 1600.0), lod);
    g.rgb /= max (g.a, 0.01);
    vec3 m = pow (paint.rgb / paint.a, all3 (2.2));
    vec2 t = g.xy * 2.0 - 1.0;
    t = vec2 (t.x * way.x - t.y * way.y, t.x * way.y + t.y * way.x);
    vec3 n = vec3 (t.x * mirror, t.y, -sqrt (max (1.0 - dot (t, t), 0.0))), sun = vec3 (-0.798, 0.339, -0.499), rim = RIM;
    float day = 1.0 - uGone.z, sees = min (g.z * 2.222, 1.0) * (1.0 - smoothstep (0.55, 0.80, g.z)), hot = smoothstep (0.55, 0.90, g.z);
    vec3 light = vec3 (1.00, 0.80, 0.60) * 2.10 * max (dot (n, sun), 0.0) * sees * day * (0.8 + 0.3 * uSky.w)
               + vec3 (0.42, 0.66, 1.0) * 0.50 * max (dot (n, rim), 0.0) * day + mix (vec3 (0.30, 0.13, 0.07), vec3 (0.46, 0.41, 0.42), 0.5 + 0.5 * n.y) * 0.62 * day + vec3 (0.050, 0.066, 0.115) * uGone.z;
    // the portal's light on them
    vec3 from = normalize (vec3 (to * vec2 (mirror, 1.0), -0.24));
    float near_ = uGateMore.x / (0.42 + 2.3 * dot (to, to));
    light += gateLight () * near_ * 3.6 * max (dot (n, from), 0.0);
    // worn iron shines where it turns to either
    float s1 = pow (max (dot (n, normalize (sun - vec3 (0.0, 0.0, 1.0))), 0.0), 22.0) * sees * day, s2 = pow (max (dot (n, normalize (from - vec3 (0.0, 0.0, 1.0))), 0.0), 22.0) * near_;
    vec3 own = m * light + (vec3 (1.0, 0.86, 0.68) * 0.34 * s1 + gateLight () * 0.42 * s2) * (0.25 + 1.5 * m) + vec3 (0.30, 0.95, 1.20) * hot * glows;
    return mix (c, own, paint.a);
}

// the one of the two that stands on this side of the portal
vec3 keeperOver (vec2 p, vec3 c)
{
    int who = p.x < uGate.x ? 0 : 1;
    float U = uGate.z / REACH, mirror = who == 0 ? 1.0 : -1.0, k_ = float (who);
    vec2 l = vec2 ((p.x - uGate.x) * mirror / U + ASIDE, (uLens.y - p.y) / U);
    if (l.x < -0.75 || l.y > 1.36 || l.y < -0.05) return c;
    vec3 before = c;
    vec4 near_ = uKeeper (who * 3), far = uKeeper (who * 3 + 1), more = uKeeper (who * 3 + 2);
    // the far arm, the body, the head, the near arm and the cap over its shoulder.  (Where each picture lies: MarsPictures.h, keeper)
    vec2 lean = vec2 (cos (more.w), sin (more.w)), hip = vec2 (0.0, 0.06), to = vec2 (ASIDE - l.x, 0.60 - l.y), row = vec2 (0.0, 616.0 * k_), arms = vec2 (800.0 * k_, 1232.0), hands = vec2 (880.0 * k_, 1400.0);
    vec2 up = vec2 (-lean.y, lean.x), farS = hip + lean * 0.241 + up * 0.565, nearS = hip - lean * 0.241 + up * 0.565, b = along (l, hip, lean) + hip;
    float grip = uGateMore.x * uGateMore.w;
    LOOP for (int i = 0; i < 7; ++i)
    {
        // where its joint is, where its right is, how much shorter it is seen (an arm that also comes towards us), and its pictures
        vec2 S = farS, way = far.xy - farS, joint = vec2 (-0.13, 0.15), size = vec2 (400.0, 168.0), colour = arms, look = arms + vec2 (400.0, 0.0);
        float glows = grip, whole = 0.46;
        if (i == 4) { S = nearS; way = near_.xy - nearS; }
        else if (i == 1 || i == 5) { S = i == 1 ? far.xy : near_.xy; way = (i == 1 ? far.zw : near_.zw) - S; whole = 0.56; joint = vec2 (-0.12, 0.17); size = vec2 (440.0, 200.0); colour = hands; look = hands + vec2 (440.0, 0.0); }
        else if (i > 0) way = lean;
        if (i == 2) { S = all2 (0.0); joint = vec2 (-0.60, 1.10); size = vec2 (672.0, 616.0); colour = row; look = row + vec2 (672.0, 0.0); }
        if (i == 3) { S = hip + lean * 0.008 + up * 0.785; way = vec2 (cos (more.x), sin (more.x)); joint = vec2 (-0.2143, 0.468); size = vec2 (240.0, 324.0); colour = row + vec2 (1344.0, 0.0); look = row + vec2 (1584.0, 0.0); glows = more.z; }
        if (i == 6) { S = nearS; joint = vec2 (-0.25, 0.26); size = vec2 (280.0, 280.0); colour = row + vec2 (1344.0, 330.0); look = row + vec2 (1624.0, 330.0); }
        float long_ = max (length (way), 0.001);
        way /= long_;
        vec2 a = i == 2 ? b : along (l, S, way);
        if (i < 2 || i == 4 || i == 5) a.x *= whole / long_;
        c = part (c, a, joint, size, colour, look, way, mirror, to, glows);
        if (i == 2)
        {
            // behind the window in its chest there is a fire: fiercer the louder it is
            vec2 k = vec2 (b.x - 0.194, b.y - 0.525) / vec2 (0.034, 0.118);
            float flame = TILE (1, vec2 (k.x * 0.11 + k_ * 0.5, k.y * 0.16 - uTime.x * 0.21), 0.0).b, high_ = 0.5 + 0.5 * k.y;
            if (abs (k.x) < 1.0 && abs (k.y) < 1.0)
                c += vec3 (1.0, 0.36, 0.07) * (0.10 + 2.0 * more.y + 0.8 * uSound.w * more.y) * uGateMore.w * smoothstep (0.30 + 0.45 * high_, 0.62 + 0.45 * high_, flame + 0.22) * smoothstep (1.0, 0.8, max (abs (k.x), abs (k.y)));
        }
    }
    // seven lamps along the plate of its shoulder: how loud its channel is, in steps of three decibels
    vec2 s_ = along (l, nearS, lean);
    if (dot (s_, s_) < 0.07) LOOP for (int i = 0; i < 7; ++i)
    {
        float a = 0.832 + 0.33 * float (i - 3), px = 1.0 / (U * uRes.y), far_ = length (s_ - 0.225 * vec2 (-0.170 - 0.4768 * cos (a) + 0.6784 * sin (a), 0.344 - 0.5418 * cos (a)));
        vec3 lamp = i > 5 ? uHighLamp : (i > 3 ? vec3 (1.0, 0.62, 0.12) : gateLight ());
        c = mix (c, lamp * (0.03 + 2.6 * step (float (i) + 0.5, more.y * 7.0)), smoothstep (0.024 + 0.6 * px, 0.024 - 0.6 * px, far_));
    }
    // far away as it is, more of it lost the lower it stands
    c = mix (c, hazeAt (p.x), (0.05 + 0.20 * exp (-max (l.y, 0.0) * 4.5)) * step (0.0001, dot (abs (c - before), all3 (1.0))));
    // sand has blown up against it
    float mound = 0.006 + 0.068 * exp (-l.x * l.x * 6.0) + 0.030 * (TILE (1, vec2 (l.x * 0.45 + k_ * 0.4, 0.3), 0.0).r - 0.5) + 0.050 * exp (-(l.x + 0.30 * mirror) * (l.x + 0.30 * mirror) * 22.0);
    float slope = mix (1.04, 0.60, smoothstep (-0.30, 0.42, l.x * mirror)) * (0.80 + 0.45 * TILE (1, l * vec2 (0.9, 3.0), 0.0).b);
    vec3 sand = vec3 (0.40, 0.150, 0.066) * slope * (1.0 - 0.93 * uGone.z) + gateLight () * uGateMore.x * 0.10 * exp (-3.0 * abs (ASIDE - l.x));
    return mix (c, mix (sand, hazeAt (p.x), 0.30), smoothstep (mound, mound - 0.012, l.y) * smoothstep (0.78, 0.34, abs (l.x)));
}

// everything above the horizon
vec3 gateOver (vec2 p)
{
    vec2 q = (p - uGate.xy) / uGate.z * vec2 (1.0, -1.0), bent = p;
    bool close = abs (q.x) < 1.9 && abs (q.y) < 1.7;
    if (uGate.w > 0.01 && close)
        // what is close to its edge is seen bent around it
        bent -= q * vec2 (1.0, -1.0) * uGate.z * 0.16 * uGate.w * exp (-max (tear (q, uFigure), 0.0) * 7.0);
    vec3 c = skyAt (bent);
    if (close) c = gate (q, c);
    c = keeperOver (p, c);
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
