// Carbon's world for the graphics card: a jet engine of carbon fibre without its cowl.  Twenty-four bladed discs on one
// axis, from the fan (bass) to the turbine at its other end (highs), each as wide as its band is loud; between them the
// light of the core, behind them a nozzle whose petals open and a flame that grows as it gets loud.  The casing's hoops
// stand where a band at full level would reach.  A wide window lays the engine down on its stands; in a tall one it stands
// on its flame, nose up, and rises from the floor with the music.  An overload makes it cough: fire out of the fan.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const turbineWorld = R"CODE(
#define uAxis uData[8]              /* the axis' direction; half its length */
#define uSide uData[9]              /* a direction across it; how far it has turned */
#define uEye uData[10]              /* the camera's distance, its height, the floor, stands under it (1) */
#define uJet uData[11]              /* the flame: its length, its strength; how far the nozzle is open; the cough (0 none .. 1) */
CONSTANT float NOSE = 0.56;         /* the cones at both ends */
CONSTANT float TAIL = 0.50;
CONSTANT float NOZZLE = 0.62;       /* the petals behind the turbine */

float exitOf()                { return 0.27 + 0.20 * uJet.z; }
float petalOf (float k)       { return mix (0.66, exitOf(), k * k * (3.0 - 2.0 * k) * 0.5 + 0.5 * k); }       // its radius, from the turbine to its end

vec3 studio (vec3 d)
{
    // a dark room with three lamps behind cloth: a long one overhead, a strip on the left, a cool one on the right
    vec3 c = mix (vec3 (0.010, 0.010, 0.012), vec3 (0.030, 0.030, 0.034), smoothstep (-0.4, 0.7, d.y));
    if (d.y > 0.05)
    {
        vec2 p = d.xz / d.y - vec2 (0.0, -0.35);
        c += vec3 (1.0, 0.97, 0.92) * 1.5 * smoothstep (1.5, 1.1, abs (p.x)) * smoothstep (0.42, 0.24, abs (p.y));
    }
    if (d.x < -0.05)
    {
        vec2 p = d.yz / -d.x - vec2 (0.35, -0.55);
        c += vec3 (1.0, 0.95, 0.88) * 0.9 * smoothstep (0.75, 0.55, abs (p.x)) * smoothstep (0.20, 0.10, abs (p.y));
    }
    if (d.x > 0.05)
    {
        vec2 p = d.yz / d.x - vec2 (0.10, 0.30);
        c += uAlt * 0.55 * smoothstep (0.9, 0.5, abs (p.x)) * smoothstep (0.34, 0.12, abs (p.y));
    }
    return c;
}

float bandLevel (float i)     { return bandAt (int (clamp (i, 0.0, 23.0))); }
// the engine's waist: a wide fan, narrow in its middle, wider again at the turbine
float ballOf (float i)
{
    float u = clamp (i / 23.0, 0.0, 1.0), a = 1.0 - min (u / 0.55, 1.0);
    return 0.60 + 0.40 * a * sqrt (a) + 0.20 * smoothstep (0.55, 0.85, u) - 0.08 * smoothstep (0.90, 1.0, u);
}
float wideOf (float i)        { return ballOf (i) * (0.62 + 0.60 * bandLevel (i)) * (1.0 + 0.03 * uSound.w); }
float coreOf (float i)        { return 0.36 * ballOf (i); }
float caseOf (float i)        { return 1.29 * ballOf (i) + 0.045; }

