#include "RecordControl.h"

namespace visualhzr
{
using suite::Role;

static juce::String clock (double seconds)
{
    const auto s = (int) seconds;
    return juce::String::formatted ("%02d:%02d", s / 60, s % 60);
}

RecordControl::RecordControl (VisualhzrProcessor& p) : proc (p)
{
    startTimerHz (5);
}

RecordControl::~RecordControl() = default;

bool RecordControl::myClip() const
{
    const auto& r = proc.recorder;
    return ! r.isRecording() && r.lastClipOwner == this && r.lastClip.existsAsFile();
}

void RecordControl::setAutoHide (bool b)
{
    autoHide = b;
    setRevealed (! b);
    reveal = revealed ? 1.0f : 0.0f;
    repaint();
}

void RecordControl::setRevealed (bool b)
{
    if (b == revealed) return;
    revealed = b;
    lastTick = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (60);                      // a short fade, then back to 5 Hz
    if (! b) hoverZone = 0;
}

void RecordControl::trackMouse (std::optional<juce::Point<int>> mouseInParent)
{
    if (! autoHide) return;
    bool r = false;
    if (mouseInParent.has_value())
    {
        const auto local = *mouseInParent - getPosition();
        const auto button = recArea().toNearestInt().expanded (16);
        // appears in the button's corner; once open it stays while the mouse is on it (chip included)
        r = button.contains (local) || (revealed && getLocalBounds().expanded (6).contains (local));
    }
    setRevealed (r);
}

void RecordControl::mouseExit (const juce::MouseEvent&)
{
    hoverZone = 0;
    repaint();
}

int RecordControl::getPreferredWidth() const
{
    if (proc.recorder.isRecording()) return 96;
    if (myClip()) return 210;
    return 24;
}

juce::Rectangle<float> RecordControl::recArea() const    { return getLocalBounds().toFloat().removeFromRight (24.0f).reduced (2.0f); }
juce::Rectangle<float> RecordControl::closeArea() const  { return myClip() ? getLocalBounds().toFloat().withTrimmedRight (26.0f).removeFromLeft (18.0f) : juce::Rectangle<float>(); }
juce::Rectangle<float> RecordControl::chipArea() const
{
    if (! myClip()) return {};
    return getLocalBounds().toFloat().withTrimmedRight (28.0f).withTrimmedLeft (20.0f).reduced (0.0f, 1.0f);
}

int RecordControl::zoneAt (juce::Point<float> p) const
{
    if (recArea().contains (p)) return 1;
    if (chipArea().contains (p)) return 2;
    if (closeArea().contains (p)) return 3;
    return 0;
}

bool RecordControl::hitTest (int x, int y)
{
    if (! revealed) return false;           // hidden: clicks go to the monitor underneath
    return zoneAt ({ (float) x, (float) y }) != 0;
}

void RecordControl::timerCallback()
{
    const auto w = getPreferredWidth();
    if (w != lastWidth)
    {
        lastWidth = w;
        if (onSizeChanged) onSizeChanged();
    }

    const auto target = revealed ? 1.0f : 0.0f;
    if (! juce::exactlyEqual (reveal, target))
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto step = (float) ((now - lastTick) / 140.0);     // ~140 ms fade
        lastTick = now;
        reveal = revealed ? juce::jmin (1.0f, reveal + step) : juce::jmax (0.0f, reveal - step);
        repaint();
        if (juce::exactlyEqual (reveal, target)) startTimerHz (5);
        return;
    }
    if (proc.recorder.isRecording() || myClip()) repaint();
}

namespace recstyle
{
    // neutral off-white: reads on every theme and never fights the theme's colours
    const juce::Colour face   (0xffd7d9d4);
    const juce::Colour faceHi (0xffeef0eb);
    const juce::Colour ink    (0xff1d1f21);
    const juce::Colour inkDim (0xff5b5f62);
    const juce::Colour shade  (0x55000000);
}

void RecordControl::paint (juce::Graphics& g)
{
    if (reveal < 1.0f) paintHiddenMarker (g, 1.0f - reveal);
    if (reveal <= 0.0f) return;

    if (reveal < 1.0f)
    {
        g.beginTransparencyLayer (reveal);
        paintControl (g);
        g.endTransparencyLayer();
    }
    else
    {
        paintControl (g);
    }
}

