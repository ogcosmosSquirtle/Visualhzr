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

enum Kind { none = 0, hyperdrive, comic, farm, fighter, dolphin, towers, aurora, lissajous, rover, skyline, tunnel,
            highway, fractal, alley, sphere, testcard, terminal, radar, thermal, broadcast, opart, numKinds };

inline juce::StringArray names()   { return { "None", "Hyperdrive (3D terrain)", "Comic villain", "Boi Burro (ox + donkey)",
                                              "Fighter jet (cockpit flight)", "Dolphin (car-stereo sea)", "Light towers (3D)",
                                              "Aurora (frozen lake)", "Vector scope (CRT + knobs)", "Mars (rover + spectrum)", "Isometric spectrum", "Neon tunnel",
                                              "Highway (night drive)", "Fractals", "Neon alley (rain)", "Spectral sphere",
                                              "Test card", "Terminal (green screen)", "Radar (amber PPI)", "Thermal drone",
                                              "Broadcast scopes", "Op art (black & white)" }; }

/** True if this scene uses the spectrum bands (the host then keeps the FFT running).  All of them do, somewhere; a list of those
    that do had left out three that had come to need it: their city, their ring and their ridges only moved while another
    monitor asked for the spectrum. */
inline bool needsSpectrum (int kind)     { return kind != none; }

/** The 24 bands of `Input::bands`: from 40 Hz to 16 kHz, each as wide as the next to the ear.  Whoever measures them and
    whoever writes a frequency beside them asks here (scales written from memory once stood a band off). */
struct Bands
{
    static constexpr int count = 24;
    static constexpr float lowest = 40.0f, highest = 16000.0f;
    /** The frequency at a place on the scale: 0 where the first band begins .. 24 where the last one ends. */
    static float frequency (float place) noexcept      { return lowest * std::pow (highest / lowest, place / (float) count); }
    /** Where a frequency stands on that scale. */
    static float place (float hz) noexcept             { return (float) count * std::log (hz / lowest) / std::log (highest / lowest); }

    /** The five figures the scenes write along their bands. */
    struct Mark { const char* text; float hz; };
    static constexpr std::array<Mark, 5> marks {{ { "40", 40.0f }, { "160", 160.0f }, { "630", 630.0f }, { "2.5k", 2500.0f }, { "10k", 10000.0f } }};
};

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
    std::array<float, 24> peakHz {};  // the frequency of the loudest tone in each of them (0: not measured)
    std::array<float, 64> wave {};    // the latest waveform, -1..1 (auto-gained)
    std::array<float, 128> left {}, right {};   // the latest stereo samples (auto-gained), for X-Y figures
    float vuL = -40.0f, vuR = -40.0f; // VU meter levels (0 VU = the user's reference), for VU needles in scenes
    float width = -1.0f;              // how wide the stereo image is, 0..1, as the X-Y monitor says (-1: not measured)
    float bpm = 0.0f;                 // the tempo as measured (or the DAW's), 0 while it is not known: never guessed by a scene
    bool wantsSpectrum = false;       // set by scenes that use `bands`
};

/** Which band is the loudest, for something that points at it: at once when another is clearly louder, and after a moment
    also when it is only just louder, so that it neither jumps to and fro nor stays where it is no longer true. */
struct Loudest
{
    /** Where in a spectrum the loudest tone of the lines `from` to `to` is, between the lines too.  When it is highest at
        the border, the tone itself lies beyond: up to its top, or the border would be taken for its frequency. */
    static float toneIn (const float* spectrum, int lines, int from, int to);
    int band = -1;                    // -1: nothing to hear
    float hz = 0.0f;                  // the frequency of its loudest tone
    std::array<float, 24> level {};   // how loud each band is, eased
    void follow (const Input&, float dt);
private:
    float leading = 0.0f;             // how long another one has been louder
};

struct FractalDive;     // the Mandelbrot dive's background renderer (Scene.cpp)

