// A scene drawn on a thread of its own, so that a heavy one never holds up the meters.
#pragma once

namespace suite::gpu { class SceneRenderer; }

namespace suite::scene
{

/**
    A picture to draw into, on any thread.

    JUCE's software renderer keeps one glyph cache for the whole program that is not made for two threads; here
    every letter comes straight from its typeface instead (those have their own locks).
*/
class Canvas
{
public:
    explicit Canvas (const juce::Image&);
    std::unique_ptr<juce::LowLevelGraphicsContext> context;
    juce::Graphics g;
    JUCE_DECLARE_NON_COPYABLE (Canvas)
};

/** How much a scene is enlarged in a window of this size: beyond some 1070 x 600 points it is laid out no larger, only
    drawn larger (its texts and lines grow with it).  Skies, walls and crowds the size of a whole screen cost as much as
    the rest of the program, and small print in a huge picture is not worth having. */
inline float enlargement (float width, float height)       { return juce::jmax (1.0f, std::sqrt (width * height / 640000.0f)); }

/**
    Draws a theme's scene on its own thread.  The interface posts what to draw (the sound, the theme, the size)
    with every frame and shows the latest finished picture; while a picture is being drawn, the newest job waits
    and starts right after it.
*/
class Stage : private juce::Thread
{
public:
    struct Job
    {
        Theme theme;
        Input in;
        int kind = 0;
        juce::Rectangle<float> area;            // the scene's own coordinates
        int width = 1, height = 1;              // pixels it is drawn at
        int shownWidth = 0, shownHeight = 0;    // the finished picture's size (0: as drawn)
        juce::Colour veil;                      // laid over it
        juce::Image overlay;                    // ...and this (a software image), from its pixel `overlayAt` on: a display's glass
        juce::Point<int> overlayAt;
        bool background = false, characters = true;
        bool argb = false;                      // the finished picture as ARGB (still opaque): what the graphics card takes as it is
        std::shared_ptr<gpu::SceneRenderer> card;     // who draws the scene's world, when that is the graphics card
        std::function<void (State&)> first;     // on the drawing thread, before the picture...
        std::function<void()> then;             // ...and after it, before it is handed over
    };

    explicit Stage (const juce::String& name);
    static int made (const juce::String& name);     // how many of that name there have been: a scene that goes on in another window needs no new one
    ~Stage() override;

    void post (Job);                            // returns at once
    /** Draws on the calling thread, once the picture under way is done: `with` gets the scene's state first. */
    juce::Image paintNow (const Job&, const std::function<void (State&)>& with);
    void withState (const std::function<void (State&)>&);      // between two pictures

    juce::Image latest (int* kind = nullptr) const;
    bool takeNewPicture() noexcept              { return fresh.exchange (false); }
    float lastMs() const noexcept               { return pictureMs.load(); }        // time the last picture took
    float lastFixedMs() const noexcept          { return fixedMs.load(); }          // of it: what the size it is shown at costs, however it is drawn

    /** For the diagnostics: what every stage of this program is doing, e.g. "art 940x150: 58 per second, 4.1 ms each". */
    static juce::StringArray report();

private:
    void run() override;
    juce::Image draw (const Job&);

    juce::CriticalSection lock;                 // the job and the finished picture
    juce::CriticalSection drawing;              // the state: one picture at a time
    Job job;
    bool hasJob = false;
    juce::Image work, front, back;
    int frontKind = -1;
    juce::Image before;                         // the processor's last picture, fading into the card's first ones
    double fadeFrom = 0.0;
    int worldSeen = -1;                         // which of the card's pictures was the last one shown...
    int worldUsed = -1;                         // ...and which the last one drawn upon: it has the instruments in it
    bool byCard = false;                        // the last picture
    State state;
    std::atomic<bool> fresh { false };
    std::atomic<float> pictureMs { 0.0f }, fixedMs { 0.0f };
    juce::SharedResourcePointer<draw::RowHelper> helper;

    // the last second, for the report
    double windowStart = 0.0, windowMs = 0.0;
    int windowCount = 0;
    juce::String speed;                         // (guarded by `lock`)
};

/** A theme's Art as a small still picture, with a set sound; on any thread.  `stop`: asked now and then whether to give up. */
juce::Image still (const Theme&, int width, int height, const std::function<bool()>& stop);

} // namespace suite::scene
