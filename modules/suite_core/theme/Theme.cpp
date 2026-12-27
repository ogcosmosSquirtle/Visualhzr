namespace suite
{

const RoleInfo& getRoleInfo (Role r)
{
    static const RoleInfo infos[numRoles] =
    {
        { "chassis",     "Body",          "The case, the panels and this page" },
        { "chassisEdge", "Edges",         "Borders and dividing lines" },
        { "screen",      "Display",       "The background of every display" },
        { "grid",        "Grid",          "The lines behind the curves" },
        { "label",       "Main text",     "Names and numbers on the body" },
        { "labelDim",    "Small text",    "Units and hints" },
        { "screenText",  "Display text",  "Numbers inside the displays" },
        { "beam",        "Main line",     "Spectrum, waveform, left channel" },
        { "beamAlt",     "Second line",   "Peak hold, side, right channel" },
        { "accent",      "Buttons",       "What is chosen or switched on" },
        { "good",        "Light: good",   "On target" },
        { "warn",        "Light: close",  "Close to a limit" },
        { "bad",         "Light: over",   "Clipping, or over the target" },
        { "meterLow",    "Meter: quiet",  "The bottom of the level meters" },
        { "meterMid",    "Meter: middle", "The middle of the level meters" },
        { "meterHigh",   "Meter: loud",   "The top of the level meters" },
    };
    return infos[juce::jlimit (0, numRoles - 1, (int) r)];
}

//==============================================================================
juce::Colour Theme::meterColourAt (float norm) const noexcept
{
    norm = juce::jlimit (0.0f, 1.0f, norm);
    const auto lo = (*this)[Role::meterLow], mid = (*this)[Role::meterMid], hi = (*this)[Role::meterHigh];
    return norm < 0.7f ? lo.interpolatedWith (mid, norm / 0.7f)
                       : mid.interpolatedWith (hi, (norm - 0.7f) / 0.3f);
}

juce::ColourGradient Theme::meterGradient (juce::Point<float> bottom, juce::Point<float> top) const
{
    juce::ColourGradient grad ((*this)[Role::meterLow], bottom, (*this)[Role::meterHigh], top, false);
    grad.addColour (0.70, (*this)[Role::meterMid]);
    grad.addColour (0.88, (*this)[Role::meterMid].interpolatedWith ((*this)[Role::meterHigh], 0.35f));
    return grad;
}

bool Theme::operator== (const Theme& o) const noexcept
{
    return name == o.name && colours == o.colours && juce::exactlyEqual (glow, o.glow) && juce::exactlyEqual (beamWidth, o.beamWidth)
        && juce::exactlyEqual (persistence, o.persistence) && juce::exactlyEqual (cornerRadius, o.cornerRadius) && scanlines == o.scanlines
        && juce::exactlyEqual (grit, o.grit) && juce::exactlyEqual (chamfer, o.chamfer) && hud == o.hud
        && face == o.face && segment == o.segment && graticule == o.graticule && backdrop == o.backdrop && mascot == o.mascot
        && scene == o.scene && art == o.art;
}

//==============================================================================
juce::var Theme::toVar() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "suite-theme");
    root->setProperty ("version", 1);
    root->setProperty ("name", name);

    auto* cols = new juce::DynamicObject();
    for (int i = 0; i < numRoles; ++i)
        cols->setProperty (getRoleInfo ((Role) i).id, "#" + colours[(size_t) i].toDisplayString (true));
    root->setProperty ("colours", juce::var (cols));

    root->setProperty ("glow", glow);
    root->setProperty ("beamWidth", beamWidth);
    root->setProperty ("persistence", persistence);
    root->setProperty ("cornerRadius", cornerRadius);
    root->setProperty ("scanlines", scanlines);
    root->setProperty ("grit", grit);
    root->setProperty ("chamfer", chamfer);
    root->setProperty ("hud", hud);
    root->setProperty ("face", face);
    root->setProperty ("segment", segment);
    root->setProperty ("graticule", graticule);
    root->setProperty ("backdrop", backdrop);
    root->setProperty ("mascot", mascot);
    root->setProperty ("scene", scene);
    root->setProperty ("art", art);
    return juce::var (root);
}

juce::String Theme::toJson() const
{
    return juce::JSON::toString (toVar(), false);
}

static juce::Colour parseColour (const juce::var& v, juce::Colour fallback)
{
    auto s = v.toString().trim().removeCharacters ("#");
    if (s.length() == 6) s = "FF" + s;
    if (s.length() != 8 || ! s.containsOnly ("0123456789abcdefABCDEF")) return fallback;
    return juce::Colour ((juce::uint32) s.getHexValue64());
}