/** Animation memory of one view of a scene (each view keeps its own). */
struct State
{
    bool byCard = false;            // the graphics card has been asked for this scene's pictures
    double lastSeconds = 0.0;
    float dt = 0.016f;
    juce::Random rng { 1234 };

    // hyperdrive
    std::vector<std::array<float, 33>> rows;
    std::vector<std::array<float, 33>> rowsShown;  // iso spectrum: the heights on screen, easing to `rows`
    float scroll = 0.0f, terrainSpeed = 0.0f;
    float terrainHigh = 0.0f;                      // how high the mountains of `rows` were made (a low window has lower ones)
    juce::uint32 rowCount = 0;                     // rows that have come so far
    std::array<float, 4> pulses { -1.0f, -1.0f, -1.0f, -1.0f };   // beat waves rushing towards the viewer (z)
    float lastBeat = 0.0f;

    // fighter jet
    float roll = 0.0f, pitch = 0.0f;
    juce::Image layer;                // the world drawn upright, rotated as a whole
    juce::Image layer2;               // ...rotated, at half the target's pixels (then doubled into the target)
    double lastClip = -10.0;

    // new scenes
    std::vector<juce::Path> trails;                 // vector scope afterglow
    float morph = 0.0f;                             // vector scope: shape morph
    float wireSpeed = 0.35f, wireSize = 0.32f, wireWobble = 0.0f, wireGlow = 0.0f;   // vector scope: eased motion
    float wireKick = 0.0f;                                                          // vector scope: the beat's push
    std::array<float, 24> wireBands {};                                             // vector scope: eased spectrum
    std::array<float, 6> knobs {};                  // vector scope: the front panel knobs
    std::vector<std::array<float, 24>> ridges;      // vector scope: the spectrum of the last seconds, the newest first...
    float ridgeStep = 0.0f, scopeBeat = 0.0f;       // ...and how far the next one is
    std::array<float, 3> echoes { 9.0f, 9.0f, 9.0f };       // vector scope: what a beat throws off the figure, since when
    float spin = 0.0f, tunnelZ = 0.0f, gauge = 0.0f;
    juce::Point<float> wave { 99.0f, 0.0f };        // tunnel: a beat's wave of light (how far on, how strong)
    struct Spark { float x = 0, y = 0, vx = 0, vy = 0; double start = 0; };
    std::vector<Spark> sparks;
    std::vector<float> towerH;               // light towers: current heights
    float towerLift = 1.5f;                  // light towers: how high the camera rides
    std::array<juce::Point<float>, 4> flareAt {};          // thermal: rooftop flares (world positions)
    std::array<double, 4> flareT { -10.0, -10.0, -10.0, -10.0 };
    int flareNext = 0;
    double heliT = -100.0;                                  // thermal: the helicopter's last pass
    std::array<float, 4> heatWaves { 9.0f, 9.0f, 9.0f, 9.0f };      // thermal: how far each beat's warmth has come over the roofs
    juce::Point<float> closeAt;                             // thermal: where the second, closer picture looks (in the city)
    int closeOn = -1;                                       // ...and at what
    float closeGain = 1.2f, closeZoom = 2.6f;               // ...how sensitive it is just now, and how close
    std::array<std::pair<int, float>, 3> carNames { { { -1, 0.0f }, { -1, 0.0f }, { -1, 0.0f } } };   // how strong the followed cars' names are, by number
    float heliSide = 1.0f;
    // op art: the work on show and the one that it turns into, how far that is, the three balls, waves of colour
    int opAct = 0, opNext = -1;
    double opSince = 0.0;
    float opWipe = 0.0f, opPhase = 0.0f, opTurn = 0.0f, opWasBeat = 0.0f;
    std::array<float, 3> opBall {};          // how loud the bass, the middle and the highs are, eased
    std::array<float, 24> opBands {};
    std::array<float, 4> opWaves { 9.0f, 9.0f, 9.0f, 9.0f };       // how far each beat's wave has come
    float bearX = 0.0f, fishBite = 0.0f, fishJump = -10.0f;   // arctic: the polar bear, the fisherman
    float pengWalk = 0.0f;                                      // arctic: the penguin pacing by the fisherman
    struct Seed { float x, y, vx, vy, age; };
    std::vector<Seed> seeds;                                  // farm close-up: dandelion seeds
    struct Mars                                               // Rust: what the rover, the helicopter and the giants are doing...
    {
        struct Puff { float x, y, z, vx, vy, age, life, size; };
        float night = 0.0f, light = 0.0f, speed = 0.0f, wasBeat = 0.0f;
        float lift = 0.0f, nose = 0.0f, lean = 0.0f, liftV = 0.0f, noseV = 0.0f, leanV = 0.0f;       // the body on its springs: height, nose up, leaning (radians), and how fast
        int kicks = 0;
        double goneX = 0.0, goneZ = 0.0, way = 0.0;           // how far it has come over the plain (metres), and along its own way
        std::array<std::array<float, 3>, 2> feet {};          // how high each wheel stands: our side and the far one, from the front
        float turn = 0.95f, nod = 0.0f;                       // the head
        int mood = 0;                                         // ...calm, delighted, frowning
        std::array<float, 24> bands {}, gaze {};              // the giants: how loud each one's band is (eased), where it looks (radians; to the right)
        std::array<int, 24> shown {};                         // ...and which picture of its head that is
        bool met = false;                                     // (they have been given their heads)
        std::array<float, 24> sway {};                        // how far each leans its head to the beat (radians)
        struct Gate                                           // the portal that the graphics card shows in their place (GpuGate.h)
        {
            static constexpr int size = 128;                  // points of the figure's picture across
            static constexpr float reach = 1.25f;             // (the picture shows that much each way)
            float open = 0.0f, light = 0.0f, hold = 0.0f;     // 0 shut .. 1; how bright; how firmly the two hold it (0: asleep)
            float xx = 0.0f, xy = 0.0f, yy = 0.0f, longest = 0.0f, widest = 0.0f;       // the X-Y figure: how it spreads, how far it gets along its axis and across
            juce::Point<float> axis { 0.0f, 1.0f };           // right, up
            std::array<float, 4> figure {};                   // the tear: its axis, half its length and width (1: as far as it may reach)
            float drawn = 0.0f;                               // how large the figure is drawn in it
            std::vector<float> trace;                         // the figure itself, fading
            std::array<int, 2> lamps {};                      // lit on each keeper's chest
            std::array<std::array<juce::Point<float>, 4>, 2> arms {};      // near elbow and hand, far elbow and hand
            std::array<float, 2> tilt {}, eyes {}, lean {};   // ...how its head is held, how bright its eyes are, how far it leans back (radians)
            float over = 0.0f, inside = 0.0f;                 // how high the tear is, and how high above its middle there is nothing but tear (its reach is 1; eased)
            struct Grain { float x, y, vx, vy, age, size; };  // sand that falls off them when they heave (their units, from the portal's foot)
            std::vector<Grain> sand;
        } gate;
        int foundAt = 0;                                      // which of the places for the helicopter's find is taken, and for how long a better one has been free (s)
        float foundFree = 0.0f;
        /** Where on the last picture there was something to read, with its plate, and how long the helicopter's beam was (points). */
        struct Read { juce::Rectangle<float> found, clock; std::vector<juce::Rectangle<float>> figures; float beam = 0.0f; } read;
        Loudest loudest;                                      // the band the helicopter is at
        juce::Point<float> drone { -1.0e9f, 0.0f }, droneV, aim;       // ...and what its lamp points at
        float flying = 0.0f, rotor = 0.0f, due = 0.0f;
        std::vector<Puff> puffs;
        double lastClip = -100.0;
        float storm = 0.0f, stormWay = 0.0f;                  // how thick the dust is that clipping raises, and how far its clouds have come
        // ...and the pictures of them, at the points of the target
        juce::Image body, shadow, asleep, drone_, mist;
        std::vector<std::array<int, 2>> bodyFrom;             // where in each row of its picture the body begins and ends
        std::vector<juce::Image> heads, wheels, wheelsFar, rocks, giants, necks;
        std::array<juce::Image, 2> hatches;                   // all of the giants' hatches in a row: whole, and what of them stands before the necks
        juce::Point<int> hatchesAt;                           // (points of the target from the scene's corner)
        juce::Rectangle<float> madeFor;
        float scale = 1.0f;
        std::array<juce::Image, 5> figures;                   // the frequencies along the horizon, as they are laid down
        std::array<float, 5> figureWide {};
        float figuresFor = 0.0f, figuresScale = 0.0f;
        void dropPictures()                                   { body = shadow = asleep = drone_ = mist = {}; heads.clear(); wheels.clear(); wheelsFar.clear(); rocks.clear(); giants.clear(); necks.clear(); hatches = {}; madeFor = {}; }
    } mars;
    juce::Colour towerGlowC;               // towers: the colour the sky + floor glow image was made with
    juce::Image towerFog;                  // towers: cached ground fog
    juce::Colour towerFogC;
    std::vector<juce::Image> fogBanks;     // towers: the drifting fog banks, one picture each (alpha 1 at the core)
    juce::Rectangle<int> fogBanksFor;
    juce::Colour fogBanksC;
    juce::Colour bakedC;                   // dolphin: the colour its cached backdrop was made with
    juce::Rectangle<int> gridBakedFor;     // iso spectrum: the floor grid is in the backdrop for this size
    juce::Image glowSprite;                // a soft round glow (white, alpha 1 at the centre to 0 at the rim)
    float alleyZ = 0.0f;                     // neon alley: walked distance
    juce::Image noise;                       // test card: snow
    juce::StringArray termLines;             // terminal: the log
    float termAcc = 0.0f;
    int termCount = 0;
    float sweep = 0.0f;                      // radar: the beam's bearing
    struct Radar
    {
        static constexpr int bearings = 512, ranges = 128, rows = 96;
        std::vector<float> glow;                    // the phosphor, by bearing and range: what the beam left, fading
        std::vector<std::array<uint16_t, 3>> look;  // for every pixel of the tube: bearing, range, share of the next bearing (of 256)
        juce::Image tube, fall;                     // the round picture; the spectrum's last six seconds
        juce::Point<float> ship;                    // where we are off the coast
        double nextRow = 0.0;
        std::array<float, 24> trace {};
    } radar;