// q: along the axis, away from it.  Returns the distance and which disc (less by a hundred: the shaft within; -200: the
// nose, -300: the tail)
vec2 machine (vec2 q)
{
    float thick = uAxis.w / 12.0, at = floor (q.x / thick + 12.0);
    vec2 best = vec2 (1e3, 0.0);
    LOOP for (int k = -1; k < 2; ++k)
    {
        float i = at + float (k);
        if (i < 0.0 || i > 23.0) continue;
        vec2 h = vec2 (min (thick * 0.21, 0.075), wideOf (i)), p = vec2 (abs (q.x - (i - 11.5) * thick), q.y);
        float round_ = min (h.x * 0.7, 0.05);
        vec2 d = p - h + round_;
        float s = length (max (d, all2 (0.0))) + min (max (d.x, d.y), 0.0) - round_;
        if (s < best.x) best = vec2 (s, i);
    }
    float i = clamp (at, 0.0, 23.0), shaft = max (q.y - coreOf (i), abs (q.x) - uAxis.w);
    if (shaft < best.x) best = vec2 (shaft, i - 100.0);
    // the cones: a round nose before the fan, a slender one behind the turbine
    float front = (-uAxis.w - q.x) / NOSE, back = (q.x - uAxis.w) / TAIL;
    if (front > -0.25)
    {
        float r = coreOf (0.0) * 1.10 * sqrt (max (1.0 - front * front, 0.0)), d = max ((q.y - r) * 0.72, front < 0.0 ? -front * NOSE : (front - 1.0) * NOSE);
        if (d < best.x) best = vec2 (d, -200.0);
    }
    if (back > -0.25)
    {
        float r = coreOf (23.0) * 1.15 * pow (max (1.0 - back, 0.0), 0.75), d = max ((q.y - r) * 0.72, back < 0.0 ? -back * TAIL : (back - 1.0) * TAIL);
        if (d < best.x) best = vec2 (d, -300.0);
        // the nozzle: a thin shell of petals
        float k = clamp ((q.x - uAxis.w - 0.05) / NOZZLE, 0.0, 1.0), shell = max ((abs (q.y - petalOf (k)) - 0.018) * 0.88, abs (q.x - uAxis.w - 0.05 - 0.5 * NOZZLE) - 0.5 * NOZZLE);
        if (shell < best.x) best = vec2 (shell, -400.0);
    }
    return best;
}

// what holds it: hoops around it, three rails along them, two stands on the floor
float casing (vec3 p, vec2 q)
{
    float half_ = uAxis.w, i = clamp ((q.x / half_ + 1.0) * 12.0 - 0.5, -0.6, 23.6), R = caseOf (i), every = half_ * 2.0 / 4.0;
    float s = clamp (floor (q.x / every + 0.5), -2.0, 2.0) * every, wide = abs (s) > half_ * 0.9 ? 0.050 : 0.026;
    vec2 e = abs (vec2 (q.x - s, q.y - caseOf (clamp ((s / half_ + 1.0) * 12.0 - 0.5, 0.0, 23.0)))) - vec2 (wide, 0.016) + 0.008;
    float d = length (max (e, all2 (0.0))) + min (max (e.x, e.y), 0.0) - 0.008;
    // the intake's polished lip
    d = min (d, length (vec2 ((q.x + half_ + 0.03) * 0.62, q.y - caseOf (0.0))) - 0.062);
    // the rails: seen along the axis at three places round it
    vec3 out_ = (p - uAxis.xyz * q.x) / max (q.y, 1e-3), b = uSide.xyz, c = cross (uAxis.xyz, uSide.xyz);
    float near_ = max (max (dot (out_, b * -0.766 + c * 0.643), dot (out_, b * -0.766 - c * 0.643)), dot (out_, b * 0.94 + c * 0.342 * sign (c.z)));
    float round_ = sqrt (max (2.0 - 2.0 * near_, 0.0)) * q.y;
    d = min (d, max (length (vec2 (round_, q.y - R)) - 0.024, abs (q.x) - half_) * 0.9);
    if (uEye.w > 0.5)
    {
        float k = abs (abs (q.x) - half_ * 0.5), h = clamp ((p.y - uEye.z) / max (-caseOf (q.x > 0.0 ? 18.0 : 6.0) - uEye.z, 0.05), 0.0, 1.2), lat = abs (dot (p, normalize (vec3 (-uAxis.z, 0.0, uAxis.x))));
        float leg = max (max (k - 0.050, abs (lat - 0.30 + 0.16 * h) - 0.045), max (uEye.z - p.y, p.y + caseOf (q.x > 0.0 ? 18.0 : 6.0) * 0.90));
        d = min (d, min (leg * 0.8, max (max (k - 0.11, lat - 0.44), abs (p.y - uEye.z - 0.02) - 0.02)));
    }
    return d;
}

