#pragma once

#include "../PluginProcessor.h"
#include "../dsp/TempoKey.h"
#include "Art3D.h"
#include "Rest.h"

namespace visualhzr
{

//==============================================================================
/**
    Base of every display ("screen").  Draws the recessed CRT-like glass with
    the active theme, clips the content, shows standby / freeze states and
    offers a right-click menu with the options of that display.
*/
class Display : public juce::Component,
                public juce::SettableTooltipClient,
                protected suite::ThemeListener
{
public:
    explicit Display (VisualhzrProcessor&);

    /** Called once per frame after the analyser has been updated. */
    virtual void frame()                        { repaint(); }
    /** The same, but a meter with nothing left to move is not drawn again and again: a moment after the sound has
        stopped it rests (~10 pictures a second), and wakes with the first frame of sound.  What does move without
        sound (the pictures, the dolphin, a read-out that follows the mouse) keeps the rhythm of the screen. */
    void nextFrame();
    /** Its window is about to go, and another one to come in its place: what goes on there is left for it. */
    virtual void leave()                        {}
    virtual ViewType type() const = 0;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override   { hovering = true;  repaint(); }
    void mouseExit (const juce::MouseEvent&) override    { hovering = false; hintVisible = false; mousePos.reset(); repaint(); }
    void mouseMove (const juce::MouseEvent& e) override  { mousePos = e.position; }

    std::function<void (ViewType)> onSwitch;               // "show another display here"
    /** Darken + "standby" text when there is no audio (the Art scene has its own night mode). */
    virtual bool dimsInStandby() const   { return true; }
    /** What paintScreen draws hides the glass behind it completely. */
    virtual bool coversGlass() const     { return false; }
    /** ...and that picture already has the glass and the scanlines on it. */
    virtual bool overlayInPicture() const   { return false; }
    /** "// SPECTRUM" in the corner.  Not on the Art monitor: a picture has its own captions there
        (its name is in the header that appears with the mouse). */
    virtual bool showsTitle() const      { return true; }
    juce::String title() const;          // "// SPECTRUM", or as much of it as there is room for
    virtual bool traceCanCoverTitle() const   { return false; }       // then the title gets a plate behind it
    std::function<void (juce::PopupMenu&)> extendMenu;     // owner adds detach / remove ...
    /** Another panel of the same page already says the correlation and the width. */
    void setCorrelationElsewhere (bool b)     { if (b != correlationElsewhere) { correlationElsewhere = b; layoutChanged(); repaint(); } }

protected:
    virtual void paintScreen (juce::Graphics&, juce::Rectangle<float>) = 0;
    virtual void fillMenu (juce::PopupMenu&) {}
    virtual void layoutChanged() {}
    void themeChanged() override   { backdrop = {}; layoutChanged(); repaint(); }

    /** A read-out box next to the mouse.  `lines` are shown on one line when they fit, else one
        per line, the font shrinking if it must; the box always stays whole inside this display. */
    void drawHint (juce::Graphics&, juce::Rectangle<float> area, const juce::StringArray& lines);
    void drawHint (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text)   { drawHint (g, area, juce::StringArray (text)); }
    /** The usable glass for this size and theme (what paintScreen gets), known before the first paint. */
    juce::Rectangle<float> glass() const;
    /** Size of the small text inside this display: a step smaller in a small window. */
    float smallText() const   { return getWidth() >= 230 && getHeight() >= 130 ? 10.5f : 9.5f; }
    /** A small window (a strip along the edge of the screen): the drawing takes all of it, and what is
        written around it at larger sizes is told by the mouse instead. */
    bool compact() const      { return getHeight() < 175 || getWidth() < 200; }
    bool correlationElsewhere = false;
    /** Where the title in the corner ends (x). */
    float titleRight() const;
    float frozenTag() const;                 // the width the word FROZEN takes at the end of the title's row (0: not frozen)
    /** What the display says while nothing sounds: the reason, in a few words. */
    juce::String standbyText() const;
    /** No "right-click for options" tooltip on top of a read-out. */
    juce::String getTooltip() override   { return hintVisible ? juce::String() : juce::SettableTooltipClient::getTooltip(); }
    bool hintVisible = false;
    void addToggle (juce::PopupMenu&, const juce::String& name, const juce::Identifier& key);
    void addChoice (juce::PopupMenu&, const juce::String& name, const juce::Identifier& key, const juce::StringArray& labels, const juce::Array<juce::var>& values);

    VisualhzrProcessor& proc;
    VisualAnalyzer& an;
    Settings& settings;
    juce::Rectangle<float> inner;
    std::optional<juce::Point<float>> mousePos;
    bool hovering = false;
    juce::Image backdrop, overlay;      // static bezel / glass, rendered once per size + theme
    float backdropScale = 1.0f;

private:
    void rebuildBackdrop();
    // standby mascot: where it was, and the dissolve into the waveform when sound comes back
    juce::AffineTransform mascotPose;
    bool wasStandby = false, hadMascot = false;
    double dissolveStartMs = -1.0;
    Rest rest;
};

std::unique_ptr<Display> createDisplay (ViewType, VisualhzrProcessor&);

//==============================================================================
class ScopeDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::scope; }
    bool traceCanCoverTitle() const override   { return true; }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