    // highway
    struct Car { float x = 0, z = 0, v = 0, brake = 0; int lane = 0, seed = 0; float want = 0; };     // z: its rear bumper; want: its own pace
    std::vector<Car> cars;
    float travelled = 0.0f, speed = 20.0f, camX = 1.8f, steer = 0.0f, lean = 0.0f, rpm = 1.0f, spawnAcc = 0.0f;
    float dice = 0.0f, diceV = 0.0f, sideV = 0.0f, hwBeat = 0.0f, needleL = 0.0f, needleR = 0.0f;
    juce::Image dashImg;                       // night drive: the dashboard's still parts, at the target's pixels
    juce::Rectangle<float> dashFor;            // ...made for this area (target pixels or scene units)
    juce::Colour dashC;
    Loudest scopeLoudest;                      // vector scope: what its large knobs point at: the loudest frequency, and the level
    std::array<float, 2> dialShown { -0.05f, -0.05f };
    std::vector<juce::Image> scopePics;        // ...pictures of the knobs in each step of a turn, and of the lit lamps
    float scopeScale = 1.0f;
    juce::Image scopeImg;                      // vector scope: the panel, tube, graticule and knob faces (opaque)
    juce::Rectangle<float> scopeFor;
    juce::Colour scopeC;
    std::vector<uint8_t> darkMap;              // CRT scenes: scanlines x vignette as one darkening factor per pixel
    juce::Rectangle<float> darkFor;
    int darkKey = 0;
    int myLane = 2, carGear = 3, carSeed = 0;
    double lastLane = -10.0, shiftAt = -10.0;
    juce::Image skyline;
    juce::Image world;                         // what the graphics card drew of this scene (a test; else null)

