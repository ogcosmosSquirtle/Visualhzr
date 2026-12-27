namespace suite
{

void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour c, float stroke)
{
    using juce::Path;
    const auto s = juce::jmin (area.getWidth(), area.getHeight());
    auto r = juce::Rectangle<float> (s, s).withCentre (area.getCentre()).reduced (s * 0.18f);
    const auto x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    auto px = [&] (float fx) { return x + fx * w; };
    auto py = [&] (float fy) { return y + fy * h; };

    Path p;
    bool fill = false;

    switch (icon)
    {
        case Icon::palette:
        {
            p.addEllipse (r);
            const float d = w * 0.16f;
            Path dots;
            dots.addEllipse (px (0.28f) - d * 0.5f, py (0.35f) - d * 0.5f, d, d);
            dots.addEllipse (px (0.50f) - d * 0.5f, py (0.22f) - d * 0.5f, d, d);
            dots.addEllipse (px (0.72f) - d * 0.5f, py (0.35f) - d * 0.5f, d, d);
            dots.addEllipse (px (0.66f) - d * 0.6f, py (0.68f) - d * 0.6f, d * 1.2f, d * 1.2f);
            g.setColour (c);
            g.fillPath (dots);
            break;
        }
        case Icon::gear:
        {
            const auto cx = r.getCentreX(), cy = r.getCentreY();
            const auto ro = w * 0.5f, ri = w * 0.36f;
            for (int i = 0; i < 16; ++i)
            {
                const auto a = juce::MathConstants<float>::twoPi * (float) i / 16.0f;
                const auto rad = (i % 2 == 0) ? ro : ri;
                const auto a2 = a + juce::MathConstants<float>::twoPi / 32.0f * ((i % 2 == 0) ? 1.0f : -1.0f) * 0.0f;
                const auto pt = juce::Point<float> (cx + rad * std::sin (a2), cy - rad * std::cos (a2));
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            p.closeSubPath();
            p.addEllipse (juce::Rectangle<float> (w * 0.32f, w * 0.32f).withCentre ({ cx, cy }));
            break;
        }
        case Icon::popout:
            p.addRoundedRectangle (x, py (0.25f), w * 0.75f, h * 0.75f, 2.0f);
            p.startNewSubPath (px (0.45f), py (0.55f));
            p.lineTo (px (1.0f), py (0.0f));
            p.startNewSubPath (px (0.62f), py (0.0f));
            p.lineTo (px (1.0f), py (0.0f));
            p.lineTo (px (1.0f), py (0.38f));
            break;
        case Icon::freeze:
            p.addRoundedRectangle (px (0.18f), y, w * 0.2f, h, 1.5f);
            p.addRoundedRectangle (px (0.62f), y, w * 0.2f, h, 1.5f);
            fill = true;
            break;
        case Icon::reset:
            p.addCentredArc (r.getCentreX(), r.getCentreY(), w * 0.45f, h * 0.45f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.2f, true);
            p.startNewSubPath (px (0.55f), py (0.02f));
            p.lineTo (px (0.70f), py (0.06f));
            p.lineTo (px (0.58f), py (0.24f));
            break;
        case Icon::split:
            p.addRoundedRectangle (r, 2.0f);
            p.startNewSubPath (r.getCentreX(), y);
            p.lineTo (r.getCentreX(), r.getBottom());
            break;
        case Icon::help:
            p.addEllipse (r);
            p.startNewSubPath (px (0.36f), py (0.38f));
            p.cubicTo (px (0.36f), py (0.15f), px (0.66f), py (0.15f), px (0.66f), py (0.36f));
            p.cubicTo (px (0.66f), py (0.50f), px (0.50f), py (0.50f), px (0.50f), py (0.64f));
            p.addEllipse (px (0.50f) - 1.0f, py (0.78f) - 1.0f, 2.0f, 2.0f);
            break;
        case Icon::close:
            p.startNewSubPath (px (0.15f), py (0.15f)); p.lineTo (px (0.85f), py (0.85f));
            p.startNewSubPath (px (0.85f), py (0.15f)); p.lineTo (px (0.15f), py (0.85f));
            break;
        case Icon::minimise:
            p.startNewSubPath (px (0.14f), py (0.66f)); p.lineTo (px (0.86f), py (0.66f));
            break;
        case Icon::save:
            p.addRoundedRectangle (r, 2.0f);
            p.addRectangle (px (0.25f), y, w * 0.5f, h * 0.3f);
            p.addRectangle (px (0.22f), py (0.55f), w * 0.56f, h * 0.45f);
            break;
        case Icon::importFile:
        case Icon::exportFile:
        {
            const bool in = icon == Icon::importFile;
            p.startNewSubPath (x, py (0.65f)); p.lineTo (x, r.getBottom()); p.lineTo (r.getRight(), r.getBottom()); p.lineTo (r.getRight(), py (0.65f));
            p.startNewSubPath (r.getCentreX(), y); p.lineTo (r.getCentreX(), py (0.7f));
            const auto tipY = in ? py (0.7f) : y;
            const auto dir  = in ? -1.0f : 1.0f;
            p.startNewSubPath (px (0.3f), tipY + dir * h * 0.2f); p.lineTo (r.getCentreX(), tipY); p.lineTo (px (0.7f), tipY + dir * h * 0.2f);
            break;
        }
        case Icon::trash:
            p.startNewSubPath (x, py (0.18f)); p.lineTo (r.getRight(), py (0.18f));
            p.startNewSubPath (px (0.35f), py (0.18f)); p.lineTo (px (0.38f), y); p.lineTo (px (0.62f), y); p.lineTo (px (0.65f), py (0.18f));
            p.startNewSubPath (px (0.12f), py (0.18f)); p.lineTo (px (0.2f), r.getBottom()); p.lineTo (px (0.8f), r.getBottom()); p.lineTo (px (0.88f), py (0.18f));
            break;
        case Icon::wand:
            p.startNewSubPath (x, r.getBottom()); p.lineTo (px (0.7f), py (0.3f));
            p.startNewSubPath (px (0.78f), y); p.lineTo (px (0.78f), py (0.22f));
            p.startNewSubPath (px (0.67f), py (0.11f)); p.lineTo (px (0.89f), py (0.11f));
            p.startNewSubPath (px (0.3f), py (0.05f)); p.lineTo (px (0.3f), py (0.2f));
            p.startNewSubPath (px (0.92f), py (0.55f)); p.lineTo (px (0.92f), py (0.7f));
            break;
        case Icon::pin:
            p.addEllipse (px (0.25f), y, w * 0.5f, h * 0.5f);
            p.startNewSubPath (r.getCentreX(), py (0.5f)); p.lineTo (r.getCentreX(), r.getBottom());
            break;
        case Icon::speaker:
            p.startNewSubPath (x, py (0.35f)); p.lineTo (px (0.25f), py (0.35f)); p.lineTo (px (0.5f), py (0.1f));
            p.lineTo (px (0.5f), py (0.9f)); p.lineTo (px (0.25f), py (0.65f)); p.lineTo (x, py (0.65f)); p.closeSubPath();
            p.addCentredArc (px (0.5f), py (0.5f), w * 0.25f, h * 0.25f, 0.0f, 0.6f, 2.55f, true);
            p.addCentredArc (px (0.5f), py (0.5f), w * 0.45f, h * 0.45f, 0.0f, 0.6f, 2.55f, true);
            break;
        case Icon::mic:
            p.addRoundedRectangle (px (0.33f), y, w * 0.34f, h * 0.58f, w * 0.17f);
            p.addCentredArc (px (0.5f), py (0.42f), w * 0.3f, h * 0.3f, 0.0f, 1.57f, 4.71f, true);
            p.startNewSubPath (px (0.5f), py (0.72f)); p.lineTo (px (0.5f), r.getBottom());
            p.startNewSubPath (px (0.3f), r.getBottom()); p.lineTo (px (0.7f), r.getBottom());
            break;
        case Icon::daw:
            for (int i = 0; i < 3; ++i)
            {
                const auto fx = px (0.18f + 0.32f * (float) i);
                p.startNewSubPath (fx, y); p.lineTo (fx, r.getBottom());
                const auto ky = py (i == 0 ? 0.3f : (i == 1 ? 0.65f : 0.45f));
                p.addRectangle (fx - w * 0.09f, ky - h * 0.06f, w * 0.18f, h * 0.12f);
            }
            break;
        case Icon::layout:
            p.addRoundedRectangle (r, 2.0f);
            p.startNewSubPath (px (0.68f), y); p.lineTo (px (0.68f), r.getBottom());
            p.startNewSubPath (x, py (0.66f)); p.lineTo (px (0.68f), py (0.66f));
            break;
        case Icon::unlink:
            // two chain links pulled apart
            p.addRoundedRectangle (x, py (0.18f), w * 0.42f, h * 0.36f, h * 0.18f);
            p.addRoundedRectangle (px (0.58f), py (0.46f), w * 0.42f, h * 0.36f, h * 0.18f);
            p.startNewSubPath (px (0.48f), py (0.1f)); p.lineTo (px (0.52f), y - 1.0f);
            p.startNewSubPath (px (0.5f), py (0.9f)); p.lineTo (px (0.46f), r.getBottom() + 1.0f);
            break;
        case Icon::windows:
            // a screen with three little windows lined up along its top edge
            p.addRoundedRectangle (r, 2.0f);
            for (int i = 0; i < 3; ++i)
                p.addRectangle (px (0.1f + 0.28f * (float) i), py (0.12f), w * 0.24f, h * 0.24f);
            break;
        case Icon::menu:
            for (float fy : { 0.2f, 0.5f, 0.8f }) { p.startNewSubPath (x, py (fy)); p.lineTo (r.getRight(), py (fy)); }
            break;
        case Icon::undo:
        case Icon::redo:
        {
            // an arrow that turns back
            p.startNewSubPath (px (0.30f), py (0.10f)); p.lineTo (px (0.04f), py (0.36f)); p.lineTo (px (0.30f), py (0.62f));
            p.startNewSubPath (px (0.06f), py (0.36f)); p.lineTo (px (0.64f), py (0.36f));
            p.cubicTo (px (1.06f), py (0.36f), px (1.06f), py (0.92f), px (0.64f), py (0.92f));
            p.lineTo (px (0.36f), py (0.92f));
            if (icon == Icon::redo) p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, r.getCentreX(), r.getCentreY()));
            break;
        }
        case Icon::back:
            p.startNewSubPath (px (0.66f), py (0.10f)); p.lineTo (px (0.28f), py (0.5f)); p.lineTo (px (0.66f), py (0.90f));
            break;
        case Icon::forward:
            p.startNewSubPath (px (0.34f), py (0.10f)); p.lineTo (px (0.72f), py (0.5f)); p.lineTo (px (0.34f), py (0.90f));
            break;
        case Icon::chevron:
            p.startNewSubPath (px (0.08f), py (0.3f)); p.lineTo (px (0.5f), py (0.72f)); p.lineTo (px (0.92f), py (0.3f));
            break;
        case Icon::plus:
            p.startNewSubPath (r.getCentreX(), y); p.lineTo (r.getCentreX(), r.getBottom());
            p.startNewSubPath (x, r.getCentreY()); p.lineTo (r.getRight(), r.getCentreY());
            break;
        case Icon::target:
            p.addEllipse (r);
            p.addEllipse (r.reduced (w * 0.25f));
            p.startNewSubPath (r.getCentreX(), y - 2.0f); p.lineTo (r.getCentreX(), y + h * 0.2f);
            p.startNewSubPath (r.getCentreX(), r.getBottom() - h * 0.2f); p.lineTo (r.getCentreX(), r.getBottom() + 2.0f);
            break;
    }

    g.setColour (c);
    if (fill) g.fillPath (p);
    else      g.strokePath (p, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
IconButton::IconButton (Icon i, const juce::String& tip, bool isToggle)
    : juce::Button (tip), icon (i)
{
    setTooltip (tip);
    setClickingTogglesState (isToggle);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void IconButton::paintButton (juce::Graphics& g, bool hi, bool down)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();

    if (on || hi)
    {
        g.setColour (warns ? t[Role::bad].withAlpha (0.24f) : (on ? t[Role::accent].withAlpha (hi ? 0.28f : 0.2f) : t[Role::label].withAlpha (0.07f)));
        g.fillRoundedRectangle (r, juce::jmin (6.0f, t.cornerRadius));
    }
    if (on)
    {
        g.setColour (t[Role::accent].withAlpha (0.7f));
        g.drawRoundedRectangle (r, juce::jmin (6.0f, t.cornerRadius), 1.0f);
    }

    auto c = on ? t[Role::accent] : (hi ? (warns ? draw::readable (t[Role::bad], t.bodySeen, 4.5f) : t[Role::label]) : t[Role::labelDim]);
    if (down) c = c.withMultipliedAlpha (0.7f);
    if (! isEnabled()) c = c.withMultipliedAlpha (0.4f);
    drawIcon (g, icon, r.reduced (r.getWidth() * 0.12f), c, 1.5f);
}

//==============================================================================
Segmented::Segmented (juce::StringArray i, juce::StringArray t)
    : items (std::move (i)), tips (std::move (t))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Segmented::setSelected (int index, juce::NotificationType n)
{
    index = juce::jlimit (0, juce::jmax (0, items.size() - 1), index);
    if (index == selected) return;
    selected = index;
    repaint();
    if (n != juce::dontSendNotification && onChange) onChange (selected);
}

float Segmented::fullWidth() const
{
    const auto font = labelFont (fontHeight(), true);
    float total = 0.0f;
    for (auto& s : items) total += textWidth (font, draw::capitals (s)) + 10.0f;
    return total;
}

void Segmented::measure()
{
    ends.clear();
    useShort = false;
    if (items.isEmpty() || shortItems.size() != items.size()) return;

    // each item as wide as its own name plus an equal share of what is left; the abbreviations only when the
    // full names do not fit side by side
    const auto font = labelFont (fontHeight(), true);
    std::vector<float> widths;
    float total = 0.0f;
    for (auto* list : { &items, &shortItems })
    {
        useShort = list == &shortItems;
        widths.clear();
        total = 0.0f;
        for (auto& s : *list)
        {
            widths.push_back (textWidth (font, draw::capitals (s)) + 10.0f);
            total += widths.back();
        }
        if (total <= (float) getWidth()) break;
    }
    const float share = ((float) getWidth() - total) / (float) items.size();        // (negative when even those are too wide)
    float x = 0.0f;
    for (auto w : widths) ends.push_back (x += w + share);
}

juce::Rectangle<float> Segmented::itemBounds (int i) const
{
    auto r = getLocalBounds().toFloat();
    if (items.isEmpty()) return {};

    if (ends.size() == (size_t) items.size())
    {
        const float x0 = i > 0 ? ends[(size_t) i - 1] : 0.0f;
        return { x0, r.getY(), juce::jmax (1.0f, ends[(size_t) i] - x0), r.getHeight() };
    }

    // width proportional to text length so short labels don't waste space
    float total = 0.0f;
    for (auto& s : items) total += (float) s.length() + 3.0f;
    float x = r.getX();
    for (int k = 0; k < i; ++k) x += r.getWidth() * ((float) items[k].length() + 3.0f) / total;
    const auto w = r.getWidth() * ((float) items[i].length() + 3.0f) / total;
    return { x, r.getY(), w, r.getHeight() };
}

int Segmented::indexAt (juce::Point<int> p) const
{
    for (int i = 0; i < items.size(); ++i)
        if (itemBounds (i).contains (p.toFloat())) return i;
    return -1;
}

void Segmented::paint (juce::Graphics& g)
{
    const auto& t = theme();
    const auto fontH = fontHeight();

    // (its ground stays near the body's: half of a white edge on black is a grey that neither dark nor light letters read well on)
    float edge = 0.5f;
    while (edge > 0.15f && draw::contrast (t.bodySeen.overlaidWith (t[Role::chassisEdge].withAlpha (edge)), t.bodySeen) > 1.9f) edge -= 0.05f;
    const auto trough = t.bodySeen.overlaidWith (t[Role::chassisEdge].withAlpha (edge));
    if (! tabStyle)
    {
        g.setColour (t[Role::chassisEdge].withAlpha (edge));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), juce::jmin (6.0f, t.cornerRadius));
    }

    for (int i = 0; i < items.size(); ++i)
    {
        auto r = itemBounds (i);
        const bool sel = i == selected, hov = i == hovered;

        if (tabStyle)
        {
            if (sel)
            {
                g.setColour (capitals ? t[Role::accent].withAlpha (0.14f) : t[Role::label].withAlpha (0.08f));
                g.fillRoundedRectangle (r.reduced (1.0f, 2.0f), juce::jmin (5.0f, t.cornerRadius));
                g.setColour (t[Role::accent]);
                g.fillRoundedRectangle (r.reduced (r.getWidth() * 0.2f, 0).removeFromBottom (2.0f), 1.0f);
            }
            else if (hov)
            {
                g.setColour (t[Role::label].withAlpha (0.06f));
                g.fillRoundedRectangle (r.reduced (1.0f, 2.0f), juce::jmin (5.0f, t.cornerRadius));
            }
        }
        else if (sel)
        {
            // (the quiet kind: the chosen one is a lighter piece, not one more block of the strongest colour)
            g.setColour (capitals ? t[Role::accent] : trough.overlaidWith (t[Role::label].withAlpha (0.16f)));
            g.fillRoundedRectangle (r.reduced (2.0f), juce::jmin (5.0f, t.cornerRadius));
        }

        auto textCol = sel ? (tabStyle || ! capitals ? t[Role::label] : t[Role::accent].contrasting (0.9f))
                           : (hov ? t[Role::label] : t[Role::labelDim]);
        if (! tabStyle && ! sel) textCol = draw::readable (textCol, trough, hov ? 6.0f : 4.8f);
        if (! tabStyle && sel && ! capitals) textCol = draw::readable (textCol, trough.overlaidWith (t[Role::label].withAlpha (0.16f)), 4.8f);
        if (capitals)
            draw::label (g, useShort ? shortItems[i] : items[i], r, textCol, fontH, juce::Justification::centred, sel);
        else
        {
            g.setColour (textCol);
            g.setFont (mono (12.0f, sel));
            g.drawText (items[i], r, juce::Justification::centred, false);
        }

        if (showShortcuts && getHeight() > 26)
            draw::label (g, juce::String (i + 1), r.withTrimmedTop (r.getHeight() * 0.62f), t[Role::labelDim].withAlpha (0.6f), 8.0f, juce::Justification::centred, false);
    }
}