private:
    float gain = 1.0f;
};

class XYDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::xy; }
    void frame() override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
    void layoutChanged() override   { phosphor = {}; }
private:
    /** The circle: centre, radius, and the area it was fitted into (the afterglow picture covers it). */
    struct Geometry { juce::Rectangle<float> plot; juce::Point<float> c; float radius; };
    Geometry geometry() const;
    juce::Image phosphor;
    float gain = 1.0f, pixelScale = 1.0f;
    uint64_t lastFrame = 0;
};

class SpectrumDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::spectrum; }
    void frame() override          { an.requestSpectrum(); repaint(); }
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
    void layoutChanged() override   { grid.invalidate(); }
private:
    juce::Path buildCurve (const std::vector<float>&, juce::Rectangle<float>, bool closeForFill) const;
    float xForFreq (float f, juce::Rectangle<float> r) const;
    float freqForX (float x, juce::Rectangle<float> r) const;
    float yForDb (float db, juce::Rectangle<float> r) const;
    suite::draw::DrawingCache grid;
    float gridFloor = 0.0f;
    // hover read-out: stays on the same tone while the mouse is still (no jumping between neighbours)
    double heldBin = -1.0;
    juce::Point<float> heldMouse;
};

class SpectrogramDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::spectrogram; }
    void frame() override;
    juce::int64 getColumns() const noexcept     { return written; }      // so far (for the checks)
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
    void layoutChanged() override   { lut.clear(); recolour = true; }   // keeps the history (theme change, resize)
private:
    void buildLut();
    juce::Rectangle<float> pictureArea() const;     // right of the scale, below the title
    juce::Image image;
    std::vector<uint8_t> history;          // the spectrogram as data (0..255 per pixel): survives theme changes
    int histW = 0, histH = 0;
    bool recolour = false;
    int writeX = 0;
    juce::int64 written = 0;
    float usualMs = 14.0f;                  // from one picture to the next, while the window is seen
    double lastColumnAt = 0.0, owed = 0.0;  // (part of a column that the time since has not filled yet)
    uint64_t lastFrame = 0;
    std::vector<juce::PixelARGB> lut;
};

class LoudnessDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::loudness; }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
private:
    std::vector<LoudnessPoint> points;
    int got = 0;                          // of which there are already
};

class WaveformDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::waveform; }
    bool traceCanCoverTitle() const override   { return true; }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
private:
    std::vector<WavePoint> points;
    int got = 0;                          // of which there are already
};

//==============================================================================
/** Classic analog VU meter: two needles (or one for the sum), 300 ms ballistics. */
class VUDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::vu; }
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
    void layoutChanged() override   { faces = {}; }
private:
    void paintMeter (juce::Graphics&, juce::Rectangle<float>, float vuDbfs, float& needle, bool peakLed, const juce::String& label);
    juce::Image renderFace (juce::Rectangle<float> area, const juce::String& label);
    void drawFace (juce::Graphics&, juce::Rectangle<float> faceAtOrigin, const juce::String& label);
    std::array<juce::Image, 2> faces;     // static meter faces (scale, print), per meter
    std::array<float, 2> needles { 0.0f, 0.0f };
    std::array<float, 2> peakTimer { 0.0f, 0.0f };
    double lastMs = 0.0;
};

/** Stereometer: polar level (where the sound sits, how wide), correlation, balance. */
class StereometerDisplay : public Display
{
public:
    using Display::Display;
    ViewType type() const override { return ViewType::stereometer; }
    void frame() override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
private:
    static constexpr int bins = 90;               // 2 degrees each, -90..+90
    std::array<float, bins> energy {};            // smoothed polar level per angle
    std::array<float, bins> peak {};              // slower peak envelope
    std::vector<juce::Point<float>> dots;         // recent samples (polar)
    float corrShown = 1.0f, balShown = 0.0f;       // the bars, gliding (the numbers are the measured ones)
    uint64_t lastFrame = 0;
};