    // fractals: a Mandelbrot dive rendered on a background thread
    std::shared_ptr<FractalDive> dive;
    double diveLog = 0.0;                    // how far in: the magnification's logarithm since this dive began
    int diveWay = 0, diveLast = -1;          // the way down we are on, and the one that ends in its beginning
    float diveSpeed = 0.3f, diveKick = 0.0f, diveDiv = 2.0f;
    juce::Image fractal;
    std::array<juce::PixelARGB, 256> palette {};
    std::vector<juce::PixelARGB> fracBuf;     // the set before the soft blur
    juce::uint32 paletteKey = 0;
    float fracT = 0.0f, fracHue = 0.0f, fracZoom = 1.0f;
    double fracU = 0.0, kalU = 0.0;           // infinite zoom phases (0..1, wrap seamlessly)

    // dolphin sea
    std::array<float, 16> lcdPeaks {};
    float seaPhase = 0.0f, dolphinX = 0.1f, jump = -1.0f, jumpHeight = 0.3f, splash = -10.0f;
    float seaLoud = 0.0f, seaBeat = 0.0f, seaStep = 0.0f, dolphinRest = 1.5f, dolphinTilt = 0.0f;       // eased loudness; seconds until it may leap again
    std::array<float, 98> sea {}, seaWas {};     // the water's surface: rings that spread from where something fell in

