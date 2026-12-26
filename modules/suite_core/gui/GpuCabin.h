// The inside of Night Drive's car, for the graphics card: the dashboard with its hood over the dials, the wheel, the
// console, the pillars, the mirror and the dice, all solid and lit by what is really there: the street lamps passing
// over (their light comes in through the glass, so the shadows of the roof and the pillars sweep across), the dials,
// the radio, the line of light under the pad and the brake lights ahead.  The needles, the scales, the numbers and
// the spectrum are not here: the same code as always draws those on top, exactly.
//
// Space: x to the right, y DOWN, z away from the driver, in heights of the dashboard's own picture; at z = 0 (the
// dials' plane) it is the picture itself, so what the processor draws on top falls exactly in place.
#pragma once

namespace suite::gpu::shaders
{

static const char* const cabinShape = R"CODE(
#define uCab uData[46]              /* the dashboard's picture: x, y, its height, its width / height */
#define uEye uData[47]              /* where we look from: x, y, distance; the wheel's angle */
#define uDials uData[48]            /* middle of the two, half the way between them, radius; numbers beside them (1) */
#define uRadio uData[49]            /* centre x, y, half width, half height */
#define uMirror uData[50]           /* the same, in heights of the whole picture */
#define uHang uData[51]             /* the dice: where they hang from x, y; their size; the roof's edge */
#define uDie(i) uData[52 + i]       /* 52, 53: centre x, y, angle */
#define uShow uData[54]             /* revs, flash, the car behind (0..1), clipping */
#define uAhead uData[55]            /* the red of the cars ahead: direction x, y, z; strength */
#define uVents uData[57]            /* beside the radio: the left one's middle, half its width (0: none), the right one's */
#define uBonnet uData[56]           /* a tall window: crown x, crown y, how far down to the dash; 0: none */

float roundBox (vec2 p, vec2 b, float r)  { vec2 q = abs (p) - b + r; return length (max (q, 0.0)) + min (max (q.x, q.y), 0.0) - r; }
float carve (float a, float b, float k)   { return -smin (-a, b, k); }              // a without b, its edge rounded
float both (float a, float b, float k)    { return -smin (-a, -b, k); }

float lipAt (float x)       { float t = x / uCab.w - 0.5; return 0.750 + 0.045 * t * t; }
float padDepth()            { return uEye.z * ((0.755 - uEye.y) / (0.700 - uEye.y) - 1.0); }        // its far edge shows at 0.70
vec2 wheelMiddle()          { return vec2 (uDials.x, 1.262); }
CONSTANT float RIM = 0.587;
CONSTANT float HOOD = 0.862;
// the wheel stands nearer than the dials: made smaller there, it shows at its size on the picture
float wheelZ()              { return -0.24 * uEye.z; }

float padShape (vec3 p)
{
    float deep = padDepth();
    float d = roundBox (vec2 (p.z - deep * 0.5 + 0.012, p.y - lipAt (p.x) - 0.030), vec2 (deep * 0.5 + 0.012, 0.030), 0.024);
    // open where the dials are: they are seen whole
    float s = roundBox (vec2 (p.x - uDials.x, p.y - HOOD), vec2 (uDials.y + uDials.z + 0.055, 0.165), 0.125);
    return carve (d, max (s, p.z - 0.06), 0.006);
}
float frontShape (vec3 p)   { return max (0.030 + 0.16 * max (p.y - 0.86, 0.0) - p.z, lipAt (p.x) + 0.03 - p.y); }

float hoodShape (vec3 p)
{
    vec2 q = vec2 (p.x - uDials.x, p.y - HOOD);
    float s = roundBox (q, vec2 (uDials.y + uDials.z + 0.055, 0.165), 0.125);
    float front = mix (-0.030, -0.012, smoothstep (0.74, 0.95, p.y));                 // the top reaches out over the dials
    float d = both (s - 0.020, front - p.z, 0.016);
    return max (carve (d, max (s, p.z), 0.010), p.z - 0.06) * 0.86;
}

float bezelShape (vec3 p)
{
    vec2 q = vec2 (abs (p.x - uDials.x) - uDials.y, p.y - 0.860);
    float d = length (vec2 (length (q) - uDials.z * 1.17, (p.z + 0.004) * 0.7)) - 0.0065;
    if (uDials.w > 0.5)                                                               // the two little displays beside the wheel
    {
        vec2 e = vec2 (abs (p.x - uDials.x) - 0.86, p.y - 0.860);
        float s = roundBox (e, vec2 (0.235, 0.058), 0.022);
        d = min (d, carve (max (s - 0.012, abs (p.z - 0.02) - 0.028), max (s, p.z - 0.018), 0.004));
    }
    return d;
}

float consoleShape (vec3 p)
{
    vec2 q = p.xy - uRadio.xy;
    float s = roundBox (q, uRadio.zw, 0.014);
    float d = carve (max (roundBox (q, uRadio.zw + 0.017, 0.026), abs (p.z - 0.02) - 0.040), max (s, p.z), 0.004);        // the radio, its glass at z = 0
    // the air vents on both sides of it, their slats inside
    vec2 one = p.x < uRadio.x ? uVents.xy : uVents.zw, v = vec2 (p.x - one.x, q.y);
    float hole = one.y > 0.0 ? roundBox (v, vec2 (one.y, 0.054), 0.016) : 1.0;
    float vent = carve (max (hole - 0.009, abs (p.z - 0.02) - 0.034), max (hole, p.z - 0.055), 0.004);
    float slat = abs (mod (v.y + 0.0135, 0.027) - 0.0135);
    vent = min (vent, max (length (vec2 (max (slat - 0.0015, 0.0), max (abs (p.z - 0.018) - 0.018, 0.0))) - 0.0022, hole));
    d = min (d, vent);
    // the two round ones at the ends
    vec2 e = vec2 (min (abs (p.x - 0.048 * uCab.w), abs (p.x - 0.950 * uCab.w)), p.y - 0.872);
    float ring = length (e) - 0.060;
    float round_ = carve (max (ring, abs (p.z - 0.01) - 0.034), max (ring + 0.011, p.z - 0.05), 0.004);
    round_ = min (round_, max (length (vec2 (max (abs (mod (atan2_ (e.y, e.x) * 1.9099 + 0.5, 1.0) - 0.5) * length (e) * 0.5236 - 0.001, 0.0), max (abs (p.z - 0.022) - 0.010, 0.0))) - 0.002, ring + 0.010));
    round_ = min (round_, max (length (e) - 0.014, 0.006 - p.z));
    d = min (d, round_);
    // two knobs under the radio
    vec2 k = vec2 (abs (q.x) - 0.065 * uCab.w, p.y - 0.968);
    float turn = length (k) - 0.026 + 0.0009 * cos (atan2_ (k.y, k.x) * 22.0);
    return min (d, both (turn, abs (p.z - 0.01) - 0.050, 0.006));
}

float wheelShape (vec3 p)
{
    float near_ = 1.0 + wheelZ() / uEye.z;
    vec2 q = (p.xy - uEye.xy) / near_ + uEye.xy - wheelMiddle();
    float z = (p.z - wheelZ()) / near_;
    float cs = cos (uEye.w), sn = sin (uEye.w);
    q = vec2 (cs * q.x + sn * q.y, cs * q.y - sn * q.x);
    float a = atan2_ (q.x, -q.y);
    // thicker where the hands go
    float grip = 0.0215 + 0.0035 * exp (-pow ((abs (a) - 0.95) * 4.5, 2.0));
    float d = length (vec2 (length (q) - RIM, z * 0.85)) - grip;
    // the pad in the middle and the spokes, below the horizontal: they never pass over the dials
    float pad = roundBox (q - vec2 (0.0, 0.02), vec2 (0.165, 0.318), 0.12);
    d = min (d, both (pad, abs (z + 0.005) - 0.040 + 0.35 * dot (q, q) * 0.30, 0.030));
    d = min (d, both (roundBox (vec2 (abs (q.x) - 0.34, q.y - 0.05 - 0.10 * abs (q.x)), vec2 (0.25, 0.036), 0.03), abs (z - 0.012) - 0.012, 0.012));
    return d * near_ * 0.9;
}

/** The nearest of all that stands still; `part`: 0 the pad, 1 the front, 2 the hood, 3 rings and displays, 4 the console (5: the wheel). */
float cabinShape (vec3 p, RESULT(int) part)
{
    float d = padShape (p), e = frontShape (p);
    part = 0;
    if (e < d) { d = e; part = 1; }
    e = hoodShape (p);     if (e < d) { d = e; part = 2; }
    e = bezelShape (p);    if (e < d) { d = e; part = 3; }
    e = consoleShape (p);  if (e < d) { d = e; part = 4; }
    return d;
}
)CODE";

