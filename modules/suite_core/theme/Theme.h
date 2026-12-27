#pragma once

namespace suite
{

//==============================================================================
/** Every colour of the interface is one of these semantic roles.
    Themes are just a table of roles -> colours (+ a few style values), so the
    same theme drives every plugin of the suite. */
enum class Role
{
    chassis,        // body of the plugin
    chassisEdge,    // borders, separators, bezels
    screen,         // background of the displays
    grid,           // grid lines inside displays
    label,          // primary text on the chassis
    labelDim,       // secondary text on the chassis
    screenText,     // text/scale inside displays
    beam,           // main trace (mid / left / spectrum)
    beamAlt,        // second trace (side / right / peak hold)
    accent,         // selection, active controls
    good,           // "in range" status
    warn,           // "approaching limit"
    bad,            // "over / problem"
    meterLow,       // meter gradient: bottom
    meterMid,       // meter gradient: middle
    meterHigh,      // meter gradient: top
    numRoles
};

constexpr int numRoles = (int) Role::numRoles;

struct RoleInfo
{
    const char* id;         // in the theme files
    const char* label;      // what people call it
    const char* help;
};

const RoleInfo& getRoleInfo (Role r);

//==============================================================================
struct Theme
{
    juce::String name { "Untitled" };
    bool isFactory = false;

    std::array<juce::Colour, numRoles> colours {};

    float glow         = 0.55f;  // 0..1   bloom around traces
    float beamWidth    = 1.6f;   // px     trace thickness
    float persistence  = 0.55f;  // 0..1   phosphor afterglow of the X-Y display
    float cornerRadius = 6.0f;   // px     roundness of panels
    bool  scanlines    = false;  //        CRT scanline overlay on displays
    float grit         = 0.0f;   // 0..1   grain, scratches and dust ("used future" look)
    float chamfer      = 0.0f;   // px     cut corners instead of rounded ones (0 = rounded)
    bool  hud          = false;  //        HUD corner brackets and tick marks
    int   face         = 0;      //        surface: 0 plain, 1 brushed metal, 2 glossy plastic, 3 frosted glass
    bool  segment      = false;  //        big numbers as 7-segment LCD / VFD digits
    bool  graticule    = false;  //        oscilloscope graticule (divisions + minor ticks) on scopes
    int   backdrop     = 0;      //        workspace background: 0 HUD grid, 1 light towers, 2 clean, 3 cockpit HUD
    int   mascot       = 0;      //        standby animation: 0 none, 1 dolphin
    int   scene        = 0;      //        animated art behind the panels and in the Art monitor (scene::Kind)
    int   art          = 0;      //        what the Art monitor shows when there is no scene (0 = the scene / Hyperdrive)

    enum Face { plainFace = 0, brushedFace, glossyFace, frostedFace, comicFace, woodFace, numFaces };

    juce::Colour  operator[] (Role r) const noexcept  { return colours[(size_t) r]; }
    juce::Colour& operator[] (Role r) noexcept        { return colours[(size_t) r]; }

    /** Smooth gradient low -> mid -> high, norm in 0..1 */
    juce::Colour meterColourAt (float norm) const noexcept;
    juce::ColourGradient meterGradient (juce::Point<float> bottom, juce::Point<float> top) const;

    /** The scene the Art monitor shows. */
    int artKind() const noexcept;

    //==============================================================================
    /** This theme as it is drawn: the colours of small text (labelDim, and the ones below) made as much
        stronger as reading needs - contrast 4.5 : 1 or more - on this theme's own surfaces, measured as they
        are really drawn (material, grain, vignette, glass).  A theme that already reads well is unchanged. */
    Theme legible() const;

    // worked out by legible(), not part of the theme's data (not saved, not compared)
    juce::Colour axisText, captionText;             // inside the displays: scales; titles and read-outs
    juce::Colour figureText;                        // on the cards and the body: small thin figures and sentences
    juce::Colour bodySeen, cardSeen, screenSeen;    // the surfaces, where text is hardest to read on them

    juce::Colour axis() const noexcept      { return axisText.isTransparent()    ? (*this)[Role::screenText].withAlpha (0.6f)  : axisText; }
    juce::Colour caption() const noexcept   { return captionText.isTransparent() ? (*this)[Role::screenText].withAlpha (0.75f) : captionText; }
    juce::Colour figures() const noexcept   { return figureText.isTransparent()  ? (*this)[Role::labelDim]                     : figureText; }

    bool isLightChassis() const noexcept   { return (*this)[Role::chassis].getPerceivedBrightness() > 0.5f; }

    juce::var    toVar() const;
    juce::String toJson() const;
    static Theme fromVar (const juce::var& v, const Theme& fallback);
    static Theme fromJson (const juce::String& json, const Theme& fallback);

    /** Builds a complete, legible theme from a single accent colour. */
    static Theme derivedFrom (juce::Colour accent, bool lightChassis, const juce::String& name);

    static const std::vector<Theme>& factoryPresets();
    static Theme defaultTheme();

    bool operator== (const Theme& o) const noexcept;
};

} // namespace suite