    // comic
    juce::Image halftone;
    std::array<juce::Image, 2> insets;               // what stands still in its small pictures (the eyes, the speaker)
    std::array<juce::Rectangle<float>, 2> insetsFor;
    struct Boom { float x = 0, y = 0, size = 0; double start = 0; int seed = 0; };
    std::vector<Boom> booms;                  // comic explosions on the big hits
    struct Note { float x = 0, y = 0, drift = 0; double start = 0; int kind = 0; };
    std::vector<Note> notes;                  // music notes rising from the mic
    float comicBeat = 0.0f, noteAcc = 0.0f;
    bool comicWasSilent = true;
    double lastBoom = -10.0, lastBolt = -10.0;
    double intruderStart = -100.0, nextIntruder = 0.0;     // comic: the ox or the donkey peeking in (and getting lasered)
    bool intruderOx = true, intruderHeadOnly = false;      // which one, and whether only its head pops up from below
    juce::Image intruderImg;
    int word = -1;
    double wordStart = -10.0;
    juce::Point<float> wordPos;
    float wordAngle = 0.0f, jaw = 0.0f;
    double lastWord = -10.0;

    // farm
    juce::Image hills;
    std::vector<juce::Image> clouds;
    float tractorX = 0.0f;
    float night = 0.0f, silentFor = 0.0f, nod = 0.0f, ear = 0.0f, donkeyJaw = 0.0f, tail = 0.0f;
    double brayStart = -10.0, mooStart = -10.0, lastMoo = -10.0;
    struct Bird { float x = 0, y = 0, vx = 0, vy = 0, phase = 0, homeX = 0, homeY = 0; int mode = 0; double since = 0; };
    struct Acorn { float x = 0, y = 0, vy = 0; int bounces = 0; double landed = -1.0; };
    std::vector<Bird> birds;          // perched in the cork oak, they take off on the big hits
    std::vector<Acorn> acorns;        // fall from the tree on the bass
    float millAngle = 0.0f, farmBeat = 0.0f;
    float barnVane = 0.0f, barnLoft = 0.0f, barnBump = 0.0f;   // farm: the barn's weathervane, hen in the loft, squash on the beat
    double lastFlight = -10.0;
    bool oxAway = false, donkeyAway = false;   // out visiting other windows (see Roam): not drawn here
    double chatStart = -10.0, nextChat = 0.0;  // the two chatting now and then
    int chatDialog = -1, scold = 0;
    // (a bird with mode 3 is away too)