/** The dashboard's shape, looked for once for every point of a picture of this size and kept with it: how far it is, which way it
    faces, how open it is there, which part it is and how much of the point it covers.  (Looked for with every picture, it was
    most of the scene's work: up to 60 steps for each of half of all points, to find what had not moved.) */
static const char* const cabinStanding = R"CODE(
vec4 shade (vec2 pixel)
{
    vec2 at_ = vec2 (pixel.x, uRes.y - pixel.y) / uRes.y, u = (at_ - uCab.xy) / uCab.z;
    float px = 1.0 / uRes.y / uCab.z;
    if (u.y < 0.668) return vec4 (0.0, 0.0, 0.0, 0.0);
    vec3 eye = vec3 (uEye.xy, -uEye.z), way = normalize (vec3 (u - uEye.xy, uEye.z));
    float t = 0.66 * uEye.z / way.z, last = 1.9 * uEye.z / way.z, close = 1e3, at = t;
    int part = 0;
    bool found = false;
    // what this look can meet at all: most of the dashboard's width is only the pad and the front, and far cheaper
    float ex = abs (u.x - uDials.x);
    bool hood = ex < uDials.y + uDials.z + 0.13 || (uDials.w > 0.5 && ex < 1.15);
    bool middle = abs (u.x - uRadio.x) < uRadio.z + 0.30 || min (u.x, uCab.w - u.x) < 0.052 * uCab.w + 0.12;
    LOOP for (int i = 0; i < 60; ++i)
    {
        int which = 0;
        vec3 q = eye + way * t;
        float d = padShape (q), e = frontShape (q);
        if (e < d) { d = e; which = 1; }
        if (hood)
        {
            e = hoodShape (q);   if (e < d) { d = e; which = 2; }
            e = bezelShape (q);  if (e < d) { d = e; which = 3; }
        }
        if (middle) { e = consoleShape (q); if (e < d) { d = e; which = 4; } }
        float rel = d / (px * t / uEye.z);
        if (rel < close) { close = rel; at = t; part = which; }
        if (d < 0.0006) { found = true; break; }
        t += d * 0.92;
        if (t > last) break;
    }
    float cover = found ? 1.0 : clamp (1.0 - close, 0.0, 1.0);
    if (cover <= 0.004) return vec4 (0.0, 0.0, 0.0, 0.0);
    // which way it faces (four looks around the point), then how open it is there (four looks away from it, the
    // corners are darker): one loop, because a driver takes several seconds to prepare each copy of the shape
    vec3 p = eye + way * at, n = all3 (0.0);
    float open_ = 0.0, weight = 0.0, near_ = max (0.0010, px * 0.6);
    LOOP for (int i = 0; i < 8; ++i)
    {
        int other;
        if (i == 4) n = normalize (n);
        float k = float (i - 3), s = 0.012 * k * k;
        vec3 e = i < 4 ? near_ * vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0) : n * s;
        float d = cabinShape (p + e, other);
        if (i < 4) n += e * d;
        else { open_ += clamp (d / s, 0.0, 1.0) / k; weight += 1.0 / k; }
    }
    // the direction in one figure: folded onto a square, 12 bits each way
    n /= abs (n.x) + abs (n.y) + abs (n.z);
    vec2 fold = n.z >= 0.0 ? n.xy : (1.0 - abs (n.yx)) * vec2 (n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    vec2 g = floor (clamp (fold * 0.5 + 0.5, 0.0, 1.0) * 4095.0 + 0.5);
    return vec4 (at, g.x * 4096.0 + g.y, open_ / weight, float (part) + cover * 0.996);
}
)CODE";

