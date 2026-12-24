namespace suite
{

SuiteLookAndFeel::SuiteLookAndFeel()
{
    applyTheme (theme());
}

void SuiteLookAndFeel::applyTheme (const Theme& t)
{
    using namespace juce;
    const auto chassis = t[Role::chassis];
    const auto panel   = t.isLightChassis() ? chassis.brighter (0.05f) : chassis.brighter (0.08f);
    const auto edge    = t[Role::chassisEdge];
    const auto text    = t[Role::label];
    const auto accent  = t[Role::accent];

    setColour (ResizableWindow::backgroundColourId, chassis);
    setColour (DocumentWindow::backgroundColourId, chassis);

    setColour (TextButton::buttonColourId, panel);
    setColour (TextButton::buttonOnColourId, accent);
    setColour (TextButton::textColourOffId, text);
    setColour (TextButton::textColourOnId, accent.contrasting (0.9f));

    setColour (ToggleButton::textColourId, text);
    setColour (ToggleButton::tickColourId, accent);
    setColour (ToggleButton::tickDisabledColourId, t[Role::labelDim]);

    setColour (ComboBox::backgroundColourId, panel);
    setColour (ComboBox::outlineColourId, edge);
    setColour (ComboBox::textColourId, text);
    setColour (ComboBox::arrowColourId, t[Role::labelDim]);

    setColour (PopupMenu::backgroundColourId, panel);
    setColour (PopupMenu::textColourId, text);
    setColour (PopupMenu::headerTextColourId, t[Role::labelDim]);
    setColour (PopupMenu::highlightedBackgroundColourId, accent);
    setColour (PopupMenu::highlightedTextColourId, accent.contrasting (0.9f));

    setColour (Label::textColourId, text);
    setColour (Slider::thumbColourId, accent);
    setColour (Slider::trackColourId, accent);
    setColour (Slider::backgroundColourId, edge);
    setColour (Slider::textBoxTextColourId, text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);

    setColour (TextEditor::backgroundColourId, panel);
    setColour (TextEditor::textColourId, text);
    setColour (TextEditor::outlineColourId, edge);
    setColour (TextEditor::focusedOutlineColourId, accent);
    setColour (TextEditor::highlightColourId, accent.withAlpha (0.35f));
    setColour (CaretComponent::caretColourId, accent);

    setColour (ScrollBar::thumbColourId, edge);
    setColour (TooltipWindow::backgroundColourId, t[Role::screen]);
    setColour (TooltipWindow::textColourId, t[Role::screenText]);
    setColour (TooltipWindow::outlineColourId, edge);

    setColour (AlertWindow::backgroundColourId, chassis);
    setColour (AlertWindow::textColourId, text);
    setColour (AlertWindow::outlineColourId, edge);

    setColour (ColourSelector::backgroundColourId, chassis);
    setColour (ColourSelector::labelTextColourId, text);

    getCurrentColourScheme().setUIColour (ColourScheme::widgetBackground, panel);
    getCurrentColourScheme().setUIColour (ColourScheme::windowBackground, chassis);
    getCurrentColourScheme().setUIColour (ColourScheme::outline, edge);
    getCurrentColourScheme().setUIColour (ColourScheme::defaultText, text);
    getCurrentColourScheme().setUIColour (ColourScheme::highlightedFill, accent);
    getCurrentColourScheme().setUIColour (ColourScheme::menuBackground, panel);
    getCurrentColourScheme().setUIColour (ColourScheme::menuText, text);
}

juce::Typeface::Ptr SuiteLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()
        || f.getTypefaceName() == juce::Font::getDefaultMonospacedFontName())
        return f.isBold() ? fonts->bold : fonts->regular;

    return LookAndFeel_V4::getTypefaceForFont (f);
}

juce::Font SuiteLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return labelFont (juce::jmin (12.0f, (float) h * 0.45f));
}

void SuiteLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool hi, bool down)
{
    const auto& t = theme();
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto fill = b.getToggleState() ? t[Role::accent] : bg;
    if (down) fill = fill.darker (0.12f);
    else if (hi) fill = fill.brighter (0.06f).interpolatedWith (t[Role::accent], 0.08f);

    g.setColour (fill);
    g.fillRoundedRectangle (r, juce::jmin (t.cornerRadius, r.getHeight() * 0.5f));
    g.setColour (hi ? t[Role::accent].withAlpha (0.8f) : t[Role::chassisEdge]);
    g.drawRoundedRectangle (r, juce::jmin (t.cornerRadius, r.getHeight() * 0.5f), 1.0f);
}

void SuiteLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool hi, bool)
{
    // pill switch + label
    const auto& t = theme();
    auto r = b.getLocalBounds().toFloat();
    auto sw = r.removeFromLeft (30.0f).withSizeKeepingCentre (26.0f, 14.0f);
    const bool on = b.getToggleState();

    g.setColour (on ? t[Role::accent] : t[Role::chassisEdge]);
    g.fillRoundedRectangle (sw, 7.0f);
    if (hi) { g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (sw, 7.0f); }

    auto knob = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ on ? sw.getRight() - 7.0f : sw.getX() + 7.0f, sw.getCentreY() });
    g.setColour (on ? t[Role::accent].contrasting (0.9f) : t[Role::chassis]);
    g.fillEllipse (knob);

    r.removeFromLeft (4.0f);
    g.setColour (b.isEnabled() ? t[Role::label] : t[Role::labelDim]);
    g.setFont (mono (12.0f));
    g.drawText (b.getButtonText(), r, juce::Justification::centredLeft, true);
}

void SuiteLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto& t = theme();
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, juce::jmin (t.cornerRadius, 6.0f));
    g.setColour (box.hasKeyboardFocus (true) ? t[Role::accent] : t[Role::chassisEdge]);
    g.drawRoundedRectangle (r, juce::jmin (t.cornerRadius, 6.0f), 1.0f);

    juce::Path arrow;
    const auto cx = (float) w - 12.0f, cy = (float) h * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (t[Role::labelDim]);
    g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font SuiteLookAndFeel::getComboBoxFont (juce::ComboBox&)   { return mono (12.0f); }
juce::Font SuiteLookAndFeel::getPopupMenuFont()                  { return mono (13.0f); }

void SuiteLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    const auto& t = theme();
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (t[Role::chassisEdge]);
    g.drawRect (0, 0, w, h, 1);
}

void SuiteLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                         juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
        return;
    }

    const auto& t = theme();
    auto track = juce::Rectangle<float> ((float) x, (float) y + (float) h * 0.5f - 2.0f, (float) w, 4.0f);
    g.setColour (t[Role::chassisEdge]);
    g.fillRoundedRectangle (track, 2.0f);
    const auto active = s.isEnabled() ? t[Role::accent] : t[Role::labelDim].withAlpha (0.6f);      // switched off: grey, still readable
    g.setColour (active);
    g.fillRoundedRectangle (track.withRight (pos), 2.0f);

    auto thumb = juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ pos, track.getCentreY() });
    g.setColour (t[Role::chassis].brighter (0.2f));
    g.fillEllipse (thumb);
    g.setColour (active.withAlpha (1.0f));
    g.drawEllipse (thumb.reduced (0.5f), 2.0f);
}

juce::Rectangle<int> SuiteLookAndFeel::getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    juce::AttributedString s;
    s.append (tip, mono (12.0f));
    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths (s, 280.0f);
    const auto w = (int) tl.getWidth() + 18, h = (int) tl.getHeight() + 12;
    return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 18,
                                 pos.y > parent.getCentreY() ? pos.y - (h + 8) : pos.y + 14, w, h)
             .constrainedWithin (parent);
}

void SuiteLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto& t = theme();
    auto r = juce::Rectangle<float> ((float) w, (float) h);
    g.setColour (t[Role::screen]);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (t[Role::accent].withAlpha (0.7f));
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);

    juce::AttributedString s;
    s.setJustification (juce::Justification::centredLeft);
    s.append (text, mono (12.0f), t[Role::screenText]);
    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths (s, 280.0f);
    tl.draw (g, r.reduced (9.0f, 6.0f));
}

void SuiteLookAndFeel::drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    const auto& t = theme();
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillPath (path, juce::AffineTransform::translation (0.0f, 3.0f));
    g.setColour (t[Role::chassis]);
    g.fillPath (path);
    g.setColour (t[Role::chassisEdge]);
    g.strokePath (path, juce::PathStrokeType (1.0f));
}

} // namespace suite