/** BPM & Key: tempo and key of what is playing, with their confidence.  The analysis runs on its
    own thread only while this panel exists and is switched on (click ON/OFF, or the menu). */
class TempoKeyDisplay : public Display
{
public:
    explicit TempoKeyDisplay (VisualhzrProcessor& p) : Display (p) {}
    ~TempoKeyDisplay() override   { analyzer.reset(); proc.heardBpm.store (0.0, std::memory_order_relaxed); }
    ViewType type() const override { return ViewType::tempo; }
    bool dimsInStandby() const override   { return false; }
    void frame() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
private:
    bool isOn() const   { return settings.getBool (id::tempoOn); }
    void setOn (bool on);
    /** The tempo to show: what is heard, or the DAW's own figure when what is heard agrees with it. */
    struct Tempo { double bpm = 0.0, alt = 0.0; bool fromHost = false; };
    Tempo tempo() const;
    std::unique_ptr<TempoKeyAnalyzer> analyzer;
    TempoKeyCore::Result shown;
    double host = 0.0;                    // the DAW's tempo, as shown
    juce::Rectangle<float> switchArea;
    double lastPaintMs = 0.0;
};

/** The theme's living scene (3D terrain, comic villain, ox and donkey...), reacting to the music. */
class ArtDisplay : public Display
{
public:
    void leave() override;
    /** Scenes that wait for their next window keep their place in the picture; the graphics card is given back after some minutes. */
    static void rest (VisualhzrProcessor&);
    using Display::Display;
    ~ArtDisplay() override;
    ViewType type() const override { return ViewType::art; }
    bool dimsInStandby() const override   { return false; }
    bool showsTitle() const override      { return false; }
    bool coversGlass() const override     { return pictureReady(); }
    bool overlayInPicture() const override   { return ! suite::draw::paintedByCard (*this); }
    void frame() override;
protected:
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) override;
    void fillMenu (juce::PopupMenu&) override;
    void layoutChanged() override;
private:
    /** Boi Burro in a group of floating windows: the animals go and visit the others. */
    struct Visit { std::function<void (suite::scene::State&)> first; std::function<void()> then; };
    std::optional<Visit> nextVisit();
    void endRoam();
    // the scene is drawn on a thread of its own (the meters never wait for it): every frame posts what to draw,
    // and shows the latest finished picture
    std::unique_ptr<suite::scene::Stage> stage;
    bool gone = false;           // (it has been left to another window)
    double lastPostMs = 0.0;
    juce::Rectangle<float> pictureArea;         // where the pictures go: the glass, out to whole pixels
    bool roaming = false;        // this window is home to the animals that visit the others of its group
    suite::scene::Stage::Job makeJob();
    bool pictureReady() const;                  // there is a finished picture of this theme's scene

    // performance guard: what a picture really costs is measured; on a slow machine (or in a huge
    // window) it is drawn with fewer pixels until it keeps up with the screen
    std::array<float, 31> recentMs {};   // the last paint costs (a median ignores one-off spikes)
    int recentCount = 0, warmup = 0;
    float costMs = 0.0f, fixedMs = 0.0f;         // the median of the recent paint costs
    bool byCardNow = false;      // the picture is the graphics card's: it chooses its own detail
    int quality = 0;             // 0 full resolution, 1 = 3/4, 2 = 1/2, 3 = 1/2 at half the frame rate
    int calmFrames = 0;          // frames in which full quality would fit (to step the quality back up)
    // a lowered quality is tried one step better now and then (a spike - another app busy for a second -
    // must not leave it lowered for the rest of the session); each failed try waits twice as long
    double lastQualityChangeMs = 0.0, probeEveryMs = 20000.0;
    bool probing = false;
    void adapt (float ms, float fixed);

    // the scene's world drawn by the graphics card, where Art3D says so
    std::shared_ptr<suite::gpu::SceneRenderer> card;
    std::unique_ptr<Art3D::Starting> cardStarting;      // until it has drawn its first pictures
    juce::String cardWanted;     // the card asked for (empty: automatic)
    int cardKind = 0;
    void paintCardStatus (juce::Graphics&, juce::Rectangle<float>);
    /** What a window that goes leaves to the next one, so that the scene goes on in it: detached, put back, on another page. */
    struct Handed
    {
        std::unique_ptr<suite::scene::Stage> stage;
        std::shared_ptr<suite::gpu::SceneRenderer> card;
        std::unique_ptr<Art3D::Starting> cardStarting;
        juce::String cardWanted;
        int cardKind = 0;
        juce::Point<int> size;       // of the window that has gone: of two, each finds its own again
        double since = 0.0;
    };
};

} // namespace visualhzr