static const char* const cabinLight = R"CODE(
//------------------------------------------------------------------ the light inside
/** How much of the outside gets to p from that way: in through the windscreen or the driver's window, past the roof and the pillars. */
float letIn (vec3 p, vec3 way)
{
    float deep = padDepth(), lean = (deep + 0.42 * uEye.z) / 0.65;
    float t = -(p.z - deep - lean * (p.y - 0.70)) / max (way.z - lean * way.y, 0.02);
    vec3 at = p + way * t;
    float side = min (at.x - uCab.w * (0.115 - 0.10 * at.y), uCab.w - uCab.w * (0.115 - 0.10 * at.y) - at.x);
    float front = smoothstep (0.0, 0.10, side) * smoothstep (0.02, 0.14, at.y);
    float s = (-0.12 - p.x) / min (way.x, -0.02);
    vec3 door = p + way * s;
    float left = step (way.x, 0.0) * smoothstep (0.55, 0.40, door.z / uEye.z + 0.45) * smoothstep (0.0, 0.10, door.y) * smoothstep (0.72, 0.60, door.y);
    return min (front + left * 0.6, 1.0);
}

vec3 radioLight()
{
    float a = 0.0;
    LOOP for (int i = 0; i < 6; ++i) a += dot (uData[40 + i], vec4 (0.042, 0.042, 0.042, 0.042));
    return mix (vec3 (0.10, 0.35, 0.75), uBeam, 0.45) * (0.10 + 0.9 * a);
}

struct Stuff { vec3 base; float gloss; float tight; vec3 glow; };       // colour, how much and how sharply it shines, its own light