vec2 profile (vec3 p)         { float s = dot (p, uAxis.xyz); return vec2 (s, length (p - uAxis.xyz * s)); }

// distance along the ray (negative: past it) and what is there
vec2 trace (vec3 ro, vec3 rd, int steps)
{
    // inside a barrel around it all
    float a = dot (rd, uAxis.xyz), o = dot (ro, uAxis.xyz);
    vec3 d = rd - uAxis.xyz * a, q = ro - uAxis.xyz * o;
    float A = max (dot (d, d), 1e-5), B = dot (q, d), C = dot (q, q) - 1.72 * 1.72, D = B * B - A * C;
    if (D < 0.0) return vec2 (-1.0, 0.0);
    D = sqrt (D);
    float inv = 1.0 / (abs (a) < 1e-4 ? 1e-4 : a), s0 = (-uAxis.w - NOSE - o) * inv, s1 = (uAxis.w + NOZZLE + 0.06 - o) * inv;
    float t = max (max ((-B - D) / A, min (s0, s1)), 0.0), last = min ((-B + D) / A, max (s0, s1));
    LOOP for (int i = 0; i < steps; ++i)
    {
        if (t > last) break;
        vec3 p = ro + rd * t;
        vec2 at = profile (p), h = machine (at);
        float held = casing (p, at);
        if (held < h.x) h = vec2 (held, 50.0);
        if (h.x < 0.0012 * t) return vec2 (t, h.y);
        t += max (h.x * 0.85, 0.0015 * t);
    }
    return vec2 (-1.0, 0.0);
}