void RecordControl::paintHiddenMarker (juce::Graphics& g, float alpha)
{
    using namespace recstyle;
    const auto c = recArea().getCentre();
    if (proc.recorder.isRecording())
    {
        const auto pulse = 0.55f + 0.45f * std::sin (suite::draw::animClock (juce::Time::getMillisecondCounterHiRes() / 1000.0) * 6.0f);
        auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre (c);
        g.setColour (shade.withMultipliedAlpha (alpha));
        g.fillEllipse (dot.expanded (1.5f));
        g.setColour (face.withAlpha (alpha * pulse));
        g.fillEllipse (dot);
    }
    else if (myClip())
    {
        auto sq = juce::Rectangle<float> (7.0f, 7.0f).withCentre (c);
        g.setColour (shade.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (sq.expanded (1.5f), 2.0f);
        g.setColour (face.withAlpha (alpha));
        g.fillRoundedRectangle (sq, 1.5f);
    }
}

void RecordControl::paintControl (juce::Graphics& g)
{
    using namespace recstyle;
    const auto& t = theme();
    const auto& rec = proc.recorder;
    const bool recording = rec.isRecording();

    // REC / STOP button: opaque off-white disc, dark symbol
    auto b = recArea();
    if (quiet && ! recording && ! myClip() && hoverZone == 0)
    {
        g.setColour (t[Role::labelDim]);
        g.drawEllipse (b.reduced (2.5f), 1.5f);
        g.fillEllipse (b.reduced (b.getWidth() * 0.34f));
        return;
    }
    g.setColour (shade);
    g.fillEllipse (b.expanded (1.0f).translated (0.0f, 0.8f));
    g.setColour (hoverZone == 1 ? faceHi : face);
    g.fillEllipse (b);
    g.setColour (ink.withAlpha (0.55f));
    g.drawEllipse (b.reduced (0.6f), 1.0f);
    if (recording)
    {
        g.setColour (ink);
        g.fillRoundedRectangle (b.reduced (b.getWidth() * 0.31f), 1.2f);   // stop square

        auto txt = getLocalBounds().toFloat().withTrimmedRight (28.0f).reduced (0.0f, 3.0f);
        g.setColour (shade);
        g.fillRoundedRectangle (txt.translated (0.0f, 0.8f), 3.0f);
        g.setColour (face);
        g.fillRoundedRectangle (txt, 3.0f);
        const auto pulse = 0.45f + 0.55f * std::sin (suite::draw::animClock (juce::Time::getMillisecondCounterHiRes() / 1000.0) * 8.0f);
        g.setColour (ink.withAlpha (pulse));
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ txt.getX() + 9.0f, txt.getCentreY() }));
        g.setFont (suite::mono (11.0f, true));
        g.setColour (ink);
        g.drawText ("REC " + clock (rec.getSeconds()), txt.withTrimmedLeft (16.0f), juce::Justification::centredLeft, false);
    }
    else
    {
        g.setColour (hoverZone == 1 ? ink : ink.withAlpha (0.85f));
        g.fillEllipse (b.reduced (b.getWidth() * 0.30f));                  // record dot
    }

    // the clip: draggable chip
    if (myClip())
    {
        auto chip = chipArea();
        g.setColour (shade);
        g.fillRoundedRectangle (chip.translated (0.0f, 0.8f), 3.0f);
        g.setColour (hoverZone == 2 ? faceHi : face);
        g.fillRoundedRectangle (chip, 3.0f);
        g.setColour (t[Role::accent]);
        g.fillRect (chip.getX() + 1.0f, chip.getY() + 3.0f, 2.0f, chip.getHeight() - 6.0f);   // a hint of the theme

        // grip + mini waveform glyph
        auto c = chip.reduced (6.0f, 0.0f);
        auto glyph = c.removeFromLeft (16.0f).reduced (0.0f, 5.0f);
        g.setColour (inkDim);
        for (int i = 0; i < 6; ++i)
        {
            const auto hh = glyph.getHeight() * (0.3f + 0.7f * std::abs (std::sin ((float) i * 1.7f)));
            g.fillRect (glyph.getX() + (float) i * 2.7f, glyph.getCentreY() - hh * 0.5f, 1.6f, hh);
        }
        c.removeFromLeft (6.0f);
        g.setFont (suite::mono (10.5f, true));
        g.setColour (ink);
        g.drawText ("CLIP " + clock (rec.lastClipSeconds) + "  drag to DAW", c, juce::Justification::centredLeft, true);

        auto x = closeArea();
        g.setColour (shade);
        g.fillEllipse (x.reduced (1.0f).translated (0.0f, 0.8f));
        g.setColour (hoverZone == 3 ? faceHi : face);
        g.fillEllipse (x.reduced (1.0f));
        suite::drawIcon (g, suite::Icon::close, x.reduced (5.0f), hoverZone == 3 ? ink : inkDim, 1.3f);
    }
}

void RecordControl::mouseMove (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    if (z != hoverZone) { hoverZone = z; repaint(); }
    setMouseCursor (z == 2 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::PointingHandCursor);
    setTooltip (z == 1 ? (proc.recorder.isRecording() ? "Stop recording" : "Record what Visualhzr is hearing (" + VisualhzrProcessor::sourceName (proc.getSource()) + ") to a WAV clip")
              : z == 2 ? "Drag this clip onto a track in your DAW. Click for more options."
              : z == 3 ? "Hide this clip (the file stays in the recordings folder)" : juce::String());
}

void RecordControl::mouseDown (const juce::MouseEvent& e)
{
    pressZone = zoneAt (e.position);
    dragStarted = false;
}

void RecordControl::mouseDrag (const juce::MouseEvent& e)
{
    if (pressZone != 2 || dragStarted || e.getDistanceFromDragStart() < 5) return;
    dragStarted = true;
    const auto file = proc.recorder.lastClip;
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void RecordControl::mouseUp (const juce::MouseEvent& e)
{
    if (dragStarted || ! e.mouseWasClicked()) return;
    switch (pressZone)
    {
        case 1:  proc.toggleRecording (this); break;
        case 2:  showClipMenu(); break;
        case 3:  proc.recorder.lastClipOwner = nullptr; repaint(); if (onSizeChanged) onSizeChanged(); break;
        default: break;
    }
}

void RecordControl::showClipMenu()
{
    const auto file = proc.recorder.lastClip;
    juce::PopupMenu m;
    m.addSectionHeader (file.getFileName());
    m.addItem ("Drag the chip onto a DAW track to import it", false, false, [] {});
    m.addItem ("Show in folder", [file] { file.revealToUser(); });
    m.addItem ("Copy file path", [file] { juce::SystemClipboard::copyTextToClipboard (file.getFullPathName()); });
    m.addItem ("Open recordings folder", [] { ClipRecorder::getFolder().revealToUser(); });
    m.addSeparator();
    m.addItem ("Delete this clip", [this, file]
    {
        file.deleteFile();
        proc.recorder.lastClip = juce::File();
        proc.recorder.lastClipOwner = nullptr;
        repaint();
        if (onSizeChanged) onSizeChanged();
    });
    suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this));
}

} // namespace visualhzr