Theme Theme::fromVar (const juce::var& v, const Theme& fallback)
{
    Theme t = fallback;
    t.isFactory = false;
    if (! v.isObject()) return t;

    t.name = v.getProperty ("name", fallback.name).toString().substring (0, 48);
    if (auto cols = v.getProperty ("colours", {}); cols.isObject())
        for (int i = 0; i < numRoles; ++i)
            t.colours[(size_t) i] = parseColour (cols.getProperty (getRoleInfo ((Role) i).id, {}), fallback.colours[(size_t) i]);

    t.glow         = juce::jlimit (0.0f, 1.0f,  (float) v.getProperty ("glow", fallback.glow));
    t.beamWidth    = juce::jlimit (0.5f, 4.0f,  (float) v.getProperty ("beamWidth", fallback.beamWidth));
    t.persistence  = juce::jlimit (0.0f, 0.95f, (float) v.getProperty ("persistence", fallback.persistence));
    t.cornerRadius = juce::jlimit (0.0f, 16.0f, (float) v.getProperty ("cornerRadius", fallback.cornerRadius));
    t.scanlines    = (bool) v.getProperty ("scanlines", fallback.scanlines);
    t.grit         = juce::jlimit (0.0f, 1.0f,  (float) v.getProperty ("grit", fallback.grit));
    t.chamfer      = juce::jlimit (0.0f, 20.0f, (float) v.getProperty ("chamfer", fallback.chamfer));
    t.hud          = (bool) v.getProperty ("hud", fallback.hud);
    t.face         = juce::jlimit (0, (int) numFaces - 1, (int) v.getProperty ("face", fallback.face));
    t.segment      = (bool) v.getProperty ("segment", fallback.segment);
    t.graticule    = (bool) v.getProperty ("graticule", fallback.graticule);
    t.backdrop     = juce::jlimit (0, 3, (int) v.getProperty ("backdrop", fallback.backdrop));
    t.mascot       = juce::jlimit (0, 1, (int) v.getProperty ("mascot", fallback.mascot));
    t.scene        = juce::jlimit (0, (int) scene::numKinds - 1, (int) v.getProperty ("scene", fallback.scene));
    t.art          = juce::jlimit (0, (int) scene::numKinds - 1, (int) v.getProperty ("art", fallback.art));
    return t;
}

Theme Theme::fromJson (const juce::String& json, const Theme& fallback)
{
    return fromVar (juce::JSON::parse (json), fallback);
}

//==============================================================================
namespace
{
    using C = juce::Colour;
    C hex (juce::uint32 rgb) { return C (0xff000000u | rgb); }

    Theme make (const char* name,
                std::initializer_list<juce::uint32> rgb,
                float glow, float width, float persistence, float corner, bool scan,
                float grit = 0.0f, float chamfer = 0.0f, bool hud = false)
    {
        Theme t;
        t.name = name;
        t.isFactory = true;
        size_t i = 0;
        for (auto c : rgb) t.colours[i++] = hex (c);
        jassert (i == (size_t) numRoles);
        t.glow = glow; t.beamWidth = width; t.persistence = persistence; t.cornerRadius = corner; t.scanlines = scan;
        t.grit = grit; t.chamfer = chamfer; t.hud = hud;
        return t;
    }
}

namespace
{
    Theme withStyle (Theme t, int face, bool segment, bool graticule, int backdrop, int mascot, int scene = 0)
    {
        t.face = face; t.segment = segment; t.graticule = graticule; t.backdrop = backdrop; t.mascot = mascot; t.scene = scene;
        return t;
    }
}