vec3 surface (vec3 ro, vec3 rd, vec2 hit)
{
    vec3 p = ro + rd * hit.x;
    vec2 q = profile (p), e = vec2 (0.002, 0.0);
    if (hit.y > 40.0)
    {
        // the frame: dark titanium, lit by the bands next to it
        vec3 n = all3 (0.0);
        LOOP for (int k = 0; k < 4; ++k)
        {
            vec3 o = 0.002 * vec3 (k == 0 || k == 3 ? 1.0 : -1.0, k >= 2 ? 1.0 : -1.0, k == 1 || k == 3 ? 1.0 : -1.0);
            n += o * casing (p + o, profile (p + o));
        }
        n = normalize (n);
        float l = bandsAt (clamp (q.x / uAxis.w * 0.5 + 0.5, 0.0, 1.0)), facing_ = max (dot (n, -rd), 0.0), brushed = TILE (1, vec2 (q.x * 0.35, q.y * 3.0), 0.0).a;
        vec3 in_ = -normalize (p - uAxis.xyz * q.x);
        vec3 metal_ = vec3 (0.030, 0.031, 0.034) * (0.5 + 0.8 * brushed) * (0.35 + 0.65 * max (n.y, 0.0)) + studio (reflect (rd, n)) * (0.16 + 0.60 * pow (1.0 - facing_, 5.0)) * (0.6 + 0.6 * brushed);
        return metal_ + heat (l) * l * l * 0.55 * max (dot (n, in_), 0.0);
    }
    if (hit.y < -150.0)
    {
        vec2 a = vec2 (machine (q + e.xy).x - machine (q - e.xy).x, machine (q + e.yx).x - machine (q - e.yx).x);
        vec3 o = (p - uAxis.xyz * q.x) / max (q.y, 1e-3), n = normalize (uAxis.xyz * a.x + o * a.y);
        float facing_ = max (dot (n, -rd), 0.0), round2 = atan2_ (dot (o, cross (uAxis.xyz, uSide.xyz)), dot (o, uSide.xyz)) + uSide.w;
        vec3 seen_ = studio (reflect (rd, n)) * (0.06 + 0.94 * pow (1.0 - facing_, 5.0)) * 1.8;
        if (hit.y < -350.0)                 // the petals: each its own sheet, straw, purple and blue from the heat; inside they glow
        {
            float k = clamp ((q.x - uAxis.w - 0.05) / NOZZLE, 0.0, 1.0), at = fract (round2 * 16.0 / 6.28318) - 0.5, seam = smoothstep (0.44, 0.49, abs (at)), brushed = TILE (1, vec2 (q.x * 1.6, round2 * 1.3), 0.0).a;
            vec3 tint = mix (vec3 (0.80, 0.62, 0.42), mix (vec3 (0.62, 0.42, 0.72), vec3 (0.36, 0.52, 0.95), smoothstep (0.45, 0.8, k)), smoothstep (0.15, 0.5, k));
            bool within = q.y < petalOf (k);
            vec3 m = vec3 (0.050, 0.048, 0.050) * (0.4 + 0.8 * brushed) * (0.35 + 0.65 * max (n.y, 0.0)) + seen_ * (1.2 + 1.2 * brushed) * tint * (1.0 + 0.8 * at);
            if (within) m = m * 0.3 + mix (vec3 (1.0, 0.24, 0.04), mix (uAlt, all3 (1.0), 0.5), k * k) * uJet.y * (0.035 + 0.75 * k * k) * (0.6 + 0.8 * abs (at));
            else m += vec3 (1.0, 0.26, 0.05) * uJet.y * uJet.y * smoothstep (0.55, 1.0, k) * 0.30;                // (its end red-hot when it is loud)
            return m * (1.0 - 0.85 * seam);
        }
        if (hit.y < -250.0)                 // the tail: metal gone blue and brown in the heat
        {
            float k = clamp ((q.x - uAxis.w) / TAIL, 0.0, 1.0);
            return vec3 (0.045, 0.040, 0.042) * (0.4 + 0.6 * max (n.y, 0.0)) + seen_ * 1.6 * mix (vec3 (0.75, 0.55, 0.40), vec3 (0.45, 0.55, 0.95), k) + mix (uAlt, all3 (1.0), 0.3) * uJet.y * (0.06 + 0.5 * k * k);
        }
        // the nose: lacquered, with the white swirl that shows it turning
        float k = clamp ((-uAxis.w - q.x) / NOSE, 0.0, 1.0), swirl = abs (fract (round2 / 6.28318 + k * 0.85) - 0.5), line_ = smoothstep (0.055 + 0.03 * k, 0.035, swirl * (1.0 - k * 0.55)) * smoothstep (0.03, 0.12, k) * smoothstep (1.0, 0.93, k);
        return vec3 (0.012, 0.012, 0.014) * (0.35 + 0.65 * max (n.y, 0.0)) + seen_ + line_ * vec3 (0.62, 0.62, 0.60) * (0.25 + 0.75 * max (dot (n, normalize (vec3 (-0.35, 1.0, -0.45))), 0.0));
    }
    bool shaft = hit.y < -1.0;
    float i = shaft ? hit.y + 100.0 : hit.y, lvl = bandLevel (i), thick = uAxis.w / 12.0;
    vec3 glow = heat (lvl) * (0.05 + 2.6 * lvl * lvl);
    if (shaft)
    {
        // the core: a rod of light, its colour running from band to band
        float s = q.x / thick + 11.5, l = bandsAt ((s + 0.5) / 24.0), facing = max (dot (normalize (p - uAxis.xyz * q.x), -rd), 0.0);
        float flow = TILE (1, vec2 (q.x * 0.21 - uTime.x * 0.05, atan2_ (p.z, p.y + 1e-4) * 0.16 + uTime.x * 0.02), 0.0).b;
        return heat (l) * (0.03 + 2.3 * l * l) * (0.25 + 0.75 * facing * facing) * (0.55 + 0.9 * flow) * (0.8 + 0.7 * uSound.w);
    }
    vec2 g = vec2 (machine (q + e.xy).x - machine (q - e.xy).x, machine (q + e.yx).x - machine (q - e.yx).x);
    vec3 out_ = (p - uAxis.xyz * q.x) / max (q.y, 1e-3), n = normalize (uAxis.xyz * g.x + out_ * g.y), round_ = cross (uAxis.xyz, out_);
    // its blades: swept back towards the rim, each turned a little, light from behind between them
    float inner = coreOf (i), wide = max (wideOf (i), inner + 0.05), u = clamp ((q.y - inner) / (wide - inner), 0.0, 1.0);
    // the weave: two over, two under; each thread shines across its own direction
    float turn = atan2_ (dot (out_, cross (uAxis.xyz, uSide.xyz)), dot (out_, uSide.xyz)) + uSide.w * (mod (i, 2.0) < 0.5 ? 1.0 : -0.6);      // (every other one turns against it)
    float flat_ = abs (dot (n, uAxis.xyz)), fine = pixelAt (hit.x) * 20.0;
    vec2 w = vec2 (turn * 84.0 / 6.28318, mix (q.x, q.y, step (0.7, flat_)) * 20.0), cell = floor (w), f = fract (w);
    float over = step (1.5, mod (cell.x + cell.y, 4.0)), coarse = smoothstep (0.10, 0.36, fine);
    float many = i < 0.5 ? 18.0 : 26.0, blade = fract ((turn + u * u * (i < 0.5 ? 0.62 : 0.34)) * many / 6.28318) - 0.5, thin = smoothstep (0.45, 0.16, pixelAt (hit.x) * many / (6.28318 * max (q.y, 0.1)));
    float face = step (0.7, flat_) * thin, slot = smoothstep (0.33, 0.42, abs (blade)) * smoothstep (0.03, 0.09, u) * smoothstep (0.97, 0.90, u) * face;
    n = normalize (n + round_ * blade * 1.5 * face * smoothstep (0.02, 0.10, u));
    vec3 along = over > 0.5 ? round_ : (flat_ > 0.7 ? out_ : uAxis.xyz), v = -rd, l = normalize (vec3 (-0.35, 1.0, -0.45)), h = normalize (l + v);
    float bow = over > 0.5 ? f.y - 0.5 : f.x - 0.5, th = dot (normalize (along + n * bow * 0.5), h);
    float thread = pow (max (1.0 - th * th, 0.0), 26.0) * (1.0 - smoothstep (0.35, 0.5, abs (bow)) * 0.7);
    thread = mix (thread, 0.16, coarse);                 // (threads finer than the picture's points: their average)
    vec3 c = vec3 (0.012, 0.012, 0.014) * (0.35 + 0.65 * max (n.y, 0.0)) + vec3 (0.085, 0.085, 0.095) * thread * (0.30 + 0.70 * max (dot (n, l), 0.0));
    // clear lacquer over it
    float facing = max (dot (n, v), 0.0), mirror = 0.045 + 0.955 * pow (1.0 - facing, 5.0);
    c += studio (reflect (rd, n)) * mirror * 1.9;
    // the light from between the discs on their faces, deeper in the stronger; and nothing else reaches in there
    float depth = q.y - inner, open = clamp ((q.y / max (wideOf (i), 0.05) - 0.55) * 2.4, 0.06, 1.0);
    c *= mix (1.0, open, step (0.7, flat_));
    float other = bandLevel (i + (dot (n, uAxis.xyz) > 0.0 ? 1.0 : -1.0));
    c += (glow * 0.7 + heat (other) * 1.6 * other * other) * exp (-max (depth, 0.0) * 5.0) * step (0.5, flat_) * 0.42;
    // between two blades one looks into the engine
    c = mix (c, heat (other) * (0.02 + 1.5 * other * other) * (0.30 + 0.70 * exp (-max (depth, 0.0) * 2.6)), slot * 0.92);
    c += vec3 (0.20, 0.20, 0.21) * smoothstep (0.045, 0.0, abs (blade + 0.335)) * face * smoothstep (0.05, 0.2, u) * (0.25 + 0.75 * max (dot (n, l), 0.0)) * (0.4 + 1.2 * thread);       // the blade's cut edge
    // a line of light set into the rim, in dashes: one sees it turn
    float rim = smoothstep (0.30, 0.16, abs (q.x - (i - 11.5) * thick) / min (thick * 0.21, 0.075)) * step (0.8, g.y / max (length (g), 1e-5));
    float dash = smoothstep (0.06, 0.10, abs (fract (turn * 12.0 / 6.28318 + i * 0.37) - 0.5));
    c += rim * dash * heat (lvl) * (0.04 + 1.9 * lvl * lvl * lvl) * (1.0 + 1.2 * uSound.w);
    return c;
}

