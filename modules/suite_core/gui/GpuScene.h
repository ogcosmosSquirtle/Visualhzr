#pragma once

namespace suite::gpu
{

/** This process, and whether that one still runs (a driver that crashes takes its program along). */
juce::int64 thisProcess();
bool processRuns (juce::int64 process);

/** The names of this computer's graphics cards, the one the screen is on first.  Only on Windows; empty elsewhere,
    where the system decides which one draws. */
juce::StringArray cards();

/** What a picture can show: one drawing program each (GpuPasses.h). */
enum class World { road, towers, hyperdrive, fighter, turbine, blocks, tunnel, mars, numWorlds };

/** One picture of a world, as its scene left it: what moves and what the sound does to it stay on the processor
    (scene::worldFrame), so that the card and the processor show the same thing. */
struct Frame
{
    World world = World::road;
    int width = 0, height = 0;                      // the picture wanted, in pixels
    juce::Point<float> vanish { 0.5f, 0.5f };       // where what comes at us comes from (0..1 of the picture, y down)
    float smear = 0.0f;                             // how far we move while the shutter is open
    float exposure = 1.55f, seconds = 0.0f, beat = 0.0f;

    static constexpr int numNumbers = 64;
    std::array<std::array<float, 4>, numNumbers> numbers {};        // what the world's program reads (its own names for
                                                                    // them are next to it; x and y of the first: the size drawn)
    /** A small picture of figures that change every time (a landscape, a field of towers): four a point, 0..1. */
    int reliefWidth = 0, reliefHeight = 0;
    std::vector<std::array<uint16_t, 4>> relief;

    void set (int i, float a, float b = 0.0f, float c = 0.0f, float d = 0.0f)   { numbers[(size_t) i] = { a, b, c, d }; }
    /** A colour, as the amount of light it stands for. */
    void light (int i, juce::Colour c, float w = 0.0f)
    {
        set (i, std::pow (c.getFloatRed(), 2.2f), std::pow (c.getFloatGreen(), 2.2f), std::pow (c.getFloatBlue(), 2.2f), w);
    }
    static uint16_t figure (float v) noexcept       { return (uint16_t) juce::jlimit (0, 65535, juce::roundToInt (v * 65535.0f)); }
};

/** Draws Frames on the graphics card, on a thread of its own with an off-screen picture: it works the same
    in every window (detached and see-through ones too), and the interface never waits for the card. */
class SceneRenderer
{
public:
    explicit SceneRenderer (const juce::String& wantedCard = {});     // message thread
    ~SceneRenderer();                       // never waits for a busy driver: what it is doing ends on its own

    void submit (Frame);                    // the newest frame wins; returns at once
    /** The last finished picture (null until there is one of this world), and which one that is, counted. */
    juce::Image latest (World, int* number = nullptr) const;

    struct Status
    {
        enum class State { starting, running, unavailable } state = State::starting;
        juce::String card;                  // the graphics card's own name
        juce::String why;                   // unavailable: the reason, in plain words
        float ms = 0.0f;                    // time per picture, everything included
        float detail = 1.0f;                // pixels drawn per pixel shown, one way (0.34 .. 1.6)
        int pictures = 0;                   // drawn since this scene began
        bool tooSlow = false;               // unavailable because it could not keep up, as coarse as it may get
    };
    Status status() const;

    /** For a bug report: the card and its speed as last seen, or why it was not used; empty if never tried. */
    static juce::String report();

    /** Tools and tests: accept a processor pretending to be a graphics card. */
    static inline bool allowSoftware = false;
    /** Tests: a time per picture (ms) to keep to, for a stand-in as well.  0: a real card's own. */
    static inline float budgetForTests = 0.0f;
    /** Tests: the time per picture (ms) that is too much, for a stand-in as well.  0: a real card's own. */
    static inline float limitForTests = 0.0f;

private:
    struct Impl;
    struct Leaving;
    std::unique_ptr<Impl> impl;
    JUCE_DECLARE_NON_COPYABLE (SceneRenderer)
};

} // namespace suite::gpu