vec3 lit (vec3 p, vec3 n, vec3 eye, Stuff m, float open_)
{
    vec3 r = reflect (eye, n);
    float edge = pow (1.0 - max (-dot (n, eye), 0.0), 5.0), shine = m.gloss * (0.06 + 0.40 * edge);
    float up = clamp (0.45 - 0.55 * n.y, 0.0, 1.0), ahead = clamp (0.5 + 0.5 * n.z, 0.0, 1.0);
    // what the night lets in from above, and the little there always is in a lit cabin
    vec3 c = m.base * (skyGlow() * 0.24 + vec3 (0.028, 0.031, 0.050)) * up * (0.35 + 0.65 * ahead) * open_;
    c += m.base * (uBeam * 0.036 + vec3 (0.044, 0.047, 0.060)) * (0.45 - 0.55 * n.z) * (0.4 + 0.6 * open_);
    c += shine * open_ * sky (vec3 (r.x, max (-r.y, 0.0), r.z), false) * 1.2 * smoothstep (0.0, 0.3, r.z);
    // the street lamps
    LOOP for (int i = 0; i < 4; ++i)
    {
        vec3 l = lampPos (i);
        l = vec3 (l.x - uCam.x, 1.1 - l.y, l.z + 0.5);
        float d2 = dot (l, l);
        vec3 way = l / sqrt (d2);
        float e = way.y * way.y / d2 * (26.0 + 10.0 * uSound.y) * letIn (p, way);
        c += SODIUM * e * (m.base * max (dot (n, way), 0.0) * 3.4 + 2.2 * shine * (0.25 + m.tight * 0.12) * pow (max (dot (r, way), 0.0), m.tight)) * (0.30 + 0.70 * open_);
    }
    // the cars ahead braking
    vec3 back = vec3 (uAhead.x, uAhead.y, uAhead.z);
    c += TAIL * uAhead.w * letIn (p, back) * (m.base * max (dot (n, back), 0.0) + 0.35 * shine * pow (max (dot (r, back), 0.0), 12.0));
    // the dials, from their middles
    LOOP for (int k = -1; k < 2; k += 2)
    {
        vec3 l = vec3 (uDials.x + float (k) * uDials.y, 0.860, -0.030) - p;
        float d2 = dot (l, l) + 0.0020;
        vec3 way = l / sqrt (d2);
        c += uBeam * 0.0034 / d2 * (m.base * max (dot (n, way), 0.0) + 0.10 * shine * pow (max (dot (r, way), 0.0), 8.0)) * smoothstep (0.75, 0.10, sqrt (d2));
    }
    // the radio's glass, from its nearest point
    {
        vec3 l = vec3 (clamp (p.x, uRadio.x - uRadio.z, uRadio.x + uRadio.z), clamp (p.y, uRadio.y - uRadio.w, uRadio.y + uRadio.w), -0.012) - p;
        float d2 = dot (l, l) + 0.0012;
        vec3 way = l / sqrt (d2);
        c += radioLight() * 0.0034 / d2 * (m.base * max (dot (n, way) * 0.8 + 0.2, 0.0) + 0.05 * shine) * smoothstep (0.40, 0.02, sqrt (d2));
    }
    // the line of light under the pad
    {
        vec2 l = vec2 (lipAt (p.x) + 0.0655 - p.y, 0.020 - p.z);
        float d2 = dot (l, l) + 0.0004;
        c += uBeam * (0.0007 + 0.0016 * uSound.y) / d2 * m.base * (0.3 + 0.7 * max ((l.x * n.y + l.y * n.z) / sqrt (d2), 0.0)) * smoothstep (0.16, 0.0, sqrt (d2));
    }
    return c + m.glow;
}