void Segmented::mouseMove (const juce::MouseEvent& e)
{
    const auto h = indexAt (e.getPosition());
    if (h != hovered) { hovered = h; repaint(); }
}

void Segmented::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (auto i = indexAt (e.getPosition()); i >= 0)
        setSelected (i);
}

juce::String Segmented::getTooltip()
{
    const auto i = hovered >= 0 ? hovered : -1;
    if (i >= 0 && i < tips.size()) return tips[i];
    return SettableTooltipClient::getTooltip();
}

//==============================================================================
Divider::Divider (bool isVertical) : vertical (isVertical)
{
    setMouseCursor (vertical ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    setTooltip ("Drag to resize. Double-click to reset.");
    setRepaintsOnMouseActivity (false);
}

void Divider::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();
    const auto c = r.getCentre();
    const bool active = hover || dragging;

    if (active)
    {
        g.setColour (t[Role::accent].withAlpha (dragging ? 0.9f : 0.6f));
        if (vertical) g.fillRoundedRectangle (juce::Rectangle<float> (2.0f, r.getHeight() - 8.0f).withCentre (c), 1.0f);
        else          g.fillRoundedRectangle (juce::Rectangle<float> (r.getWidth() - 8.0f, 2.0f).withCentre (c), 1.0f);
    }

    // grip: three dots in the middle, always faintly visible so it can be discovered
    g.setColour (active ? t[Role::accent] : t[Role::labelDim].withAlpha (0.45f));
    for (int i = -1; i <= 1; ++i)
    {
        const auto o = (float) i * 6.0f;
        const auto p = vertical ? juce::Point<float> (c.x, c.y + o) : juce::Point<float> (c.x + o, c.y);
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (p));
    }
}

void Divider::mouseDrag (const juce::MouseEvent& e)
{
    if (onMove == nullptr || getParentComponent() == nullptr) return;
    const auto p = getParentComponent()->getLocalPoint (this, e.position);
    onMove (vertical ? p.x : p.y);
}

} // namespace suite