    juce::Rectangle<int> cachedFor;
    bool softwareImages = false;      // set by the host when painting into a transparent window
    // the picture this scene is being drawn into and how scene coordinates map onto its pixels (a scale and
    // an offset), when the caller knows: a scene may then write pixels straight into it (a fast 2x upscale)
    juce::Image* target = nullptr;
    juce::AffineTransform targetXf;
    draw::RowHelper* helper = nullptr;                // takes half of the rows of a large picture (Stage sets it)

    // pre-rendered skies (big gradients are expensive to fill every frame)
    juce::Image sky, skyNight;
    juce::Rectangle<int> skyFor;

    // the scene and the look all of this was made for: paint() starts over with another scene, and with other
    // colours makes its pictures again
    int madeFor = 0;
    Theme look;
    juce::Rectangle<float> shownAt;                   // where the last picture was painted, for how large a window
    void dropPictures();
    /** The window has another size: what is on its way goes on in the new one, in the same place of the picture. */
    void resized (juce::Rectangle<float> was, juce::Rectangle<float> now);
};

/** Rust: the time of day on Mars where its day begins (its Greenwich), from this computer's clock (milliseconds since 1970). */
juce::String marsClock (juce::int64 when);

/** Rust: the pictures of the two that hold its portal, as the graphics card needs them (MarsPictures.h, keeper). */
juce::Image keeperPictures();

/** Rust's portal: how far a place (right, up; its reach is 1) is outside a tear of that shape, as the graphics card draws it. */
float gateEdge (juce::Point<float> at, const std::array<float, 4>& figure);
/** Where Rust's portal stands in a window of that size: its middle, and how far it may reach. */
struct GatePlace { juce::Point<float> middle; float reach = 0.0f; };
GatePlace gatePlace (juce::Rectangle<float> area);

/** Rust in a window of this size: how far the stones in the rover's way are drawn from under the wheels that climb them, at most
    (points), when each lies straight below its wheel. */
float roverGap (juce::Rectangle<float> area);

/** Whether a scene still waits for its first picture from a thread of its own (the fractal): until then it shows an empty ground. */
bool stillEmpty (const State&);

/** Paints scene `kind` into `area`.  Another kind than the last time: the state starts over.  `asBackground`: behind the panels (calmer, no frame).
    `characters`: false = only the landscape (when an Art monitor already shows the characters). */
void paint (juce::Graphics&, juce::Rectangle<float> area, const Theme&, const Input&, State&, int kind, bool asBackground,
            bool characters = true);

/** The world a graphics card can draw for this scene, if it is one of those. */
std::optional<gpu::World> worldOf (int kind);
/** Where the Fighter Jet's cockpit shows the 24 bands (tests look there). */
juce::Rectangle<float> fighterSpectrum (juce::Rectangle<float> area);
/** ...and the plate with all its instruments, below the shield. */
juce::Rectangle<float> fighterInstruments (juce::Rectangle<float> area);

/** Scene `kind` (one with a world) as painted last into `area` with this state, ready for the graphics card
    (gpu::SceneRenderer): the same traffic, the same mountains, the same camera. */
gpu::Frame worldFrame (int kind, juce::Rectangle<float> area, const Theme&, const Input&, const State&, int width, int height);

/** Night Drive's traffic and our own car, one step further, without drawing anything (paint does the same). */
void drive (const Input&, State&, float seconds);

/** Night Drive's dashboard in a window of this size: what of its figures and its radio falls on one another, on the
    dials or out of the window.  Nothing, at any size (for the tests). */