/** What a part is made of, there.  `px`: the size of a pixel; grain finer than that would only flicker. */
Stuff stuffAt (vec3 p, int part, float px, RESULT(vec3) bump)
{
    Stuff m;
    m.base = all3 (0.040); m.gloss = 0.30; m.tight = 10.0; m.glow = all3 (0.0);
    bump = all3 (0.0);
    float fine = clamp (0.0022 / px, 0.0, 1.0);
    vec3 hide = vec3 (0.046, 0.042, 0.043);
    vec2 on = part == 5 ? p.xy : vec2 (p.x, p.y + p.z);
    float dents = vnoise (on * 230.0) + 0.6 * vnoise (on * 470.0);
    if (part == 0 || part == 2 || part == 5)
    {
        m.base = hide * (0.72 + 0.32 * dents * fine + 0.18 * (1.0 - fine));
        bump = vec3 (vnoise (on * 230.0 + 7.0) - 0.5, vnoise (on * 230.0 + 31.0) - 0.5, 0.0) * 0.22 * fine;
    }
    if (part == 0)
    {
        m.gloss = 0.16;
        // the slot along the windscreen that keeps it clear
        float far_ = padDepth() - 0.030 * uEye.z;
        m.base *= 1.0 - 0.85 * smoothstep (0.010, 0.004, abs (p.z - far_)) * smoothstep (0.0, 0.1, min (p.x, uCab.w - p.x) - 0.06 * uCab.w);
        // two rows of stitches along the lip
        float y = p.y - lipAt (p.x);
        float row = min (abs (y - 0.0125), abs (y - 0.0215)), t = abs (mod (p.x, 0.0150) - 0.0075);
        float s = smoothstep (max (0.0016, px * 0.8), 0.0, row - 0.0004) * smoothstep (0.0062, 0.0045, t) * step (p.z, 0.004);
        m.base = mix (m.base, mix (all3 (0.42), uBeam, 0.45) * 0.55, s * min (0.0030 / px + 0.25, 1.0));
        bump.y += 0.35 * smoothstep (0.006, 0.0, abs (y - 0.017)) * sign (y - 0.017) * step (p.z, 0.004);
    }
    else if (part == 1)
    {
        float y = p.y - lipAt (p.x);
        // a band of brushed metal under the line of light, then soft plastic
        if (y < 0.100)
        {
            m.base = all3 (0.075) * (0.75 + 0.5 * vnoise (vec2 (p.x * 9.0, p.y * 900.0)) * fine + 0.25 * (1.0 - fine));
            m.gloss = 0.8; m.tight = 14.0;
            m.glow = uBeam * (0.10 + 0.60 * uSound.y) * smoothstep (max (0.0030, px), 0.0, abs (y - 0.0655) - 0.0006) * smoothstep (0.0, 0.05, min (p.x, uCab.w - p.x));
        }
        else m.base = all3 (0.030) * (0.8 + 0.4 * vnoise (p.xy * 320.0) * fine);
        if (abs (y - 0.101) < max (0.0018, px * 0.7)) m.base *= 0.25;
    }
    else if (part == 2)
    {
        float s = roundBox (vec2 (p.x - uDials.x, p.y - HOOD), vec2 (uDials.y + uDials.z + 0.055, 0.165), 0.125);
        if (s < 0.004 && p.z > -0.012)
        {
            // the plate behind the dials, and the dials' own faces
            vec2 q = vec2 (abs (p.x - uDials.x) - uDials.y, p.y - 0.860);
            float d = length (q) / uDials.z;
            m.base = all3 (0.018); m.gloss = 0.25; m.tight = 24.0;
            if (d < 1.14)
            {
                m.base = all3 (0.004); m.gloss = 0.5; m.tight = 60.0;
                m.glow = uBeam * (0.012 * smoothstep (0.55, 1.02, d) + 0.002 + 0.30 * smoothstep (max (0.022, px / uDials.z), 0.0, abs (d - 1.055)));
            }
        }
        else if (abs (s - 0.010) < 0.0016 && p.z < 0.0) m.base *= 0.5;
    }
    else if (part == 3)
    {
        m.base = all3 (0.30); m.gloss = 2.2; m.tight = 26.0;
        if (p.z > 0.010) { m.base = all3 (0.004); m.gloss = 0.5; m.tight = 60.0; m.glow = uBeam * 0.012; }
    }
    else if (part == 4)
    {
        vec2 q = p.xy - uRadio.xy;
        m.base = all3 (0.045); m.gloss = 0.8; m.tight = 30.0;
        if (max (abs (q.x) - uRadio.z, abs (q.y) - uRadio.w) < 0.0 && p.z > -0.004)
        {
            // the glass: black, with the glow of the spectrum the meter draws over it
            float b = bandAt (int (clamp ((q.x / uRadio.z * 0.5 + 0.5) * 24.0, 0.0, 23.0)));
            float h = (uRadio.w - q.y) / (2.0 * uRadio.w);
            m.base = all3 (0.003); m.gloss = 0.7; m.tight = 90.0;
            m.glow = mix (vec3 (0.05, 0.20, 0.50), uBeam, q.x / uRadio.z * 0.5 + 0.5) * (0.010 + 0.10 * smoothstep (b * 0.7 + 0.12, b * 0.7 - 0.10, h));
        }
        else if (abs (q.x) > uRadio.z + 0.03 && p.z > 0.040) m.base = all3 (0.004);
        else if (p.y > uRadio.y + uRadio.w + 0.02 && p.z < -0.030) { m.base = all3 (0.16); m.gloss = 1.4; m.tight = 20.0; }
    }
    else if (part == 5)
    {
        float near_ = 1.0 + wheelZ() / uEye.z;
        vec2 q = (p.xy - uEye.xy) / near_ + uEye.xy - wheelMiddle();
        float cs = cos (uEye.w), sn = sin (uEye.w);
        q = vec2 (cs * q.x + sn * q.y, cs * q.y - sn * q.x);
        float a = atan2_ (q.x, -q.y), rr = length (q);
        if (rr > 0.5)
        {
            float s = smoothstep (max (0.0018, px), 0.0, abs (rr - RIM + 0.0125) - 0.0004) * smoothstep (0.36, 0.28, abs (mod (a * 34.0, 1.0) - 0.5));
            m.base = mix (m.base, all3 (0.30), 0.7 * s * min (0.0026 / px + 0.2, 1.0));
            m.gloss = 0.45; m.tight = 16.0;
            // a perforated part where the hands go
            if (abs (abs (a) - 0.95) < 0.36) { m.gloss = 0.25; m.base *= 0.85; }
            else if (abs (abs (abs (a) - 0.95) - 0.365) < 0.006) m.base *= 0.3;
            // the shift lights, in the top of the rim: they fill with the revs and flash at the limit
            float i = floor (a / 0.065 + 0.5);
            if (abs (i) < 3.5)
            {
                float d = length (vec2 ((a - i * 0.065) * RIM, rr - RIM));
                float on_ = clamp ((uShow.x - 2.5 - (i + 3.0) * 0.55) * 2.0, 0.0, 1.0);
                vec3 lamp = i < -0.5 ? vec3 (0.05, 1.0, 0.16) : (i < 1.5 ? vec3 (1.0, 0.55, 0.02) : vec3 (1.0, 0.03, 0.02));
                m.base = mix (m.base, all3 (0.004), smoothstep (0.0125, 0.0105, d));
                m.glow = lamp * smoothstep (0.0095, 0.0065, d) * (0.02 + 1.5 * max (on_, uShow.y));
            }
        }
        else
        {
            // the emblem in the pad
            float ring = abs (length (vec2 (q.x, (q.y + 0.215) * 1.2)) - 0.030);
            m.gloss = 0.4;
            m.glow = uAccent * 0.35 * smoothstep (max (0.004, px), 0.0, ring - 0.001);
        }
    }
    return m;
}

