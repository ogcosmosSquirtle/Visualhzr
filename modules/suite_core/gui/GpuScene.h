#pragma once

namespace suite::gpu
{

/** TEST: Night Drive's world drawn by the graphics card instead of the processor.

    Off unless the user switches it on, and only until the program closes: a graphics driver that
    crashes must never be able to stop the program (or a DAW project) from opening again. */
inline std::atomic<bool> nightDriveTest { false };

/** The names of this computer's graphics cards, the one the screen is on first.  Only on Windows; empty elsewhere,
    where the system decides which one draws. */
juce::StringArray cards();

/** One picture of the road, as the simulation left it (the traffic, the camera and the cockpit stay on the
    processor: the same drive, the same meters). Lengths in pixels are fractions of the picture's height. */
struct RoadFrame
{
    int width = 0, height = 0;              // the picture wanted, in pixels
    float centreX = 0.0f, horizon = 0.0f, focal = 1.0f, pivotY = 0.0f;
    float lean = 0.0f, camX = 0.0f, travelled = 0.0f, speed = 0.0f, seconds = 0.0f;
    float level = 0.0f, low = 0.0f, high = 0.0f, beat = 0.0f;
    std::array<float, 24> bands {};
    juce::Colour beam, accent;
    juce::Point<float> moon;                // direction (x, y at a distance of 1) ...
    float moonSize = 0.03f;                 // ... and radius

    static constexpr int maxCars = 16;
    struct Car { float x = 0.0f, z = 0.0f, brake = 0.0f; bool truck = false; int seed = 0; juce::Colour colour; };
    std::array<Car, maxCars> cars {};
    int numCars = 0;

    std::array<std::array<float, 4>, 11> cabin {};      // the inside of the car: uCab .. uBonnet, as GpuCabin.h names them
};

/** Draws RoadFrames on the graphics card, on a thread of its own with an off-screen picture: it works the same
    in every window (detached and see-through ones too), and the interface never waits for the card. */
class RoadRenderer
{
public:
    explicit RoadRenderer (const juce::String& wantedCard = {});      // message thread
    ~RoadRenderer();                        // never waits for a busy driver: what it is doing ends on its own

    void submit (const RoadFrame&);         // the newest frame wins; returns at once
    juce::Image latest() const;             // the last finished picture (null until there is one)

    struct Status
    {
        enum class State { starting, running, unavailable } state = State::starting;
        juce::String card;                  // the graphics card's own name
        juce::String why;                   // unavailable: the reason, in plain words
        float ms = 0.0f;                    // time per picture, everything included
        float detail = 1.0f;                // pixels drawn per pixel shown, one way (0.4 .. 2)
    };
    Status status() const;

    /** For a bug report: the card and its speed as last seen, or why it was not used; empty if never tried. */
    static juce::String report();

    /** Tools and tests: accept a processor pretending to be a graphics card. */
    static inline bool allowSoftware = false;

private:
    struct Impl;
    struct Leaving;
    std::unique_ptr<Impl> impl;
    JUCE_DECLARE_NON_COPYABLE (RoadRenderer)
};

} // namespace suite::gpu
