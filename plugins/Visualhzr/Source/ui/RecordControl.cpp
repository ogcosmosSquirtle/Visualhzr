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

bool RecordControl::isShowingSomething() const
{
    return showIdle || proc.recorder.isRecording() || myClip();
}

void RecordControl::setShowIdle (bool b)
{
    if (b == showIdle) return;
    showIdle = b;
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
    if (! isShowingSomething()) return false;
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
    if (proc.recorder.isRecording() || myClip()) repaint();
}

void RecordControl::paint (juce::Graphics& g)
{
    if (! isShowingSomething()) return;

    const auto& t = theme();
    const auto& rec = proc.recorder;
    const bool recording = rec.isRecording();
    const auto red = juce::Colour (0xffff2a3a);

    // REC / STOP button
    auto b = recArea();
    g.setColour (t[Role::screen].withAlpha (0.85f));
    g.fillEllipse (b);
    g.setColour (hoverZone == 1 ? red : red.withAlpha (0.7f));
    g.drawEllipse (b.reduced (0.5f), 1.2f);
    if (recording)
    {
        const auto pulse = 0.6f + 0.4f * std::sin ((float) juce::Time::getMillisecondCounter() * 0.008f);
        g.setColour (red.withAlpha (pulse));
        g.fillRoundedRectangle (b.reduced (b.getWidth() * 0.3f), 1.5f);   // stop square

        auto txt = getLocalBounds().toFloat().withTrimmedRight (28.0f);
        g.setColour (t[Role::screen].withAlpha (0.85f));
        g.fillRoundedRectangle (txt.reduced (0.0f, 3.0f), 3.0f);
        g.setColour (red);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ txt.getX() + 9.0f, txt.getCentreY() }));
        g.setFont (suite::mono (11.0f, true));
        g.setColour (t[Role::screenText]);
        g.drawText ("REC " + clock (rec.getSeconds()), txt.withTrimmedLeft (16.0f), juce::Justification::centredLeft, false);
    }
    else
    {
        g.setColour (red.withAlpha (hoverZone == 1 ? 1.0f : 0.85f));
        g.fillEllipse (b.reduced (b.getWidth() * 0.28f));
    }

    // the clip: draggable chip
    if (myClip())
    {
        auto chip = chipArea();
        g.setColour (hoverZone == 2 ? t[Role::accent].withAlpha (0.35f) : t[Role::screen].withAlpha (0.9f));
        g.fillRoundedRectangle (chip, 3.0f);
        g.setColour (t[Role::accent]);
        g.drawRoundedRectangle (chip.reduced (0.5f), 3.0f, 1.0f);

        // grip + mini waveform glyph
        auto c = chip.reduced (6.0f, 0.0f);
        auto glyph = c.removeFromLeft (16.0f).reduced (0.0f, 5.0f);
        g.setColour (t[Role::beam]);
        for (int i = 0; i < 6; ++i)
        {
            const auto hh = glyph.getHeight() * (0.3f + 0.7f * std::abs (std::sin ((float) i * 1.7f)));
            g.fillRect (glyph.getX() + (float) i * 2.7f, glyph.getCentreY() - hh * 0.5f, 1.6f, hh);
        }
        c.removeFromLeft (6.0f);
        g.setFont (suite::mono (10.5f, true));
        g.setColour (t[Role::screenText]);
        g.drawText ("CLIP " + clock (rec.lastClipSeconds) + "  drag to DAW", c, juce::Justification::centredLeft, true);

        auto x = closeArea();
        suite::drawIcon (g, suite::Icon::close, x.reduced (4.0f), hoverZone == 3 ? t[Role::label] : t[Role::labelDim], 1.3f);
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
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

} // namespace visualhzr