/** The wheel, which turns: looked for with every picture, but only where it can be.  Its colour, and how much of this pixel it covers. */
vec4 steering (vec2 u, float px)
{
    vec2 w = u - wheelMiddle();
    if (abs (length (w) - RIM) > 0.045 && (abs (u.x - uDials.x) > 0.65 || u.y < 0.90)) return vec4 (0.0, 0.0, 0.0, 0.0);
    vec3 eye = vec3 (uEye.xy, -uEye.z), way = normalize (vec3 (u - uEye.xy, uEye.z));
    float t = (uEye.z + wheelZ() - 0.075) / way.z, last = (uEye.z + wheelZ() + 0.075) / way.z, close = 1e3, at = t;
    bool found = false;
    LOOP for (int i = 0; i < 26; ++i)
    {
        float d = wheelShape (eye + way * t), rel = d / (px * t / uEye.z);
        if (rel < close) { close = rel; at = t; }
        if (d < 0.0006) { found = true; break; }
        t += d * 0.92;
        if (t > last) break;
    }
    float cover = found ? 1.0 : clamp (1.0 - close, 0.0, 1.0);
    if (cover <= 0.004) return vec4 (0.0, 0.0, 0.0, 0.0);
    vec3 p = eye + way * at, n = all3 (0.0);
    float open_ = 0.0, weight = 0.0, near_ = max (0.0010, px * 0.6);
    LOOP for (int i = 0; i < 8; ++i)
    {
        if (i == 4) n = normalize (n);
        float k = float (i - 3), s = 0.012 * k * k;
        vec3 e = i < 4 ? near_ * vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0) : n * s;
        float d = wheelShape (p + e);
        if (i < 4) n += e * d;
        else { open_ += clamp (d / s, 0.0, 1.0) / k; weight += 1.0 / k; }
    }
    open_ = open_ / weight;
    vec3 bump;
    Stuff m = stuffAt (p, 5, px, bump);
    n = normalize (n + bump * (1.0 - 0.5 * abs (n.z)));
    return vec4 (lit (p, n, way, m, open_ * open_), cover);
}

vec4 over (vec4 a, vec4 b)          { return vec4 (mix (b.xyz, a.xyz, a.w), a.w + b.w * (1.0 - a.w)); }

/** The solid part, seen at u (the dashboard's picture): its colour, and how much of this pixel it covers.  `pixel`: which one that is. */
vec4 dashboard (vec2 u, float px, vec2 pixel)
{
    if (u.y < 0.55) return vec4 (0.0, 0.0, 0.0, 0.0);
    vec4 wheel = steering (u, px);
    if (wheel.w >= 0.996) return wheel;
    vec4 kept = FETCH (1, pixel);                           // (cabinStanding)
    float cover = min (fract (kept.w) / 0.996, 1.0);
    if (cover <= 0.004) return wheel;
    vec3 eye = vec3 (uEye.xy, -uEye.z), way = normalize (vec3 (u - uEye.xy, uEye.z)), p = eye + way * kept.x;
    vec2 g = vec2 (floor (kept.y / 4096.0), mod (kept.y, 4096.0)) / 4095.0 * 2.0 - 1.0;
    vec3 n = vec3 (g, 1.0 - abs (g.x) - abs (g.y));
    if (n.z < 0.0) n.xy = (1.0 - abs (n.yx)) * vec2 (n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    n = normalize (n);
    vec3 bump;
    Stuff m = stuffAt (p, int (kept.w), px, bump);
    n = normalize (n + bump * (1.0 - 0.5 * abs (n.z)));
    return over (wheel, vec4 (lit (p, n, way, m, kept.z * kept.z), cover));
}
)CODE";

static const char* const cabinFrame = R"CODE(
//------------------------------------------------------------------ the roof, the pillars, the mirror, the dice and the bonnet
/** Something soft and dark whose edge we see: `d` how far inside it, `n` which way its edge faces. */
vec3 trimLight (vec2 at, vec2 n, float d, float round_)
{
    float bend = clamp (1.0 - d / round_, 0.0, 1.0);
    vec3 face = normalize (vec3 (n * bend, -sqrt (max (1.0 - bend * bend * 0.9, 0.05))));
    vec3 c = vec3 (0.0022, 0.0021, 0.0030) * (0.7 + 0.6 * vnoise (at * 420.0));
    c += skyGlow() * 0.012 * bend * bend;
    LOOP for (int i = 0; i < 4; ++i)
    {
        vec3 l = lampPos (i);
        l = vec3 (l.x - uCam.x, 1.1 - l.y, l.z + 0.2);
        float d2 = dot (l, l);
        vec3 way = l / sqrt (d2);
        c += SODIUM * 0.055 * way.y * way.y / d2 * (26.0 + 10.0 * uSound.y) * (max (dot (face, way), 0.0) + 0.5 * smoothstep (6.0, 0.0, abs (l.z)) * max (-face.z, 0.0));
    }
    // the dials' light from below
    c += uBeam * 0.0016 * clamp (at.y, 0.0, 1.0) * (0.4 + bend);
    c += TAIL * uAhead.w * 0.006 * bend;
    return c;
}