juce::StringArray dashboardFaults (float width, float height);

/**
    Boi Burro beyond its frame.

    When the Art monitor sits in a group of floating windows, now and then the ox
    or the donkey walks out into the neighbouring windows (left / right), stays a
    while looking at them and walks back; the birds of the cork oak fly across
    the group, perch on the other windows and come home.  The animals keep their
    size and pose, so they cross the seams between windows as if the group were
    one big screen.

    Screen coordinates throughout.  The home monitor calls update() every frame;
    every window of the group paints what falls inside its body with paint().
*/
class Roam
{
public:
    struct Window { juce::Rectangle<float> body; float scale = 1.0f; };       // (pixels per point of its screen)

    /** `scene`: where the Art scene is drawn (screen); `home`: that window's body;
        `others`: the other windows of its group.  Moves `st`'s animals out and back. */
    void update (juce::Rectangle<float> scene, juce::Rectangle<float> home, const std::vector<Window>& others,
                 const Input&, State&);
    /** Paints the animals that are out, clipped to `body` (screen); `g` draws in screen coordinates. */
    void paint (juce::Graphics&, juce::Rectangle<float> body) const;
    /** Everything back home at once (theme changed, the group split, the monitor closed). */
    void stop (State&);

    /** The animals that are out, as finished pictures, one for each window with something of them in it: made on the thread
        that draws the scene, so that the interface's thread only copies them. */
    struct Guest { juce::Rectangle<int> area; juce::Image picture; };        // (screen coordinates)
    std::vector<Guest> guests (float homeScale) const;

    /** The scene's thread hands them over, the interface's fetches them.  `by`: the Art monitor that drew them; one that is
        not home any more is not listened to. */
    void show (const void* by, std::vector<Guest>);
    std::vector<Guest> shown() const;
    juce::CriticalSection lock;       // update(), stop() and guests(): one monitor's thread at a time

    /** Screen area that changed since the last update (old + new positions): repaint it. */
    juce::Rectangle<float> dirty() const noexcept   { return dirtyArea; }
    bool isActive() const noexcept                  { return active; }

    std::atomic<const void*> owner { nullptr };      // the Art monitor that is "home" (one per plugin instance)

    /** Something one of them says (speech bubble). */
    struct Line { bool ox = false; juce::String text; double start = 0, length = 0; };

    struct Walker
    {
        bool isOx = false;
        int stage = 0;                // 0 home, 1 going, 2 visiting, 3 coming back
        float x = 0, feetY = 0;       // relative to the home body's top-left
        float scale = 1, dir = 1, walk = 0, target = 0, homeScale = 1, homeDir = 1;
        double until = 0, arrived = 0;
        int remark = -1;              // short bubble on arrival
        bool turned = false;
    };
    struct Flyer
    {
        int bird = -1, stage = 1;     // 1 flying out, 2 perched, 3 flying back
        juce::Point<float> from, to, pos;   // relative to the home body's top-left
        float t = 0, length = 1, phase = 0, dir = 1;
        double until = 0;
    };

private:
    juce::Rectangle<float> walkerBounds (const Walker&) const;
    void finish (State&);

    juce::Rectangle<float> sceneArea, homeBody, dirtyArea, lastDrawn;
    std::vector<Window> neighbours;
    Walker ox, donkey;
    std::vector<Flyer> flyers;
    // pose shared with the scene (so the animals look the same everywhere)
    float nod = 0, ear = 0, jaw = 0, tail = 0, unit = 1, birdScale = 1;
    double seconds = 0, lastMs = 0, nextTrip = 0;   // lastMs: clock of the last update (s)
    std::vector<Line> lines;          // what they are saying right now
    bool active = false;
    juce::Random rng { 77 };
    mutable juce::CriticalSection handover;
    std::vector<Guest> finished;
};

} // namespace suite::scene