const std::vector<Theme>& Theme::factoryPresets()
{
    //                      chassis   edge      screen    grid      label     labelDim  scrText   beam      beamAlt   accent    good      warn      bad       mLow      mMid      mHigh
    static const std::vector<Theme> presets = []
    {
      std::vector<Theme> list
      {
        //                                                                                                                                                                  glow  width  after  corner scan   grit  chamf  hud
        // (the colours of its own Art, a camera that sees heat: violet, magenta, ember and gold)
        make ("Grime",      { 0x1A1322, 0x43304F, 0x0C0813, 0x2B1D39, 0xF3E6DC, 0x9A85A0, 0xE3BBA8, 0xFFB42E, 0xDB3A82, 0xFF5B33, 0xB4D455, 0xFFC94A, 0xFF3B30, 0x8C2F92, 0xF25A3C, 0xFFD860 }, 0.70f, 1.5f, 0.65f, 3.0f, true,  0.65f, 9.0f, true),
        // (the colours of its own Art, Mars at the end of the day: rust, sand, and the blue around the sun)
        make ("Rust",       { 0x1C1210, 0x4A2C20, 0x0F0806, 0x331C12, 0xF4DFCB, 0x9C7A66, 0xE4AE84, 0xFF8F4F, 0x86C8EE, 0xFF5E2B, 0x9CCB74, 0xFFC25A, 0xFF3D2E, 0xB65A30, 0xFFAB55, 0xFF3D2E }, 0.60f, 1.5f, 0.65f, 5.0f, false, 0.45f, 0.0f, false),
        make ("Lab Cream",  { 0xE6DECB, 0xBDB39C, 0x16181A, 0x2A2F32, 0x2A2723, 0x7C7466, 0xC8C1AD, 0xF3EAD2, 0xE3A35A, 0xD4552B, 0x5E9F59, 0xD99A2E, 0xD0412A, 0x6FA56B, 0xE0B342, 0xD8452B }, 0.55f, 1.6f, 0.60f, 6.0f, false, 0.12f, 0.0f, false),
        make ("Carbon",     { 0x151515, 0x2B2B2B, 0x0A0A0A, 0x1E1E1E, 0xE7E3D9, 0x7F7B74, 0xBDB8AC, 0xF2EEE4, 0x8DB6FF, 0xFF6B3D, 0x6BCB77, 0xFFC24B, 0xFF5A4E, 0x5FBF6C, 0xF2C94C, 0xFF5A4E }, 0.50f, 1.5f, 0.55f, 6.0f, false, 0.30f, 6.0f, true),
        make ("Phosphor",   { 0x1A201B, 0x2F3B31, 0x040A05, 0x123019, 0xB9E2BF, 0x5F8166, 0x7CFF9A, 0x66FF8C, 0x2CD9A3, 0x9CFF6A, 0x66FF8C, 0xE6FF6A, 0xFF5F4A, 0x2FBF5A, 0xC8FF4A, 0xFF5F4A }, 0.80f, 1.6f, 0.75f, 4.0f, true,  0.45f, 4.0f, false),
        make ("Amber",      { 0x1F1913, 0x3B2F23, 0x0C0805, 0x2C1E10, 0xF1D8B2, 0x8B7459, 0xFFB347, 0xFFB347, 0xFF7A2F, 0xFFCC66, 0xC9D96B, 0xFFCC66, 0xFF5533, 0xD98C2B, 0xFFC04D, 0xFF5533 }, 0.75f, 1.6f, 0.70f, 4.0f, true,  0.50f, 6.0f, false),
        make ("Arctic",     { 0xE8ECF0, 0xC2CAD2, 0x0F1721, 0x1F2C3A, 0x1C2632, 0x6A7685, 0xBFD6EA, 0x7FE3FF, 0xC79BFF, 0x2F7BFF, 0x2FBF8A, 0xF2A93B, 0xEF4B5B, 0x34C3A0, 0x7FC8FF, 0xEF4B5B }, 0.55f, 1.5f, 0.55f, 8.0f, false, 0.08f, 0.0f, false),
        make ("Dusk",       { 0x221E2B, 0x3A3347, 0x0F0C15, 0x241E31, 0xE9E1F5, 0x8D83A0, 0xD8C8FF, 0xFF8AD8, 0x8AB4FF, 0xFF5FA8, 0x7AE0B5, 0xFFC46B, 0xFF5470, 0x8A7CFF, 0xFF8AD8, 0xFF5470 }, 0.65f, 1.6f, 0.60f, 10.0f, false, 0.25f, 8.0f, true),
        withStyle (make ("Oscilloscope", { 0xC4C8CB, 0x8C9398, 0x0A1A1A, 0x2E5F52, 0x15191C, 0x3C5A86, 0x9BF2C8, 0x66FFA8, 0xFFD35C, 0x2B5EA6, 0x2F9E5C, 0xD4881C, 0xC62F28, 0x2F9E5C, 0xE0C040, 0xC62F28 }, 0.85f, 1.4f, 0.80f, 6.0f, false, 0.12f, 0.0f, false),
                   Theme::brushedFace, false, true, 2, 0),
        withStyle (make ("Fighter Jet",  { 0x2A2F33, 0x474E54, 0x030805, 0x0E3318, 0xD9DED6, 0x808A82, 0x4DFF88, 0x44FF7C, 0xFFB31A, 0xFFCC00, 0x44FF7C, 0xFFB31A, 0xFF2F2F, 0x2FD36A, 0xFFCC00, 0xFF2F2F }, 0.75f, 1.3f, 0.60f, 2.0f, false, 0.40f, 7.0f, true),
                   Theme::plainFace, false, false, 3, 0, 4),
        withStyle (make ("Dolphin",      { 0x0A0B0E, 0x25272E, 0x03141A, 0x0A2C33, 0xD8E8FF, 0x6D7787, 0x58E8FF, 0x39E6FF, 0xFF4FD8, 0xFF2A2A, 0x39FFB0, 0xFFCF3A, 0xFF2A4A, 0x1FD1FF, 0x7CFF6A, 0xFF2A4A }, 0.85f, 1.6f, 0.60f, 10.0f, false, 0.04f, 0.0f, false),
                   Theme::glossyFace, true, false, 2, 1, 5),
        withStyle (make ("OG Towers",    { 0x05070F, 0x1A2140, 0x02040C, 0x0F1838, 0xDFE8FF, 0x6A7499, 0x9FB8FF, 0x8FB7FF, 0xC9A7FF, 0x3D7BFF, 0x6FE0FF, 0xFFD36A, 0xFF4F6D, 0x2B5CFF, 0x8FB7FF, 0xFF4F6D }, 0.95f, 1.5f, 0.70f, 4.0f, false, 0.10f, 0.0f, false),
                   Theme::frostedFace, false, false, 1, 0, scene::towers),      // the light towers live behind the panels too
        // themes with a living scene (scene::Kind) behind the panels and in the Art monitor
        withStyle (make ("Hyperdrive",    { 0x120A1F, 0x3A2458, 0x07040F, 0x2A1848, 0xF2E6FF, 0x8C79A8, 0xC9B6FF, 0x29F0FF, 0xFF3FD2, 0xFF2E88, 0x3CFFB0, 0xFFD23F, 0xFF3355, 0x29F0FF, 0xC86BFF, 0xFF2E88 }, 0.95f, 1.6f, 0.70f, 2.0f, false, 0.15f, 10.0f, true),
                   Theme::glossyFace, false, false, 2, 0, 1),
        withStyle (make ("Comic Villain", { 0xF1E6C8, 0x111111, 0x111111, 0x3A3A3A, 0x111111, 0x5A4E3C, 0xF1E6C8, 0xFFD23F, 0x2BB3C0, 0xE23A2E, 0x3FA34D, 0xFFC21A, 0xE23A2E, 0x2BB3C0, 0xFFD23F, 0xE23A2E }, 0.0f, 2.2f, 0.50f, 0.0f, false, 0.0f, 0.0f, false),
                   Theme::comicFace, false, false, 2, 0, 2),
        withStyle (make ("Boi Burro",     { 0x6B4A2E, 0x3B2615, 0x1E2416, 0x34402A, 0xF6EAD2, 0xC9AE86, 0xE9DDB8, 0xF2C14E, 0x4E8FD6, 0xD9622B, 0x8DBF4A, 0xF2A93B, 0xD9452B, 0x8DBF4A, 0xF2C14E, 0xD9452B }, 0.45f, 1.7f, 0.60f, 5.0f, false, 0.35f, 0.0f, false),
                   Theme::woodFace, false, false, 2, 0, 3),
        withStyle (make ("Night Drive",   { 0x121316, 0x2E3138, 0x05070A, 0x1A2230, 0xE8ECEF, 0x7D8790, 0xFF9A4A, 0xFF7A1A, 0x4FC3FF, 0xFF3B1F, 0x5EE08A, 0xFFB020, 0xFF2A2A, 0x4FC3FF, 0xFF9A3D, 0xFF2A2A }, 0.80f, 1.6f, 0.60f, 9.0f, false, 0.18f, 0.0f, false),
                   Theme::glossyFace, true, false, 2, 0, scene::highway),
        withStyle (make ("Fractal",       { 0x0B0A12, 0x2A2440, 0x05040A, 0x1D1830, 0xEDE7FF, 0x857DA3, 0xBFA8FF, 0x3DF5FF, 0xFF4FD8, 0xFFD84A, 0x4DFFA6, 0xFFB347, 0xFF4D6D, 0x3DF5FF, 0xB57BFF, 0xFF4FD8 }, 0.95f, 1.6f, 0.75f, 7.0f, false, 0.10f, 0.0f, false),
                   Theme::frostedFace, false, false, 2, 0, scene::fractal),
        // (black and white, like its Art, and one red, only for what is loud or wrong)
        make ("Signal",     { 0x000000, 0xFFFFFF, 0x000000, 0x333333, 0xFFFFFF, 0xB4B4B4, 0xFFFFFF, 0xFFFFFF, 0x9C9C9C, 0xFFFFFF, 0xFFFFFF, 0xFFB52E, 0xFF2E2E, 0x8A8A8A, 0xFFFFFF, 0xFF2E2E }, 0.0f,  2.0f, 0.30f, 0.0f, false, 0.0f,  0.0f, false),
      };
      // every theme has its own Art monitor
      const std::pair<const char*, int> arts[] = {
          { "Grime", scene::thermal }, { "Rust", scene::rover }, { "Lab Cream", scene::skyline }, { "Carbon", scene::sphere },
          { "Phosphor", scene::terminal }, { "Amber", scene::radar }, { "Arctic", scene::aurora }, { "Dusk", scene::tunnel },
          { "Oscilloscope", scene::lissajous }, { "OG Towers", scene::towers }, { "Signal", scene::opart } };
      for (auto& t : list)
          for (auto& [name, kind] : arts)
              if (t.name == name)
              {
                  t.art = kind;
                  if (t.scene == 0) t.scene = kind;     // the same scene also lives behind the panels
              }
      return list;
    }();
    return presets;
}