/** The road behind, in the mirror: v from its middle, 1 at its lower edge. */
vec3 behindUs (vec2 v)
{
    float y = v.y - 0.02;
    vec3 c = mix (vec3 (0.010, 0.007, 0.016), skyGlow() * 0.035, exp (-abs (y) * 3.0) * 1.6);
    if (y > 0.0)
    {
        float z = 0.55 / y, x = v.x * z;
        c = vec3 (0.012, 0.011, 0.012) * (0.5 + 1.2 * exp (-abs (x) * 0.5)) + SODIUM * 0.010 * exp (-pow (v.x - 0.16, 2.0) * 6.0);
        c += all3 (0.10) * smoothstep (0.10, 0.04, abs (abs (x) - 0.9)) * step (0.55, fract (z * 0.33 - uCam.z * -0.083)) * exp (-z * 0.10);
    }
    LOOP for (int i = 0; i < 5; ++i)
    {
        // the lamps we have passed, going away
        float z = 6.0 + mod (uCam.z + 20.0, 42.0) + 42.0 * float (i);
        vec2 l = vec2 (2.4 + 0.12 * uCam.x, -2.6) * 6.0 / z;
        float d = length (v - l);
        c += SODIUM * (1.1 * exp (-d * d * 260.0) + 0.07 * exp (-d * 6.0)) * smoothstep (6.0, 14.0, z);
    }
    LOOP for (int k = -1; k < 2; k += 2)
    {
        float size = 0.07 + 0.09 * uShow.z;
        vec2 l = vec2 (float (k) * (0.16 + 0.30 * uShow.z) + 0.05 * uCam.x, 0.22 + 0.16 * uShow.z);
        float d = length (v - l);
        c += HEAD * (1.5 * smoothstep (size, size * 0.5, d) + (0.05 + 0.16 * uShow.z) * exp (-d * (7.0 - 3.0 * uShow.z)));
        c += HEAD * 0.05 * exp (-abs (v.x - l.x) * 14.0) * smoothstep (l.y, l.y + 0.5, v.y);          // on the wet road
    }
    return c;
}


float dieShape (vec3 p, float s)
{
    vec3 q = abs (p) - s * 0.74;
    float d = length (max (q, 0.0)) + min (max (q.x, max (q.y, q.z)), 0.0) - s * 0.26;
    return d;
}

/** A furry die hanging by its string: `red` the one with five. */
vec4 die (vec2 at, vec4 where, float size, bool red, float px)
{
    float s = size * 0.5;
    vec2 q = at - where.xy;
    if (dot (q, q) > s * s * 4.2) return vec4 (0.0, 0.0, 0.0, 0.0);
    float ca = cos (where.z), sa = sin (where.z), cy = cos (where.w), sy = sin (where.w), cx = cos (0.42), sx = sin (0.42);
    // from the picture into the die: its swing, then turned to show three faces
    vec3 o = vec3 (ca * q.x + sa * q.y, ca * q.y - sa * q.x, -3.0 * s), w = vec3 (0.0, 0.0, 1.0);
    o = vec3 (o.x, cx * o.y - sx * o.z, sx * o.y + cx * o.z);  w = vec3 (0.0, -sx, cx);
    o = vec3 (cy * o.x + sy * o.z, o.y, cy * o.z - sy * o.x);  w = vec3 (sy * w.z, w.y, cy * w.z);
    float t = 0.0, close = 1e3;
    LOOP for (int i = 0; i < 24; ++i)
    {
        float d = dieShape (o + w * t, s);
        close = min (close, d);
        if (d < 0.0004 || t > 6.0 * s) break;
        t += d;
    }
    float cover = clamp (1.0 - close / px, 0.0, 1.0);
    if (cover <= 0.0) return vec4 (0.0, 0.0, 0.0, 0.0);
    vec3 p = o + w * t, a = abs (p), n = normalize (max (a - s * 0.60, 0.0) * sign (p) + p * 0.05);
    // the pips of the face it is on
    vec2 f = a.z > a.x && a.z > a.y ? p.xy : (a.y > a.x ? p.xz : p.zy);
    f = f / s;
    float pip = length (f);
    if (red) pip = min (pip, length (abs (f) - 0.50));
    else pip = min (pip, min (length (f - 0.48), length (f + 0.48)));
    float dot_ = smoothstep (0.21, 0.16, pip);
    vec3 fur = red ? vec3 (0.75, 0.025, 0.018) : vec3 (0.80, 0.77, 0.70);
    fur *= 0.80 + 0.35 * vnoise (f * 17.0 + n.xy * 9.0) * clamp (0.0016 / px, 0.0, 1.0);
    vec3 base = mix (fur, red ? all3 (0.70) : all3 (0.012), dot_);
    // back into the cabin, to be lit like the rest
    n = vec3 (cy * n.x - sy * n.z, n.y, cy * n.z + sy * n.x);
    n = vec3 (n.x, cx * n.y + sx * n.z, cx * n.z - sx * n.y);
    n = vec3 (ca * n.x - sa * n.y, ca * n.y + sa * n.x, n.z);
    vec3 c = base * (vec3 (0.055, 0.050, 0.060) + skyGlow() * 0.14 * clamp (0.5 - 0.5 * n.y, 0.0, 1.0) + uBeam * 0.05 * max (n.y, 0.0));
    LOOP for (int i = 0; i < 4; ++i)
    {
        vec3 l = lampPos (i);
        l = vec3 (l.x - uCam.x, 1.3 - l.y, l.z + 0.4);
        float d2 = dot (l, l);
        vec3 way = l / sqrt (d2);
        c += SODIUM * base * way.y * way.y / d2 * (26.0 + 10.0 * uSound.y) * (max (dot (n, way) * 0.8 + 0.2, 0.0)) * 0.9;
    }
    float rim = pow (1.0 - max (-n.z, 0.0), 3.0);
    c += base * (HEAD * 0.05 + TAIL * uAhead.w * 0.5) * rim;
    return vec4 (c, cover);
}

