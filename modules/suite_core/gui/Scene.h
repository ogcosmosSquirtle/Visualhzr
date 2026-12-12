#pragma once

/*
    Theme scenes: animated, audio-reactive artwork that belongs to a theme.

    A scene is painted behind the panels (the workspace background) and in the
    "Art" monitor, which the user can place, resize and detach like any other
    display.  Scenes are procedural (paths + a tiny software 3D renderer), so
    they scale to any size, follow the theme colours and cost no assets.

      1  Hyperdrive  - a 3D terrain made of the spectrum flies towards you
      2  Comic       - a masked villain on a mic, halftone page, speed lines,
                       onomatopoeia bursts on the beats
      3  Boi Burro   - an ox and a donkey in a low-poly 3D landscape: the ox
                       nods to the bass, the donkey twitches its ears to the
                       highs and brays when it clips; both sleep in silence
*/
namespace suite::scene
{

enum Kind { none = 0, hyperdrive, comic, farm, fighter, dolphin, numKinds };

inline juce::StringArray names()   { return { "None", "Hyperdrive (3D terrain)", "Comic villain", "Boi Burro (ox + donkey)",
                                              "Fighter jet (cockpit flight)", "Dolphin (car-stereo sea)" }; }

/** True if this scene uses the spectrum bands (the host then keeps the FFT running). */
inline bool needsSpectrum (int kind)   { return kind == hyperdrive || kind == fighter || kind == dolphin; }

/** What the music is doing right now (all 0..1). */
struct Input
{
    double seconds = 0.0;          // animation clock
    float level = 0.0f;            // overall loudness
    float low = 0.0f, mid = 0.0f, high = 0.0f;
    float beat = 0.0f;             // transient pulse, decays after each hit
    bool clip = false;             // something just clipped
    bool silent = true;            // no audio (standby)
    float balance = 0.0f;          // -1 left .. +1 right

    std::array<float, 24> bands {};   // spectrum, low -> high (log spaced), 0..1
    std::array<float, 64> wave {};    // the latest waveform, -1..1 (auto-gained)
    bool wantsSpectrum = false;       // set by scenes that use `bands`
};

/** Animation memory of one view of a scene (each view keeps its own). */
struct State
{
    double lastSeconds = 0.0;
    float dt = 0.016f;
    juce::Random rng { 1234 };

    // hyperdrive
    std::vector<std::array<float, 33>> rows;
    float scroll = 0.0f;
    std::array<float, 4> pulses { -1.0f, -1.0f, -1.0f, -1.0f };   // beat waves rushing towards the viewer (z)
    float lastBeat = 0.0f;

    // fighter jet
    float roll = 0.0f, pitch = 0.0f;
    double lastClip = -10.0;

    // dolphin sea
    std::array<float, 16> lcdPeaks {};
    float seaPhase = 0.0f, dolphinX = 0.1f, jump = -1.0f, jumpHeight = 0.3f, splash = -10.0f;

    // comic
    juce::Image halftone;
    struct Boom { float x = 0, y = 0, size = 0; double start = 0; int seed = 0; };
    std::vector<Boom> booms;                  // comic explosions on the big hits
    struct Note { float x = 0, y = 0, drift = 0; double start = 0; int kind = 0; };
    std::vector<Note> notes;                  // music notes rising from the mic
    float comicBeat = 0.0f, noteAcc = 0.0f;
    bool comicWasSilent = true;
    double lastBoom = -10.0, lastBolt = -10.0;
    int word = -1;
    double wordStart = -10.0;
    juce::Point<float> wordPos;
    float wordAngle = 0.0f, jaw = 0.0f;
    double lastWord = -10.0;

    // farm
    juce::Image hills;
    float night = 0.0f, silentFor = 0.0f, nod = 0.0f, ear = 0.0f, donkeyJaw = 0.0f, tail = 0.0f;
    double brayStart = -10.0, mooStart = -10.0, lastMoo = -10.0;
    struct Bird { float x = 0, y = 0, vx = 0, vy = 0, phase = 0, homeX = 0, homeY = 0; int mode = 0; double since = 0; };
    struct Acorn { float x = 0, y = 0, vy = 0; int bounces = 0; double landed = -1.0; };
    std::vector<Bird> birds;          // perched in the cork oak, they take off on the big hits
    std::vector<Acorn> acorns;        // fall from the tree on the bass
    float millAngle = 0.0f, farmBeat = 0.0f;
    double lastFlight = -10.0;

    juce::Rectangle<int> cachedFor;
    bool softwareImages = false;      // set by the host when painting into a transparent window

    // pre-rendered skies (big gradients are expensive to fill every frame)
    juce::Image sky, skyNight;
    juce::Rectangle<int> skyFor;
};

/** Paints scene `kind` into `area`.  `asBackground`: behind the panels (calmer, no frame).
    `characters`: false = only the landscape (when an Art monitor already shows the characters). */
void paint (juce::Graphics&, juce::Rectangle<float> area, const Theme&, const Input&, State&, int kind, bool asBackground,
            bool characters = true);

} // namespace suite::scene