int Theme::artKind() const noexcept
{
    if (scene != 0) return scene;
    if (art != 0)   return art;
    return scene::hyperdrive;
}

Theme Theme::defaultTheme()
{
    return factoryPresets().front();
}

Theme Theme::derivedFrom (juce::Colour accent, bool light, const juce::String& newName)
{
    // (white, grey and black have no colour of their own: they make a theme of greys, not a red one)
    const auto h = accent.getHue(), its = accent.getSaturation(), tint = juce::jmin (1.0f, its * 6.0f);
    const auto s = juce::jmax (its, 0.35f * tint);
    auto hsb = [tint] (float hue, float sat, float bri) { return juce::Colour::fromHSV (std::fmod (hue + 1.0f, 1.0f), sat * tint, bri, 1.0f); };

    Theme t;
    t.name = newName;
    t[Role::chassis]     = light ? hsb (h, 0.10f, 0.91f) : hsb (h, 0.18f, 0.12f);
    t[Role::chassisEdge] = light ? hsb (h, 0.14f, 0.74f) : hsb (h, 0.18f, 0.22f);
    t[Role::screen]      = hsb (h, 0.30f, 0.06f);
    t[Role::grid]        = hsb (h, 0.30f, 0.19f);
    t[Role::label]       = light ? hsb (h, 0.20f, 0.16f) : hsb (h, 0.08f, 0.92f);
    t[Role::labelDim]    = light ? hsb (h, 0.12f, 0.48f) : hsb (h, 0.10f, 0.55f);
    t[Role::screenText]  = hsb (h, 0.18f, 0.82f);
    t[Role::beam]        = hsb (h, s * 0.55f, 1.0f);
    t[Role::beamAlt]     = hsb (h + 0.5f, s * 0.6f, 1.0f - 0.38f * (1.0f - tint));
    // (a button of the body's own colour would not be seen; any other colour is taken as it is)
    const auto body = t[Role::chassis];
    const auto away = juce::jmax (std::abs (accent.getFloatRed() - body.getFloatRed()), std::abs (accent.getFloatGreen() - body.getFloatGreen()), std::abs (accent.getFloatBlue() - body.getFloatBlue()));
    t[Role::accent]      = away < 0.16f ? draw::readable (accent, body, 1.8f) : accent;
    t[Role::good]        = juce::Colour::fromHSV (0.36f, 0.55f, 0.80f, 1.0f);
    t[Role::warn]        = juce::Colour::fromHSV (0.11f, 0.75f, 0.95f, 1.0f);
    t[Role::bad]         = juce::Colour::fromHSV (0.01f, 0.78f, 0.95f, 1.0f);
    t[Role::meterLow]    = hsb (h, s * 0.7f, 0.75f);
    t[Role::meterMid]    = hsb (h + 0.08f, s * 0.5f, 1.0f);
    t[Role::meterHigh]   = t[Role::bad];
    t.grit = light ? 0.12f : 0.5f;
    t.chamfer = light ? 0.0f : 8.0f;
    t.hud = ! light;
    return t;
}

} // namespace suite