float segment (vec2 p, vec2 a, vec2 b)      { vec2 d = b - a; return length (p - a - d * clamp (dot (p - a, d) / dot (d, d), 0.0, 1.0)); }

/** Everything between us and the road, at `at` (the whole picture, its height 1; `pixel`: the same as the card counts): colour, and how much of it is covered. */
vec4 cabin (vec2 at, vec2 pixel)
{
    float px = 1.0 / uRes.y, wide = uRes.x / uRes.y;
    vec4 c = vec4 (0.0, 0.0, 0.0, 0.0);
    // the mirror, over everything
    vec2 m = at - uMirror.xy;
    float edge = roundBox (m, uMirror.zw + uMirror.w * 0.10, uMirror.w * 0.55);
    if (edge < px)
    {
        float glass = roundBox (m, uMirror.zw * vec2 (0.985, 0.90), uMirror.w * 0.48);
        vec3 frame_ = trimLight (at, normalize (m / uMirror.zw + 1e-4), -edge, uMirror.w * 0.16) * 1.5;
        c = vec4 (mix (behindUs (m / uMirror.w) * 0.8, frame_, clamp (glass / px + 0.5, 0.0, 1.0)), clamp (0.5 - edge / px, 0.0, 1.0));
        if (c.w >= 1.0) return c;
    }
    // the dice and their strings
    for (int i = 0; i < 2; ++i)
    {
        c = over (c, die (at, uDie (i), uHang.z, i == 0, px));
        vec2 up = vec2 (sin (uDie (i).z), -cos (uDie (i).z)) * uHang.z * 0.5;
        float s = segment (at, uHang.xy, uDie (i).xy + up);
        c = over (c, vec4 (0.010, 0.009, 0.009, clamp (0.7 - (s - uHang.z * 0.014) / px, 0.0, 0.85)));
    }
    // the roof and the pillars
    float l = min (at.x, wide - at.x), pillar = (wide * 0.112 - l - at.y * wide * 0.112 * 0.80 / 0.66) * 0.94;
    float roof = uHang.w - at.y + 0.012 * smoothstep (0.0, 0.10, abs (at.x / wide - 0.5)) - 0.05 * pow (max (0.0, 1.0 - (l - wide * 0.09) / 0.12), 2.0) * -1.0 * step (wide * 0.09, l);
    float stem = min (0.010 - abs (at.x - uMirror.x), uMirror.y - at.y);
    float d = max (roof, max (pillar, stem));
    if (d > -px)
    {
        vec2 n = roof > pillar ? vec2 (0.0, 1.0) : vec2 (at.x < wide * 0.5 ? 0.94 : -0.94, 0.30);
        c = over (c, vec4 (trimLight (at, n, max (d, 0.0), 0.030), clamp (0.5 + d / px, 0.0, 1.0)));
    }
    if (c.w >= 1.0) return c;
    // the dashboard
    c = over (c, dashboard ((at - uCab.xy) / uCab.z, px / uCab.z, pixel));
    if (c.w >= 1.0 || uBonnet.z <= 0.0) return c;
    // the bonnet, in a tall window: the lamps slide over its wet paint
    float x = (at.x - uBonnet.x) / wide, shape = uBonnet.y + uBonnet.z * (0.55 * x * x + 0.9 * x * x * x * x);
    float b = at.y - shape;
    if (b > -px)
    {
        float s = b / uBonnet.z;
        float ridge = exp (-pow ((abs (x) - 0.20 - 0.10 * s) * 26.0, 2.0));
        vec3 n = normalize (vec3 (x * 0.9 + ridge * 0.35 * sign (x), 1.0, 0.75 * exp (-s * 7.0) - 0.06));
        vec3 w = normalize (vec3 ((at.x - uLens.x) / uLens.z, (uLens.y - at.y) / uLens.z, 1.0)), r = reflect (w, n);
        r.y = abs (r.y);
        vec3 paint = vec3 (0.004, 0.004, 0.006) + 0.35 * (0.10 + 0.9 * pow (1.0 - max (dot (-w, n), 0.0), 4.0)) * sky (r, false) * 3.0;
        vec3 p = vec3 (uCam.x + x * 1.5, 0.95, 1.6 - s * 0.9);
        paint += lampGloss (p, r, 90.0) * 0.55 + lampGloss (p, r, 9.0) * 0.012;
        paint += uAhead.w * TAIL * 0.03 * exp (-s * 5.0);
        c = over (c, vec4 (paint, clamp (0.5 + b / px, 0.0, 1.0)));
    }
    return c;
}
)CODE";

} // namespace suite::gpu::shaders