vec4 shade (vec2 at)
{
    vec2 slope = slopeAt (vec2 (at.x, uRes.y - at.y) / uRes.y, 0.0);
    vec3 ro = vec3 (0.0, uEye.y, -uEye.x), front = normalize (-ro), up = normalize (vec3 (0.0, front.z, -front.y));
    vec3 rd = normalize (front + vec3 (slope.x, 0.0, 0.0) + up * slope.y);
    vec2 hit = trace (ro, rd, 72);
    vec3 c;
    if (hit.x > 0.0) c = surface (ro, rd, hit);
    else
    {
        // the wall behind, and the floor of black glass
        float spot = length ((slope - vec2 (0.0, 0.03)) * vec2 (min (1.0, 1.4 / max (uAxis.w * abs (uAxis.x), 1.0)), 1.0));
        c = vec3 (0.030, 0.030, 0.034) * exp (-spot * spot * 6.0) + vec3 (0.0035, 0.0035, 0.004);
        float t = rd.y < -1e-3 ? (uEye.z - ro.y) / rd.y : -1.0;
        if (t > 0.0)
        {
            vec3 p = ro + rd * t, r = vec3 (rd.x, -rd.y, rd.z);
            float grain = TILE (1, p.xz * 0.11, 0.0).b - 0.5;
            r = normalize (r + vec3 (grain * 0.035, 0.0, grain * 0.035));
            float far = smoothstep (3.0, 13.0, length (p.xz)), mirror = 0.10 + 0.90 * pow (1.0 - max (-rd.y, 0.0), 5.0);
            vec3 seen = c * 0.4;
            vec2 m = trace (p, r, 34);
            if (m.x > 0.0) seen = surface (p, r, m) * exp (-m.x * 0.22);
            // its shadow, and the light it sheds
            float s = clamp (dot (p, uAxis.xyz) / uAxis.w, -1.0, 1.0), lit = bandsAt (s * 0.5 + 0.5);
            float away = length (p - uAxis.xyz * s * uAxis.w - vec3 (0.0, uEye.z, 0.0) * (1.0 - abs (uAxis.y)));
            vec3 floor_ = vec3 (0.009, 0.009, 0.010) * smoothstep (0.0, 2.2, away) + heat (lit) * lit * lit * 0.055 / (0.6 + away * away);
            if (uEye.w < 0.5)
            {
                // the flame strikes the floor: a white spot, and what runs off from it in rings
                vec2 o = p.xz - uAxis.xz / max (-uAxis.y, 0.2) * -uEye.z;
                float r2 = length (o), reach = clamp ((uJet.x + uAxis.w + NOZZLE + uEye.z) / 0.9 + 0.75, 0.0, 1.0), ring = 0.6 + 0.4 * sin (r2 * 9.0 - uTime.x * 13.0) * TILE (1, vec2 (atan2_ (o.x, o.y) * 0.32, r2 * 0.2 - uTime.x * 0.4), 0.0).b * 1.6;
                floor_ += (mix (uAlt, vec3 (0.35, 0.55, 1.0), 0.45) * exp (-r2 * 1.5) * 1.1 * ring + mix (uAlt, all3 (1.0), 0.75) * exp (-r2 * r2 * 7.0) * 2.2) * uJet.y * reach;
            }
            c = mix (floor_ + seen * mirror * 2.0, c, far);
        }
    }
    // its light in the air: where the ray passes nearest to the axis
    float b = dot (rd, uAxis.xyz), e0 = dot (ro, uAxis.xyz), on = (e0 - b * dot (rd, ro)) / max (1.0 - b * b, 1e-3), s = clamp (on, -uAxis.w, uAxis.w), lvl = bandsAt (s / uAxis.w * 0.5 + 0.5);
    float t2 = max (dot (uAxis.xyz * s - ro, rd), 0.0), gap = length (ro + rd * t2 - uAxis.xyz * s);
    c += heat (lvl) * lvl * lvl * (0.030 + 0.05 * uSound.w) * exp (-gap * 1.9);
    // the flame: a white heart in blue, tight and wide by turns, a bright knot standing in every waist
    float from = uAxis.w + NOZZLE - 0.10, z = clamp (on, from, from + uJet.x);
    t2 = max (dot (uAxis.xyz * z - ro, rd), 0.0);
    if (hit.x < 0.0 || hit.x > t2 - 0.12)
    {
        vec3 near_ = ro + rd * t2 - uAxis.xyz * z;
        gap = length (near_);
        float k = (z - from) / max (uJet.x, 0.05), apart = 0.30 + 0.16 * uJet.z, wave_ = 0.5 + 0.5 * cos ((z - from) * 6.28318 / apart);
        float torn = TILE (1, vec2 (z * 0.55 - uTime.x * 1.7, dot (near_, uSide.xyz) * 0.8 + 0.3), 0.0).b - 0.5;
        float R = exitOf() * (0.92 - 0.62 * k) * (0.74 + 0.30 * (1.0 - wave_) * (1.0 - k)) * (1.0 + 0.55 * torn * (0.35 + k)) + 0.012;
        float knots = pow (wave_, 5.0) * exp (-k * 1.6), flick = 0.86 + 0.28 * TILE (1, vec2 (uTime.x * 0.9, uTime.x * 0.35), 0.0).b, x = gap / R;
        vec3 blue = mix (uAlt, vec3 (0.35, 0.55, 1.0), 0.45), hot_ = mix (uAlt, all3 (1.0), 0.75);
        vec3 flame = blue * exp (-x * x) * 0.75 + vec3 (1.0, 0.36, 0.09) * exp (-(x - 1.0) * (x - 1.0) * 9.0) * 0.30 * (1.0 - k) + hot_ * exp (-x * x * 6.0) * (0.55 + 3.2 * knots) + hot_ * knots * exp (-x * x * 2.2) * 0.7;
        c += (flame * (1.0 - k * k) * 1.25 + blue * 0.07 * exp (-gap * 2.2)) * uJet.y * flick;
    }
    // the cough: fire rolls out of the fan
    if (uJet.w > 0.01)
    {
        z = clamp (on, -uAxis.w - 1.3 * uJet.w, -uAxis.w + 0.10);
        t2 = max (dot (uAxis.xyz * z - ro, rd), 0.0);
        if (hit.x < 0.0 || hit.x > t2 - 0.9)
        {
            vec3 near_ = ro + rd * t2 - uAxis.xyz * z;
            gap = length (near_);
            float k = (-uAxis.w + 0.10 - z) / (1.4 * uJet.w), n = TILE (1, vec2 (z * 0.45 + uTime.x * 1.1, dot (near_, uSide.xyz) * 0.55 + dot (near_, cross (uAxis.xyz, uSide.xyz)) * 0.4), 0.0).b, R = (0.62 + 0.55 * k) * (0.55 + 0.9 * n);
            c += mix (vec3 (1.0, 0.30, 0.05), vec3 (1.0, 0.80, 0.45), exp (-gap * 3.0)) * exp (-gap * gap / (R * R)) * (1.0 - k * 0.7) * 2.4 * uJet.w * (0.4 + 1.2 * n);
        }
    }
    return vec4 (max (c, all3 (0.0)), 0.0);
}
)CODE";

} // namespace suite::gpu::shaders
