#include "Workspace.h"

namespace visualhzr
{
using suite::Role;

//==============================================================================
//  MODEL
//==============================================================================
static const char* blockName (int kind)
{
    static const char* names[] = { "Momentary", "Short-term", "Integrated", "True peak", "Dynamics (PLR)", "Correlation" };
    return names[juce::jlimit (0, 5, kind)];
}

juce::String PanelSpec::name() const
{
    switch (kind)
    {
        case PanelKind::display: return viewNames()[juce::jlimit (0, (int) ViewType::count - 1, type)];
        case PanelKind::levels:  return "Levels";
        case PanelKind::block:   return blockName (type);
    }
    return {};
}

juce::var PanelSpec::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("k", (int) kind);
    o->setProperty ("t", type);
    o->setProperty ("x", rel.getX());
    o->setProperty ("y", rel.getY());
    o->setProperty ("w", rel.getWidth());
    o->setProperty ("h", rel.getHeight());
    if (homePage >= 0) o->setProperty ("home", homePage);
    return juce::var (o);
}

PanelSpec PanelSpec::fromVar (const juce::var& v)
{
    PanelSpec s;
    s.kind = (PanelKind) juce::jlimit (0, 2, (int) v.getProperty ("k", 0));
    s.type = juce::jlimit (0, s.kind == PanelKind::display ? (int) ViewType::count - 1 : 5, (int) v.getProperty ("t", 0));
    s.rel = { juce::jlimit (0.0f, 0.95f, (float) v.getProperty ("x", 0.1)), juce::jlimit (0.0f, 0.95f, (float) v.getProperty ("y", 0.1)),
              juce::jlimit (0.03f, 1.0f, (float) v.getProperty ("w", 0.4)),  juce::jlimit (0.03f, 1.0f, (float) v.getProperty ("h", 0.4)) };
    s.homePage = (int) v.getProperty ("home", -1);
    return s;
}

namespace pages
{
    static PanelSpec disp (ViewType v, float x, float y, float w, float h)  { return { PanelKind::display, (int) v, { x, y, w, h } }; }
    static PanelSpec lev (float x, float y, float w, float h)               { return { PanelKind::levels, 0, { x, y, w, h } }; }
    static PanelSpec blk (int k, float x, float y, float w, float h)        { return { PanelKind::block, k, { x, y, w, h } }; }

    static void blockRow (Page& p, std::initializer_list<int> kinds, float y, float h, float x0 = 0.0f, float x1 = 1.0f)
    {
        const auto n = (float) kinds.size();
        int i = 0;
        for (auto k : kinds)
            p.panels.push_back (blk (k, x0 + (x1 - x0) * (float) i++ / n, y, (x1 - x0) / n, h));
    }

    Page defaultPage (int index)
    {
        Page p;
        switch (index)
        {
            case 0:
                p.name = "Overview";
                p.panels = { disp (ViewType::spectrum, 0.0f, 0.0f, 0.87f, 0.78f), lev (0.87f, 0.0f, 0.13f, 0.78f) };
                blockRow (p, { 0, 1, 2, 3, 4, 5 }, 0.78f, 0.22f);
                break;
            case 1:
                p.name = "Master";
                p.panels = { disp (ViewType::loudness, 0.0f, 0.0f, 0.58f, 0.48f), disp (ViewType::waveform, 0.0f, 0.48f, 0.58f, 0.30f),
                             disp (ViewType::spectrum, 0.58f, 0.0f, 0.29f, 0.78f), lev (0.87f, 0.0f, 0.13f, 0.78f) };
                blockRow (p, { 0, 1, 2, 3, 4 }, 0.78f, 0.22f);
                break;
            case 2:
                p.name = "Stereo";
                p.panels = { disp (ViewType::xy, 0.0f, 0.0f, 0.42f, 0.78f), disp (ViewType::stereometer, 0.42f, 0.0f, 0.45f, 0.45f),
                             disp (ViewType::vu, 0.42f, 0.45f, 0.45f, 0.33f), lev (0.87f, 0.0f, 0.13f, 0.78f) };
                blockRow (p, { 5, 1, 3 }, 0.78f, 0.22f);
                break;
            case 3:
                p.name = "Spectral";
                p.panels = { disp (ViewType::spectrum, 0.0f, 0.0f, 0.87f, 0.44f), disp (ViewType::spectrogram, 0.0f, 0.44f, 0.87f, 0.56f),
                             lev (0.87f, 0.0f, 0.13f, 1.0f) };
                break;
            case 4:
            {
                p.name = "All";
                const ViewType all[] = { ViewType::spectrum, ViewType::xy, ViewType::scope, ViewType::vu,
                                         ViewType::spectrogram, ViewType::loudness, ViewType::waveform, ViewType::stereometer };
                for (int i = 0; i < 8; ++i)
                    p.panels.push_back (disp (all[i], 0.88f / 4.0f * (float) (i % 4), 0.39f * (float) (i / 4), 0.88f / 4.0f, 0.39f));
                p.panels.push_back (lev (0.88f, 0.0f, 0.12f, 0.78f));
                blockRow (p, { 0, 1, 2, 3, 4, 5 }, 0.78f, 0.22f);
                break;
            }
            default:
                p.name = "Free";
                p.panels = { disp (ViewType::art, 0.03f, 0.05f, 0.5f, 0.62f), disp (ViewType::spectrum, 0.56f, 0.05f, 0.3f, 0.36f),
                             lev (0.88f, 0.05f, 0.1f, 0.62f) };
                break;
        }
        return p;
    }

    std::vector<Page> defaults()
    {
        std::vector<Page> v;
        for (int i = 0; i < 6; ++i) v.push_back (defaultPage (i));
        return v;
    }

    std::vector<Page> load (const Settings& s)
    {
        const auto parsed = juce::JSON::parse (s.get (id::pages).toString());
        std::vector<Page> result;
        if (auto* arr = parsed.getArray())
            for (auto& pv : *arr)
            {
                Page p;
                p.name = pv.getProperty ("name", "Page").toString().substring (0, 24);
                if (auto* panels = pv.getProperty ("panels", {}).getArray())
                    for (auto& sv : *panels)
                        p.panels.push_back (PanelSpec::fromVar (sv));
                result.push_back (std::move (p));
            }
        return result.empty() ? defaults() : result;
    }

    // Built-in pages changed (new monitors): layouts saved by an older version get the new ones
    constexpr int layoutVersion = 2;
    constexpr int builtInPages = 5;      // Overview .. All (the Free page and the user's own pages are never replaced)

    static bool overlapsBadly (const Page& p)
    {
        for (size_t i = 0; i < p.panels.size(); ++i)
            for (size_t j = i + 1; j < p.panels.size(); ++j)
            {
                const auto a = p.panels[i].rel, b = p.panels[j].rel;
                const auto in = a.getIntersection (b);
                const auto smaller = juce::jmin (a.getWidth() * a.getHeight(), b.getWidth() * b.getHeight());
                if (smaller > 0.0f && in.getWidth() * in.getHeight() > 0.3f * smaller) return true;
            }
        return false;
    }

    /** Brings saved pages up to date and repairs broken ones.  Returns true if something changed. */
    bool upgrade (std::vector<Page>& list, Settings& s)
    {
        bool changed = false;
        const bool stored = s.get (id::pages).toString().isNotEmpty();
        if (stored && s.getInt (id::pagesVersion) < layoutVersion)
            for (int i = 0; i < juce::jmin (builtInPages, (int) list.size()); ++i)
            {
                const auto name = list[(size_t) i].name;
                list[(size_t) i] = defaultPage (i);
                changed = true;
                juce::ignoreUnused (name);
            }
        for (size_t i = 0; i < list.size(); ++i)
        {
            for (auto& panel : list[i].panels)
            {
                // never outside the workspace, never vanishingly small
                auto r = panel.rel;
                r.setWidth (juce::jlimit (0.05f, 1.0f, r.getWidth()));
                r.setHeight (juce::jlimit (0.05f, 1.0f, r.getHeight()));
                r.setX (juce::jlimit (0.0f, 1.0f - r.getWidth(), r.getX()));
                r.setY (juce::jlimit (0.0f, 1.0f - r.getHeight(), r.getY()));
                if (r != panel.rel) { panel.rel = r; changed = true; }
            }
            if ((int) i < builtInPages && overlapsBadly (list[i]))
            {
                list[i] = defaultPage ((int) i);       // a shuffled preset page comes back in order
                changed = true;
            }
        }
        if (s.getInt (id::pagesVersion) != layoutVersion)
            s.set (id::pagesVersion, layoutVersion);
        return changed;
    }

    juce::String serialise (const std::vector<Page>& list)
    {
        juce::Array<juce::var> arr;
        for (auto& p : list)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("name", p.name);
            juce::Array<juce::var> panels;
            for (auto& s : p.panels) panels.add (s.toVar());
            o->setProperty ("panels", panels);
            arr.add (juce::var (o));
        }
        return juce::JSON::toString (juce::var (arr), true);
    }
}

//==============================================================================
PanelContent createPanelContent (const PanelSpec& spec, VisualhzrProcessor& proc)
{
    PanelContent c;
    switch (spec.kind)
    {
        case PanelKind::display:
        {
            auto d = createDisplay ((ViewType) spec.type, proc);
            auto* raw = d.get();
            c.display = raw;
            c.frame = [raw] (bool) { raw->nextFrame(); };
            c.component = std::move (d);
            break;
        }
        case PanelKind::levels:
        {
            auto l = std::make_unique<LevelsPanel> (proc);
            auto* raw = l.get();
            c.frame = [raw, &proc, rest = Rest()] (bool) mutable
            {
                if (! rest.skips (proc.analyzer, proc.settings, juce::Time::getMillisecondCounterHiRes())) raw->repaint();
            };
            c.component = std::move (l);
            break;
        }
        case PanelKind::block:
        {
            auto b = std::make_unique<MeterBlock> (proc, (MeterBlock::Kind) spec.type);
            auto* raw = b.get();
            c.frame = [raw, &proc, rest = Rest()] (bool fullRate) mutable                       // numbers: 30 fps is plenty
            {
                if (fullRate && ! rest.skips (proc.analyzer, proc.settings, juce::Time::getMillisecondCounterHiRes())) raw->repaint();
            };
            c.component = std::move (b);
            break;
        }
    }
    return c;
}

//==============================================================================
//  PANEL FRAME + CHROME
//==============================================================================
class PanelFrame::Chrome : public juce::Component
{
public:
    explicit Chrome (PanelFrame& f) : owner (f) { setInterceptsMouseClicks (true, false); }

    static constexpr int headerH = 20, edge = 6, btn = 20;
    enum { zClose = 100, zDetach = 101 };

    int zoneAt (juce::Point<int> p) const
    {
        const auto w = getWidth(), h = getHeight();
        if (p.y < headerH)
        {
            if (p.x >= w - btn) return zClose;
            if (p.x >= w - 2 * btn) return zDetach;
        }
        int z = 0;
        if (p.x < edge) z |= Workspace::left;
        if (p.x >= w - edge) z |= Workspace::right;
        if (p.y >= h - edge) z |= Workspace::bottom;
        if (p.y < 3) z |= Workspace::top;
        if (p.x >= w - 14 && p.y >= h - 14) z = Workspace::right | Workspace::bottom;
        if (z == 0 && p.y < headerH) z = Workspace::move;
        return z;
    }

    bool hitTest (int x, int y) override
    {
        if (owner.workspace.locked()) return false;
        if (! owner.hot && ! dragging) return false;
        return zoneAt ({ x, y }) != 0;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = owner.theme();
        auto r = getLocalBounds().toFloat();

        if (owner.flash > 0.0f)
        {
            g.setColour (t[Role::accent].withAlpha (owner.flash));
            g.strokePath (suite::draw::shape (r, t, 1.0f), juce::PathStrokeType (2.0f));
        }

        if (owner.workspace.locked() || ! (owner.hot || dragging)) return;

        // header: drag strip with the panel name and its buttons
        auto header = r.removeFromTop ((float) headerH);
        g.setColour (t[Role::chassis].withAlpha (0.88f));
        g.fillRect (header.reduced (1.0f, 1.0f));
        g.setColour (t[Role::accent].withAlpha (0.8f));
        g.fillRect (header.getX() + 1.0f, header.getBottom() - 1.0f, header.getWidth() - 2.0f, 1.0f);

        auto hdr = header.reduced (6.0f, 0.0f);
        g.setColour (t[Role::labelDim]);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j)
                g.fillRect (hdr.getX() + (float) j * 4.0f, hdr.getCentreY() - 4.0f + (float) i * 4.0f, 2.0f, 2.0f);
        hdr.removeFromLeft (12.0f);

        auto closeR  = header.removeFromRight ((float) btn);
        auto detachR = header.removeFromRight ((float) btn);
        suite::drawIcon (g, suite::Icon::close,  closeR.reduced (4.0f),  hoverZone == zClose  ? t[Role::bad]   : t[Role::labelDim], 1.4f);
        suite::drawIcon (g, suite::Icon::popout, detachR.reduced (4.0f), hoverZone == zDetach ? t[Role::accent] : t[Role::labelDim], 1.3f);

        suite::draw::label (g, owner.spec.name() + (dragging ? "" : "   // drag"), hdr.withTrimmedRight ((float) btn * 2.0f),
                            t[Role::label], 8.5f, juce::Justification::centredLeft);

        // resize grip
        g.setColour (t[Role::accent].withAlpha (0.8f));
        const auto br = getLocalBounds().toFloat().getBottomRight();
        for (int i = 1; i <= 3; ++i)
            g.drawLine (br.x - 3.0f - (float) i * 3.5f, br.y - 3.0f, br.x - 3.0f, br.y - 3.0f - (float) i * 3.5f, 1.2f);

        if (dragging)
        {
            g.setColour (t[Role::accent]);
            g.strokePath (suite::draw::shape (getLocalBounds().toFloat(), t, 0.5f), juce::PathStrokeType (1.5f));
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto z = zoneAt (e.getPosition());
        if (z != hoverZone) { hoverZone = z; repaint(); }
        using MC = juce::MouseCursor;
        auto mc = MC::NormalCursor;
        if (z == Workspace::move) mc = MC::DraggingHandCursor;
        else if (z >= 100) mc = MC::PointingHandCursor;
        else if (z == (Workspace::right | Workspace::bottom)) mc = MC::BottomRightCornerResizeCursor;
        else if (z & (Workspace::left | Workspace::right)) mc = MC::LeftRightResizeCursor;
        else if (z & (Workspace::top | Workspace::bottom)) mc = MC::UpDownResizeCursor;
        setMouseCursor (mc);
        owner.updateHover();
    }

    void mouseExit (const juce::MouseEvent&) override   { hoverZone = 0; owner.updateHover(); repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        zone = zoneAt (e.getPosition());
        if (zone >= 100) return;
        dragging = true;
        start = owner.getBounds();
        owner.workspace.beginInteraction (owner);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto dx = e.getDistanceFromDragStartX(), dy = e.getDistanceFromDragStartY();
        auto r = start;
        if (zone == Workspace::move) r.translate (dx, dy);
        else
        {
            if (zone & Workspace::left)   r.setLeft (start.getX() + dx);
            if (zone & Workspace::right)  r.setRight (start.getRight() + dx);
            if (zone & Workspace::top)    r.setTop (start.getY() + dy);
            if (zone & Workspace::bottom) r.setBottom (start.getBottom() + dy);
        }
        owner.setBounds (owner.workspace.constrain (owner, r, zone));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging)
        {
            dragging = false;
            owner.workspace.endInteraction (owner);
            repaint();
            return;
        }
        if (! e.mouseWasClicked()) return;
        auto* ws = &owner.workspace;
        auto* frame = &owner;
        if (zone == zClose)  ws->removePanel (*frame);
        if (zone == zDetach) ws->detachPanel (*frame);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (zoneAt (e.getPosition()) != Workspace::move) return;
        // double-click the header: maximise / restore
        auto& ws = owner.workspace;
        ws.beginInteraction (owner);
        if (owner.getBounds() == ws.area()) owner.setBounds (restore.isEmpty() ? ws.boundsFor (owner.spec) : restore);
        else { restore = owner.getBounds(); owner.setBounds (ws.area()); }
        ws.endInteraction (owner);
    }

    bool dragging = false;

private:
    PanelFrame& owner;
    int zone = 0, hoverZone = 0;
    juce::Rectangle<int> start, restore;
};

//==============================================================================
PanelFrame::PanelFrame (Workspace& w, const PanelSpec& s, VisualhzrProcessor& p)
    : spec (s), workspace (w), proc (p)
{
    setOpaque (true);
    chrome = std::make_unique<Chrome> (*this);
    if (spec.kind != PanelKind::block)
    {
        rec = std::make_unique<RecordControl> (proc);
        rec->setAutoHide (true);
        rec->onSizeChanged = [this] { resized(); };
    }
    rebuildContent();
    addMouseListener (this, true);
}

PanelFrame::~PanelFrame()
{
    removeMouseListener (this);
}

void PanelFrame::rebuildContent()
{
    if (content.component != nullptr) removeChildComponent (content.component.get());
    content = createPanelContent (spec, proc);
    addAndMakeVisible (*content.component);
    if (rec != nullptr) addAndMakeVisible (*rec);
    addAndMakeVisible (*chrome);
    chrome->toFront (false);

    juce::Component::SafePointer<PanelFrame> sp (this);
    auto* ws = &workspace;

    if (auto* d = content.display)
    {
        d->onSwitch = [sp, ws] (ViewType v) { if (sp) ws->changePanelType (*sp, (int) v); };
        d->extendMenu = [sp, ws] (juce::PopupMenu& m)
        {
            m.addSeparator();
            m.addItem ("Detach to its own window", [sp, ws] { if (sp) ws->detachPanel (*sp); });
            m.addItem ("Remove from this page",    [sp, ws] { if (sp) ws->removePanel (*sp); });
        };
    }
    else if (auto* b = dynamic_cast<MeterBlock*> (content.component.get()))
    {
        b->onInspect = [ws] (ViewType v) { ws->reveal (v); };
        b->onContextMenu = [sp, ws]
        {
            if (! sp) return;
            juce::PopupMenu m, kinds;
            for (int k = 0; k < 6; ++k)
                kinds.addItem (blockName (k), true, sp->spec.type == k, [sp, ws, k] { if (sp) ws->changePanelType (*sp, k); });
            m.addSubMenu ("Show here", kinds);
            m.addItem ("Detach to its own window", [sp, ws] { if (sp) ws->detachPanel (*sp); });
            m.addItem ("Remove from this page",    [sp, ws] { if (sp) ws->removePanel (*sp); });
            suite::showMenu (m, *ws, juce::PopupMenu::Options().withMousePosition());
        };
    }
    else if (auto* l = dynamic_cast<LevelsPanel*> (content.component.get()))
    {
        l->onContextMenu = [sp, ws]
        {
            juce::PopupMenu m;
            m.addItem ("Detach to its own window", [sp, ws] { if (sp) ws->detachPanel (*sp); });
            m.addItem ("Remove from this page",    [sp, ws] { if (sp) ws->removePanel (*sp); });
            suite::showMenu (m, *ws, juce::PopupMenu::Options().withMousePosition());
        };
    }
    resized();
}

void PanelFrame::paint (juce::Graphics& g)
{
    // opaque: draw our piece of the workspace background behind cut corners
    // (only there: behind a display's glass nothing of it can be seen, and it was made anew for each of them every frame)
    if (spec.kind == PanelKind::display && content.component != nullptr)
    {
        const auto& t = theme();
        g.excludeClipRegion (content.component->getBounds().reduced (juce::roundToInt (juce::jmax (t.cornerRadius, t.chamfer)) + 8));
    }
    const auto& bd = workspace.getBackdrop();
    if (bd.isValid())
        g.drawImage (bd, juce::Rectangle<float> ((float) -getX(), (float) -getY(), (float) workspace.getWidth(), (float) workspace.getHeight()));
    else
        g.fillAll (theme()[Role::chassis]);
}

void PanelFrame::resized()
{
    if (content.component != nullptr) content.component->setBounds (getLocalBounds());
    if (rec != nullptr)
    {
        const auto w = rec->getPreferredWidth();
        rec->setBounds (getWidth() - w - 10, Chrome::headerH + 4, w, 24);
    }
    chrome->setBounds (getLocalBounds());
}

void PanelFrame::frame (bool fullRate)
{
    if (content.frame) content.frame (fullRate);
    if (flash > 0.0f)
    {
        flash = juce::jmax (0.0f, flash - 0.025f);
        chrome->repaint();
    }
}

void PanelFrame::flashHighlight()
{
    flash = 1.0f;
    chrome->repaint();
}

void PanelFrame::updateHover()
{
    const bool h = isMouseOver (true) || chrome->dragging;
    if (h != hot)
    {
        hot = h;
        chrome->repaint();
    }
    if (rec != nullptr)   // the REC button only shows up when the mouse is in its corner
        rec->trackMouse (hot ? std::optional<juce::Point<int>> (getMouseXYRelative()) : std::nullopt);
}

//==============================================================================
//  WORKSPACE
//==============================================================================
Workspace::Workspace (VisualhzrProcessor& p) : proc (p)
{
    setOpaque (true);
    pagesList = pages::load (proc.settings);
    if (pages::upgrade (pagesList, proc.settings))
    {
        const juce::ScopedValueSetter<bool> svs (saving, true);
        proc.settings.set (id::pages, pages::serialise (pagesList));
    }
    current = juce::jlimit (0, (int) pagesList.size() - 1, proc.settings.getInt (id::page));
    // the panels are built by build(), right after the window shows its waiting screen
}

void Workspace::build()
{
    if (built) return;
    built = true;
    rebuildFrames();
}

Workspace::~Workspace() = default;

juce::StringArray Workspace::getPageNames() const
{
    juce::StringArray names;
    for (auto& p : pagesList) names.add (p.name);
    return names;
}

void Workspace::setPage (int index)
{
    index = juce::jlimit (0, (int) pagesList.size() - 1, index);
    if (index == current && frames.size() > 0) return;
    current = index;
    {
        const juce::ScopedValueSetter<bool> svs (saving, true);
        proc.settings.set (id::page, index);
    }
    rebuildFrames();
    if (onPagesChanged) onPagesChanged();
}

void Workspace::reloadFromSettings()
{
    if (saving) return;
    pagesList = pages::load (proc.settings);
    if (pages::upgrade (pagesList, proc.settings))
    {
        const juce::ScopedValueSetter<bool> svs (saving, true);
        proc.settings.set (id::pages, pages::serialise (pagesList));
    }
    current = juce::jlimit (0, (int) pagesList.size() - 1, proc.settings.getInt (id::page));
    rebuildFrames();
    if (onPagesChanged) onPagesChanged();
}

void Workspace::rebuildFrames()
{
    frames.clear();
    for (auto& spec : pagesList[(size_t) current].panels)
    {
        auto* f = frames.add (new PanelFrame (*this, spec, proc));
        addAndMakeVisible (f);
        f->setBounds (boundsFor (spec));
    }
    shareMeasures();
    repaint();
}

void Workspace::shareMeasures()
{
    // the same number is not said twice on one page: the card says it, or else the stereometer, or else the X-Y
    bool card = false, stereometer = false;
    for (auto* f : frames)
    {
        card        |= f->spec.kind == PanelKind::block && f->spec.type == (int) MeterBlock::Kind::correlation;
        stereometer |= f->spec.kind == PanelKind::display && f->spec.type == (int) ViewType::stereometer;
    }
    for (auto* f : frames)
        if (f->content.display != nullptr)
            f->content.display->setCorrelationElsewhere (card || (stereometer && f->spec.type == (int) ViewType::xy));
}

void Workspace::save()
{
    auto& page = pagesList[(size_t) current];
    page.panels.clear();
    for (auto* f : frames) page.panels.push_back (f->spec);
    shareMeasures();
    const juce::ScopedValueSetter<bool> svs (saving, true);
    proc.settings.set (id::pages, pages::serialise (pagesList));
}

bool Workspace::locked() const   { return proc.settings.getBool (id::locked); }

juce::Rectangle<int> Workspace::boundsFor (const PanelSpec& s) const
{
    const auto a = area().toFloat();
    return juce::Rectangle<float> (a.getX() + s.rel.getX() * a.getWidth(), a.getY() + s.rel.getY() * a.getHeight(),
                                   s.rel.getWidth() * a.getWidth(), s.rel.getHeight() * a.getHeight())
               .reduced (4.0f).toNearestInt();
}

void Workspace::storeRel (PanelFrame& f)
{
    const auto a = area().toFloat();
    const auto b = f.getBounds().toFloat().expanded (4.0f);
    f.spec.rel = { (b.getX() - a.getX()) / a.getWidth(), (b.getY() - a.getY()) / a.getHeight(),
                   b.getWidth() / a.getWidth(), b.getHeight() / a.getHeight() };
}

void Workspace::resized()
{
    backdrop = {};
    for (auto* f : frames) f->setBounds (boundsFor (f->spec));
}

void Workspace::paint (juce::Graphics& g)
{
    // the latest picture of the theme's scene (drawn and veiled on its own thread), only where it shows: JUCE
    // clips away the opaque panels.  It covers the backdrop, which is then not even made
    int kind = -1;
    juce::Image sceneImg;
    if (sceneActive() && stage != nullptr) sceneImg = stage->latest (&kind);
    if (kind != theme().scene) sceneImg = {};                           // another theme: its first picture is on its way
    if (! sceneImg.isValid() && sceneActive() && sceneFits)
    {
        // for a moment, between two themes: not worth all of the backdrop
        const auto base = theme()[Role::chassis];
        g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.05f), 0.0f, base.darker (0.15f), (float) getHeight()));
        g.fillAll();
    }
    else if (! sceneImg.isValid())
    {
        const float scale = juce::jlimit (1.0f, 2.0f, suite::draw::pixelScale (*this));
        if (const int w = juce::roundToInt ((float) getWidth() * scale); backdrop.getWidth() != w)
        {
            const auto& t = theme();
            backdrop = suite::draw::painted (*this, juce::Image::RGB, w, juce::roundToInt ((float) getHeight() * scale), [&] (juce::Graphics& bg)
            {
                bg.addTransform (juce::AffineTransform::scale (scale));
                suite::draw::chassis (bg, getLocalBounds().toFloat(), t);
                if (t.backdrop == 1)
                    suite::draw::towers (bg, getLocalBounds().toFloat(), t);
                else if (t.backdrop == 3)
                    suite::draw::cockpit (bg, getLocalBounds().toFloat(), t);
                else if (t.backdrop == 0 && t.hud)
                {
                    // faint HUD crosses: a technical grid that also helps aligning panels
                    bg.setColour (t[Role::labelDim].withAlpha (0.12f));
                    for (int y = 24; y < getHeight(); y += 48)
                        for (int x = 24; x < getWidth(); x += 48)
                        {
                            bg.fillRect ((float) x - 2.0f, (float) y, 5.0f, 1.0f);
                            bg.fillRect ((float) x, (float) y - 2.0f, 1.0f, 5.0f);
                        }
                }
            });
        }
        suite::draw::blit (g, backdrop, getLocalBounds().toFloat(), *this);
    }
    if (sceneImg.isValid())                                             // (while resizing: the last picture, stretched)
    {
        suite::draw::blit (g, sceneImg, getLocalBounds().toFloat(), *this);
    }

    if (frames.isEmpty())
        suite::draw::label (g, "Empty page  //  click + (or right-click here) to add displays, levels and meters",
                            getLocalBounds().toFloat(), theme()[Role::labelDim], 10.0f, juce::Justification::centred, false);
}

void Workspace::paintOverChildren (juce::Graphics& g)
{
    if (guides.empty()) return;
    g.setColour (theme()[Role::accent].withAlpha (0.7f));
    const float dash[] = { 4.0f, 4.0f };
    for (auto& l : guides) g.drawDashedLine (l, dash, 2, 1.0f);
}

void Workspace::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) showAddMenu (nullptr);
}

bool Workspace::sceneActive() const
{
    return theme().scene != 0 && proc.settings.getBool (id::sceneAnim);
}

void Workspace::frame (bool fullRate)
{
    for (auto* f : frames)
        if (f->isVisible()) f->frame (fullRate);

    ArtDisplay::rest (proc);
    if (! sceneActive()) { stage.reset(); return; }             // no scene: no thread
    if (getWidth() < 8 || getHeight() < 8) return;              // (a window squeezed to its bars: no page, nothing behind it)
    if (stage == nullptr) stage = std::make_unique<suite::scene::Stage> ("Visualhzr scene");

    juce::RectangleList<int> gaps (getLocalBounds());
    for (auto* f : frames)
        if (f->isVisible() && f->isOpaque()) gaps.subtract (f->getBounds());
    // a new picture is ready: show it where the background shows
    if (stage->takeNewPicture())
    {
        ++scenePictures;
        for (auto& r : gaps) repaint (r);
    }

    // ask for the next one with every frame of the screen; every 2nd (~30 a second) at the 30 fps setting, or
    // when a picture takes this machine too long (sooner when the page's Art monitor has a scene to draw as well),
    // with or without sound.  A page packed with panels keeps a still picture
    bool pageHasArt = false;
    for (auto* f : frames)
        if (f->spec.kind == PanelKind::display && f->spec.type == (int) ViewType::art) pageHasArt = true;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (sceneOf != theme().scene || sceneSize != juce::Point<int> (getWidth(), getHeight()))
    {
        sceneOf = theme().scene;
        sceneSize = { getWidth(), getHeight() };
        scenePictures = 0;
        sceneCost = 0.0f;
        sceneHeavy = false;
    }
    // (its first pictures take longer, while its still parts are made: they say nothing about the rest)
    if (const float cost = stage->lastMs(); scenePictures > 20)
        sceneCost = sceneCost <= 0.0f ? cost : sceneCost + (cost - sceneCost) * 0.1f;
    // (with cores to spare the scene has one to itself: every picture that fits between two frames of the screen)
    static const int cores = juce::SystemStats::getNumCpus();
    const float most = cores >= 8 ? 14.0f : (cores < 4 && pageHasArt ? 7.0f : 11.0f);
    if (sceneCost > most && ! sceneHeavy) { sceneHeavy = true; heavySinceMs = now; }
    if (sceneCost < most * 0.9f && now - heavySinceMs > 3000.0) sceneHeavy = false;
    const bool half = proc.settings.getInt (id::fps) <= 30 || sceneHeavy;
    if (now - lastSceneMs < (half ? 25.0 : 8.0)) return;
    int64_t visible = 0;
    for (auto& r : gaps) visible += (int64_t) r.getWidth() * r.getHeight();
    sceneFits = (double) visible >= 0.1 * (double) getWidth() * (double) getHeight();
    if (! sceneFits) return;
    lastSceneMs = now;
    if (suite::scene::needsSpectrum (theme().scene)) proc.analyzer.requestSpectrum();
    suite::scene::Stage::Job j;
    j.theme = theme();
    j.in = proc.analyzer.scene;
    j.kind = theme().scene;
    j.area = getLocalBounds().toFloat();
    const float k = pageHasArt ? 0.5f : 0.7f;     // characters (faces, words) keep more detail
    j.width  = juce::roundToInt ((float) getWidth() * k);
    j.height = juce::roundToInt ((float) getHeight() * k);
    j.background = true;
    j.characters = ! pageHasArt;                // they live in the Art monitor when the page has one
    j.veil = theme()[Role::chassis].withAlpha (0.18f);      // so the panels stay in front
   #if JUCE_WINDOWS
    // the graphics card stretches the picture for nothing: half the pixels to hand it with every frame, in its own format
    j.argb = true;
   #else
    // at the window's own size in physical pixels, so that painting only copies the pixels that show
    const float phys = juce::jlimit (1.0f, 2.0f, suite::draw::pixelScale (*this));
    j.shownWidth  = juce::roundToInt ((float) getWidth() * phys);
    j.shownHeight = juce::roundToInt ((float) getHeight() * phys);
   #endif
    if (const float e = suite::scene::enlargement (j.area.getWidth(), j.area.getHeight()); e > 1.0f)
    {
        j.area = { 0.0f, 0.0f, j.area.getWidth() / e, j.area.getHeight() / e };
        if ((float) j.width >= j.area.getWidth())           // point by point: skies and walls are then copied, not stretched
        {
            j.width = juce::roundToInt (j.area.getWidth()); j.height = juce::roundToInt (j.area.getHeight());
            j.area = { 0.0f, 0.0f, (float) j.width, (float) j.height };
        }
    }
    stage->post (std::move (j));
}

//==============================================================================
static juce::Point<int> minSizeFor (PanelKind k)
{
    switch (k)
    {
        case PanelKind::display: return { 150, 100 };
        case PanelKind::levels:  return { 70, 140 };
        case PanelKind::block:   return { 96, 58 };
    }
    return { 80, 60 };
}

void Workspace::beginInteraction (PanelFrame& f)
{
    // bring to front (also in the saved z-order)
    const auto idx = frames.indexOf (&f);
    if (idx >= 0) frames.move (idx, frames.size() - 1);
    f.toFront (false);
}

juce::Rectangle<int> Workspace::constrain (PanelFrame& f, juce::Rectangle<int> r, int edges)
{
    const auto a = area();
    const auto minSize = minSizeFor (f.spec.kind);
    const int snap = 8, gap = 8;
    guides.clear();

    // minimum size / stay inside
    if (edges == move)
        r = r.constrainedWithin (a);
    else
    {
        if (edges & left)   r.setLeft   (juce::jlimit (a.getX(), r.getRight() - minSize.x, r.getX()));
        if (edges & right)  r.setRight  (juce::jlimit (r.getX() + minSize.x, a.getRight(), r.getRight()));
        if (edges & top)    r.setTop    (juce::jlimit (a.getY(), r.getBottom() - minSize.y, r.getY()));
        if (edges & bottom) r.setBottom (juce::jlimit (r.getY() + minSize.y, a.getBottom(), r.getBottom()));
    }

    // magnetic edges: workspace border and the other panels (with a tidy gap)
    std::vector<int> xs { a.getX(), a.getRight() }, ys { a.getY(), a.getBottom() };
    for (auto* o : frames)
    {
        if (o == &f) continue;
        const auto b = o->getBounds();
        xs.insert (xs.end(), { b.getX(), b.getRight(), b.getRight() + gap, b.getX() - gap });
        ys.insert (ys.end(), { b.getY(), b.getBottom(), b.getBottom() + gap, b.getY() - gap });
    }

    auto best = [snap] (int value, const std::vector<int>& targets, int& found)
    {
        int d = snap + 1;
        for (auto t : targets) if (std::abs (t - value) < std::abs (d)) { d = t - value; found = t; }
        return std::abs (d) <= snap ? d : 0;
    };

    int fx = 0, fy = 0;
    if (edges == move)
    {
        int tL = 0, tR = 0;
        const auto dL = best (r.getX(), xs, tL), dR = best (r.getRight(), xs, tR);
        const auto dx = (dL != 0 && (dR == 0 || std::abs (dL) <= std::abs (dR))) ? dL : dR;
        if (dx != 0) { r.translate (dx, 0); fx = dx == dL ? tL : tR; }
        else r.setX ((r.getX() / 4) * 4);

        int tT = 0, tB = 0;
        const auto dT = best (r.getY(), ys, tT), dB = best (r.getBottom(), ys, tB);
        const auto dy = (dT != 0 && (dB == 0 || std::abs (dT) <= std::abs (dB))) ? dT : dB;
        if (dy != 0) { r.translate (0, dy); fy = dy == dT ? tT : tB; }
        else r.setY ((r.getY() / 4) * 4);
        r = r.constrainedWithin (a);
    }
    else
    {
        int t = 0;
        if (edges & left)   if (auto d = best (r.getX(), xs, t))      { r.setLeft (r.getX() + d); fx = t; }
        if (edges & right)  if (auto d = best (r.getRight(), xs, t))  { r.setRight (r.getRight() + d); fx = t; }
        if (edges & top)    if (auto d = best (r.getY(), ys, t))      { r.setTop (r.getY() + d); fy = t; }
        if (edges & bottom) if (auto d = best (r.getBottom(), ys, t)) { r.setBottom (r.getBottom() + d); fy = t; }
    }

    if (fx != 0) guides.push_back ({ (float) fx, (float) a.getY(), (float) fx, (float) a.getBottom() });
    if (fy != 0) guides.push_back ({ (float) a.getX(), (float) fy, (float) a.getRight(), (float) fy });
    repaint();
    return r;
}

void Workspace::endInteraction (PanelFrame& f)
{
    storeRel (f);
    guides.clear();
    save();
    repaint();
}

void Workspace::removePanel (PanelFrame& f)
{
    juce::Component::SafePointer<Workspace> self (this);
    auto* target = &f;
    juce::MessageManager::callAsync ([self, target]
    {
        if (self == nullptr) return;
        const auto idx = self->frames.indexOf (target);
        if (idx < 0) return;
        self->frames.remove (idx);
        self->save();
        self->repaint();
    });
}

void Workspace::detachPanel (PanelFrame& f)
{
    // pop it out slightly offset so it is obvious that it now floats on its own
    auto screen = f.getScreenBounds().expanded (FloatingPanel::margin).translated (40, 40);
    if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (screen))
        screen = screen.constrainedWithin (d->userBounds.toNearestInt());
    auto spec = f.spec;
    spec.homePage = current;                 // closing the window puts it back here, in the same spot
    if (f.content.display != nullptr) f.content.display->leave();        // (before the other one comes, which looks for it with its first frame)
    f.setVisible (false);
    proc.detachPanel (spec.toVar(), screen);
    removePanel (f);
}

void Workspace::changePanelType (PanelFrame& f, int newType)
{
    juce::Component::SafePointer<PanelFrame> sp (&f);
    juce::Component::SafePointer<Workspace> self (this);
    juce::MessageManager::callAsync ([sp, self, newType]
    {
        if (sp == nullptr || self == nullptr) return;
        sp->spec.type = newType;
        sp->rebuildContent();
        self->save();
    });
}

juce::Rectangle<float> Workspace::roomFor (PanelKind kind, PanelFrame*& victim, juce::Rectangle<float>& victimRel) const
{
    victim = nullptr;
    // the size a new panel would like, and the least it can live with (relative to the page)
    const auto a = area().toFloat();
    const float aspect = a.getWidth() / juce::jmax (1.0f, a.getHeight());
    float prefW = 0.45f, prefH = 0.45f, minW = 0.2f, minH = 0.2f;
    if (kind == PanelKind::levels) { prefW = 0.12f; prefH = 0.6f; minW = 0.07f; minH = 0.3f; }
    if (kind == PanelKind::block)  { prefW = 0.17f; prefH = 0.2f; minW = 0.11f; minH = 0.11f * aspect; }

    // 1) free space: the page as a grid of cells, the panels marked on it, every empty rectangle tried
    constexpr int N = 40;
    std::array<int, (N + 1) * (N + 1)> sum {};          // prefix sums of occupied cells
    auto at = [] (int x, int y) { return (size_t) (y * (N + 1) + x); };
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
        {
            const juce::Point<float> c ((x + 0.5f) / N, (y + 0.5f) / N);
            int busy = 0;
            for (auto* f : frames)
                if (f->spec.rel.contains (c)) { busy = 1; break; }
            sum[at (x + 1, y + 1)] = busy + sum[at (x, y + 1)] + sum[at (x + 1, y)] - sum[at (x, y)];
        }
    auto empty = [&] (int x0, int y0, int x1, int y1)
    { return sum[at (x1, y1)] - sum[at (x0, y1)] - sum[at (x1, y0)] + sum[at (x0, y0)] == 0; };

    juce::Rectangle<float> best;
    float bestScore = 0.0f;
    for (int y0 = 0; y0 < N; ++y0)
        for (int x0 = 0; x0 < N; ++x0)
        {
            if (! empty (x0, y0, x0 + 1, y0 + 1)) continue;
            int xMax = N;               // the widest run so far, shrinking as the rectangle grows down
            for (int y1 = y0 + 1; y1 <= N; ++y1)
            {
                int x1 = x0;
                while (x1 < xMax && empty (x0, y1 - 1, x1 + 1, y1)) ++x1;
                xMax = x1;
                if (xMax == x0) break;
                const float w = (float) (xMax - x0) / N, h = (float) (y1 - y0) / N;
                if (w + 1.0e-4f < minW || h + 1.0e-4f < minH) continue;
                const float pw = juce::jmin (w, prefW), ph = juce::jmin (h, prefH);
                const float score = pw * ph - 0.001f * ((float) y0 / N + (float) x0 / N);      // ties: top-left first
                if (score > bestScore) { bestScore = score; best = { (float) x0 / N, (float) y0 / N, pw, ph }; }
            }
        }
    if (! best.isEmpty()) return best;

    // 2) no room: the biggest panel gives up part of its space, cut across its longer side
    for (auto* f : frames)
        if (victim == nullptr || f->getWidth() * f->getHeight() > victim->getWidth() * victim->getHeight())
            victim = f;
    if (victim == nullptr)
        return { 0.05f, 0.05f, prefW, prefH };
    const auto v = victim->spec.rel;
    const bool acrossWidth = v.getWidth() * a.getWidth() >= v.getHeight() * a.getHeight();
    const float share = kind == PanelKind::display ? 0.5f : (kind == PanelKind::levels ? (acrossWidth ? 0.28f : 0.5f) : 0.4f);
    if (acrossWidth)
    {
        victimRel = v.withWidth (v.getWidth() * (1.0f - share));
        return v.withLeft (victimRel.getRight());
    }
    victimRel = v.withHeight (v.getHeight() * (1.0f - share));
    return v.withTop (victimRel.getBottom());
}

void Workspace::addPanel (PanelSpec spec)
{
    PanelFrame* victim = nullptr;
    juce::Rectangle<float> victimRel;
    if (spec.rel.isEmpty())
        spec.rel = roomFor (spec.kind, victim, victimRel);

    auto& animator = juce::Desktop::getInstance().getAnimator();
    if (victim != nullptr)
    {
        // the panel that makes room slides into its smaller place
        victim->spec.rel = victimRel;
        animator.animateComponent (victim, boundsFor (victim->spec), 1.0f, 240, false, 1.6, 0.0);     // easing into place
    }

    auto* fr = frames.add (new PanelFrame (*this, spec, proc));
    addAndMakeVisible (fr);
    const auto target = boundsFor (spec);
    // the new one grows into its place: from a sliver at the cut (or from its centre), fading in
    auto start = target.withSizeKeepingCentre (juce::jmax (24, target.getWidth() / 3), juce::jmax (24, target.getHeight() / 3));
    if (victim != nullptr)
        start = victimRel.getRight() < spec.rel.getRight() - 1.0e-3f ? target.withWidth (juce::jmin (24, target.getWidth()))
                                                                     : target.withHeight (juce::jmin (24, target.getHeight()));
    fr->setBounds (start);
    fr->setAlpha (0.0f);
    animator.animateComponent (fr, target, 1.0f, 240, false, 1.6, 0.0);      // easing into place
    fr->flashHighlight();
    save();
    repaint();
}

void Workspace::showAddMenu (juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader ("Add to this page");
    for (int i = 0; i < (int) ViewType::count; ++i)
        m.addItem (viewNames()[i], [this, i] { addPanel ({ PanelKind::display, i, {} }); });
    m.addSeparator();
    m.addItem ("Levels (L / R + loudness)", [this] { addPanel ({ PanelKind::levels, 0, {} }); });
    juce::PopupMenu blocks;
    for (int k = 0; k < 6; ++k)
        blocks.addItem (blockName (k), [this, k] { addPanel ({ PanelKind::block, k, {} }); });
    m.addSubMenu ("Meter block", blocks);
    auto opts = juce::PopupMenu::Options();
    suite::showMenu (m, *this, target != nullptr ? opts.withTargetComponent (target) : opts.withMousePosition());
}

void Workspace::showPageMenu (juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader ("Page: " + pagesList[(size_t) current].name);
    m.addItem ("Lock layout (no accidental moves)", true, locked(), [this] { proc.settings.set (id::locked, ! locked()); repaint(); });
    m.addItem ("Reset this page", [this] { resetPage(); });
    m.addItem ("Reset all pages", [this]
    {
        pagesList = pages::defaults();
        rebuildFrames();
        save();
        if (onPagesChanged) onPagesChanged();
    });
    m.addSeparator();
    m.addItem ("Move a panel: drag its top edge (appears on hover)", false, false, [] {});
    m.addItem ("Resize: drag any edge or the corner; double-click the top edge to maximise", false, false, [] {});
    m.addItem ("Detach (top-right icon): the panel gets its own window, anywhere on screen", false, false, [] {});
    suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (target));
}

void Workspace::resetPage()
{
    pagesList[(size_t) current] = pages::defaultPage (current);
    rebuildFrames();
    save();
}

bool Workspace::reveal (ViewType v)
{
    for (auto* f : frames)
        if (f->spec.kind == PanelKind::display && f->spec.type == (int) v)
        {
            f->flashHighlight();
            return true;
        }

    // not on this page: go to the first page that has it
    const auto other = findPageWith (v);
    if (other >= 0)
    {
        setPage (other);
        for (auto* f : frames)
            if (f->spec.kind == PanelKind::display && f->spec.type == (int) v) f->flashHighlight();
        return true;
    }

    addPanel ({ PanelKind::display, (int) v, {} });
    return true;
}

int Workspace::findPageWith (ViewType v) const
{
    for (int i = 0; i < (int) pagesList.size(); ++i)
        for (auto& s : pagesList[(size_t) i].panels)
            if (s.kind == PanelKind::display && s.type == (int) v) return i;
    return -1;
}

//==============================================================================
//  FLOATING PANEL — borderless, magnetic, groupable
//==============================================================================
void showDetachedWindowsMenu (VisualhzrProcessor& proc, juce::Component* target)
{
    using Edge = VisualhzrProcessor::Edge;
    const int n = proc.getNumFloating();
    auto* p = &proc;
    // actions run after the menu has closed (loading a set closes the window this menu came from)
    auto later = [p] (std::function<void (VisualhzrProcessor&)> f)
    {
        return [p, f, alive = juce::WeakReference<VisualhzrProcessor> (p)]
        {
            juce::MessageManager::callAsync ([p, f, alive] { if (alive != nullptr) f (*p); });
        };
    };
    juce::PopupMenu m;
    m.addSectionHeader ("Detached windows (" + juce::String (n) + ")  -  line them all up:");
    m.addItem ("Along the top of the screen (one row)",    n > 0, false, later ([] (VisualhzrProcessor& q) { q.arrangeFloating (Edge::top); }));
    m.addItem ("Along the bottom (one row)",               n > 0, false, later ([] (VisualhzrProcessor& q) { q.arrangeFloating (Edge::bottom); }));
    m.addItem ("Down the left side (one column)",          n > 0, false, later ([] (VisualhzrProcessor& q) { q.arrangeFloating (Edge::left); }));
    m.addItem ("Down the right side (one column)",         n > 0, false, later ([] (VisualhzrProcessor& q) { q.arrangeFloating (Edge::right); }));
    m.addSeparator();
    m.addSectionHeader ("Window sets  -  load one (the windows open now are kept as \"" + juce::String (VisualhzrProcessor::previousWindowsSet) + "\")");
    const auto names = proc.getWindowSetNames();
    if (names.isEmpty())
        m.addItem ("(none yet: open the windows you like, then save them as a set)", false, false, [] {});
    for (auto& name : names)
        m.addItem (name, later ([name] (VisualhzrProcessor& q) { q.loadWindowSet (name); }));
    m.addItem ("Save these windows as a set...", n > 0, false, later ([] (VisualhzrProcessor& q)
    {
        // (in the app's own look, which goes away with it)
        struct NameWindow : juce::AlertWindow
        {
            NameWindow (const juce::String& heading, const juce::String& message, juce::MessageBoxIconType icon) : juce::AlertWindow (heading, message, icon)   { setLookAndFeel (&lnf); }
            ~NameWindow() override   { setLookAndFeel (nullptr); }
            suite::SuiteLookAndFeel lnf;
        };
        auto* aw = new NameWindow ("Save window set", "A name for the " + juce::String (q.getNumFloating()) + " detached windows as they are now"
                                          " (which displays, where, grouped how):", juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("name", "My windows " + juce::String (q.getWindowSetNames().size() + 1));
        aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        auto* qp = &q;
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([aw, qp, alive = juce::WeakReference<VisualhzrProcessor> (qp)] (int r)
        {
            if (r == 1 && alive != nullptr) qp->saveWindowSet (aw->getTextEditorContents ("name"));
        }), true);
    }));
    if (! names.isEmpty())
    {
        juce::PopupMenu del;
        for (auto& name : names)
            del.addItem (name, later ([name] (VisualhzrProcessor& q) { q.deleteWindowSet (name); }));
        m.addSubMenu ("Delete a set", del);
    }
    auto opts = juce::PopupMenu::Options();
    if (target != nullptr) suite::showMenu (m, *target, opts.withTargetComponent (target));
    else                   m.showMenuAsync (opts.withMousePosition());
}

class FloatingPanel::Chrome : public juce::Component,
                              public juce::SettableTooltipClient
{
public:
    explicit Chrome (FloatingPanel& f) : owner (f) {}

    static constexpr int headerH = 20, edge = 6, btn = 20;
    enum { zClose = 100, zPin = 101, zUnstick = 102, zArrange = 103 };

    int zoneAt (juce::Point<int> p) const
    {
        const auto b = owner.body();
        if (! b.contains (p)) return 0;
        const auto x = p.x - b.getX(), y = p.y - b.getY(), w = b.getWidth(), h = b.getHeight();
        if (y < headerH)
        {
            if (x >= w - btn) return zClose;
            if (x >= w - 2 * btn) return zPin;
            if (x >= w - 3 * btn) return zArrange;
            if (grouped() && x >= w - 4 * btn) return zUnstick;
        }
        int z = 0;
        if (x < edge) z |= 1;
        if (x >= w - edge) z |= 2;
        if (y < 3) z |= 4;
        if (y >= h - edge) z |= 8;
        if (x >= w - 14 && y >= h - 14) z = 2 | 8;
        if (z == 0 && y < headerH) z = 16;    // move
        return z;
    }

    bool hitTest (int x, int y) override
    {
        if (! owner.hot && ! active) return false;
        return zoneAt ({ x, y }) != 0;
    }

    bool grouped() const
    {
        return WindowGroupDrag::groupOf (owner, owner.proc.getFloatingWindows()).size() > 1;
    }

    void paint (juce::Graphics& g) override
    {
        if (! (owner.hot || active)) return;
        const auto& t = owner.theme();
        const auto body = owner.body().toFloat();
        auto r = body;

        auto header = r.removeFromTop ((float) headerH);
        g.setColour (t[Role::chassis].withAlpha (0.92f));
        g.fillRect (header);
        g.setColour (t[Role::accent].withAlpha (0.85f));
        g.fillRect (header.getX(), header.getBottom() - 1.0f, header.getWidth(), 1.0f);

        auto hdr = header.reduced (6.0f, 0.0f);
        g.setColour (t[Role::labelDim]);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j)
                g.fillRect (hdr.getX() + (float) j * 4.0f, hdr.getCentreY() - 4.0f + (float) i * 4.0f, 2.0f, 2.0f);
        hdr.removeFromLeft (12.0f);

        const bool isGrouped = grouped();
        auto closeR = header.removeFromRight ((float) btn);
        auto pinR   = header.removeFromRight ((float) btn);
        suite::drawIcon (g, suite::Icon::close, closeR.reduced (4.0f), hover == zClose ? t[Role::accent] : t[Role::labelDim], 1.4f);
        const bool pinned = owner.isAlwaysOnTop();
        suite::drawIcon (g, suite::Icon::pin, pinR.reduced (4.0f), pinned ? t[Role::accent] : (hover == zPin ? t[Role::label] : t[Role::labelDim]), 1.3f);
        auto arrR = header.removeFromRight ((float) btn);
        suite::drawIcon (g, suite::Icon::windows, arrR.reduced (3.5f), hover == zArrange ? t[Role::accent] : t[Role::labelDim], 1.2f);
        if (isGrouped)
        {
            auto unR = header.removeFromRight ((float) btn);
            suite::drawIcon (g, suite::Icon::unlink, unR.reduced (3.5f), hover == zUnstick ? t[Role::accent] : t[Role::label], 1.3f);
        }

        const auto label = owner.spec.name() + (body.getWidth() < 240.0f ? juce::String() : (isGrouped ? "  // grouped" : "  // drag"));
        suite::draw::label (g, label, hdr.withTrimmedRight ((float) btn * 4.0f), t[Role::label], 8.5f, juce::Justification::centredLeft);

        g.setColour (t[Role::accent].withAlpha (0.8f));
        const auto br = body.getBottomRight();
        for (int i = 1; i <= 3; ++i)
            g.drawLine (br.x - 3.0f - (float) i * 3.5f, br.y - 3.0f, br.x - 3.0f, br.y - 3.0f - (float) i * 3.5f, 1.2f);

        g.setColour (t[Role::accent].withAlpha (active ? 0.9f : 0.45f));
        g.drawRect (body, 1.0f);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto z = zoneAt (e.getPosition());
        if (z != hover) { hover = z; repaint(); }
        using MC = juce::MouseCursor;
        auto mc = MC::NormalCursor;
        if (z == 16) mc = MC::DraggingHandCursor;
        else if (z >= 100) mc = MC::PointingHandCursor;
        else if (z == (2 | 8)) mc = MC::BottomRightCornerResizeCursor;
        else if (z & 3) mc = MC::LeftRightResizeCursor;
        else if (z & 12) mc = MC::UpDownResizeCursor;
        setMouseCursor (mc);
        setTooltip (z == zPin ? "Always on top (on: above every other app; off: other apps can come in front)" : z == zClose ? "Put back into the plugin window"
                  : z == zArrange ? "All detached windows: line them up along the top or a side in one click; save and load window sets"
                  : z == zUnstick ? "Unstick: separate this window from the ones it is glued to"
                  : z == 16 ? "Drag: move (with its group).  Shift+drag: only this window.  Alt+drag: no magnet."
                  : (z != 0 && z < 16) ? "Resize (the group follows).  Shift/Ctrl+resize: only this window.  Alt: no magnet."
                            : juce::String());
        owner.updateHover();
    }

    void mouseExit (const juce::MouseEvent&) override   { hover = 0; repaint(); owner.updateHover(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        zone = zoneAt (e.getPosition());
        if (zone >= 100) return;
        active = true;
        startBounds = owner.getBounds();
        startMouse = e.getScreenPosition();
        if (zone == 16)
            group.begin (owner, owner.proc.getFloatingWindows(), startMouse, e.mods.isShiftDown(), e.mods.isAltDown());
        else if (! (e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown()))
            groupResize.begin (owner, owner.proc.getFloatingWindows());     // the group resizes together
        for (auto* w : owner.proc.getFloatingWindows()) if (w != nullptr) w->repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! active) return;
        if (zone == 16) { group.drag (e.getScreenPosition()); return; }

        const auto d = e.getScreenPosition() - startMouse;
        auto r = startBounds;
        if (zone & 1) r.setLeft (startBounds.getX() + d.x);
        if (zone & 2) r.setRight (startBounds.getRight() + d.x);
        if (zone & 4) r.setTop (startBounds.getY() + d.y);
        if (zone & 8) r.setBottom (startBounds.getBottom() + d.y);
        const auto all = owner.proc.getFloatingWindows();
        if (! e.mods.isAltDown())
            r = WindowGroupDrag::snapResize (r, zone, owner, groupResize.isActive() ? groupResize.outsiders (all) : all);
        const auto minSize = minSizeFor (owner.spec.kind) + juce::Point<int> (2 * FloatingPanel::margin, 2 * FloatingPanel::margin);
        if (r.getWidth() >= minSize.x && r.getHeight() >= minSize.y)
        {
            // the group must stay on screen: a size that would push a neighbour off it is refused
            if (groupResize.isActive() && ! groupResize.apply (r)) return;
            owner.setBounds (r);
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (active)
        {
            active = false;
            const bool slid = group.isInserting();
            group.end();
            groupResize.end();
            // nothing ever out of reach, saved where it comes to rest (after the slot-in or settle glide)
            const bool settling = slid || WindowGlider::any();
            juce::Component::SafePointer<FloatingPanel> sp (&owner);
            juce::Timer::callAfterDelay (settling ? 260 : 0, [sp]
            {
                if (sp == nullptr) return;
                WindowGroupDrag::keepGroupsOnScreen (sp->proc.getFloatingWindows());
                sp->proc.saveFloating();
            });
            for (auto* w : owner.proc.getFloatingWindows()) if (w != nullptr) w->repaint();
            repaint();
            return;
        }
        if (! e.mouseWasClicked()) return;
        if (zone == zPin)     owner.setPinned (! owner.isAlwaysOnTop());
        if (zone == zClose)   owner.dockBack();
        if (zone == zUnstick) owner.unstick();
        if (zone == zArrange) showDetachedWindowsMenu (owner.proc, this);
    }

    bool active = false;

private:
    FloatingPanel& owner;
    WindowGroupDrag group;
    GroupResize groupResize;
    int zone = 0, hover = 0;
    juce::Rectangle<int> startBounds;
    juce::Point<int> startMouse;
};

//==============================================================================
//==============================================================================
/** Draws the Boi Burro animals and birds that are out visiting, over the panel's content. */
class FloatingPanel::RoamLayer : public juce::Component
{
public:
    explicit RoamLayer (VisualhzrProcessor& p) : proc (p)   { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        const auto origin = getScreenPosition();
        for (auto& guest : proc.guests)
            if (const auto at = guest.area - origin; at.intersects (g.getClipBounds()))
                g.drawImage (guest.picture, at.toFloat());
    }
    juce::Rectangle<int> showing;           // where they stood in the last picture (this layer's coordinates)

private:
    VisualhzrProcessor& proc;
};

/** With this window's own frame, so that it is painted once for both: the animals that came, moved or left. */
void FloatingPanel::lookForGuests()
{
    if (roamLayer == nullptr || guestsSeen == proc.guestsSerial) return;
    guestsSeen = proc.guestsSerial;
    juce::Rectangle<int> now;
    for (auto& guest : proc.guests)
        if (const auto b = (guest.area - roamLayer->getScreenPosition()).getIntersection (roamLayer->getLocalBounds()); ! b.isEmpty()) now = now.isEmpty() ? b : now.getUnion (b);
    const auto changed = now.isEmpty() ? roamLayer->showing : (roamLayer->showing.isEmpty() ? now : now.getUnion (roamLayer->showing));
    roamLayer->showing = now;
    if (! changed.isEmpty()) roamLayer->repaint (changed);
}

FloatingPanel::FloatingPanel (VisualhzrProcessor& p, const PanelSpec& s, juce::Rectangle<int> screenBounds, bool onTop)
    : spec (s), proc (p)
{
    setLookAndFeel (&lnf);
    setOpaque (false);                     // transparent margin: room for the liquid sides
    setName ("Visualhzr  //  " + spec.name());

    chrome = std::make_unique<Chrome> (*this);
    roamLayer = std::make_unique<RoamLayer> (proc);
    rebuildContent();
    addAndMakeVisible (*roamLayer);
    if (spec.kind != PanelKind::block)
    {
        addAndMakeVisible (rec);
        rec.setAutoHide (true);
        rec.onSizeChanged = [this] { resized(); };
    }
    addAndMakeVisible (*chrome);
    addMouseListener (this, true);

    const auto minSize = minSizeFor (spec.kind) + juce::Point<int> (2 * margin, 2 * margin);
    WindowGroupDrag::setMargin (*this, margin);
    WindowGroupDrag::setMinBody (*this, minSizeFor (spec.kind));
    // never (re)open outside the screen, e.g. saved on a monitor that is not connected any more
    setBounds (WindowGroupDrag::keepOnScreen (screenBounds.withSize (juce::jmax (minSize.x, screenBounds.getWidth()),
                                                                      juce::jmax (minSize.y, screenBounds.getHeight())), margin));

    // borderless + per-pixel transparency: only the display (and its liquid sides) is visible
    int styleFlags = juce::ComponentPeer::windowIsSemiTransparent;
   #if JUCE_WINDOWS
    styleFlags |= juce::ComponentPeer::windowIsTemporary;    // no taskbar button for every little monitor
   #endif
    addToDesktop (styleFlags);
   #if JUCE_WINDOWS
    // Windows: per-pixel transparent windows go through JUCE's long-standing software path.
    // Its Direct2D path for such windows made near-black areas see-through (screens looked
    // the colour of whatever was behind the window).
    if (auto* peer = getPeer())
    {
        const auto sw = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");
        if (sw >= 0 && peer->getCurrentRenderingEngine() != sw)
            peer->setCurrentRenderingEngine (sw);
    }
   #endif
    setAlwaysOnTop (onTop);              // the pin: above other apps, or an ordinary window
    ghost.apply();                       // see-through mode may already be on
    setVisible (true);
    vblank = std::make_unique<juce::VBlankAttachment> (this, [this] (double seconds) { onFrame (1000.0 * seconds); });
}

FloatingPanel::~FloatingPanel()
{
    vblank.reset();
    juce::Desktop::getInstance().getAnimator().cancelAnimation (this, false);
    WindowGlider::cancel (this);
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void FloatingPanel::rebuildContent()
{
    if (content.component != nullptr) removeChildComponent (content.component.get());
    content = createPanelContent (spec, proc);
    addAndMakeVisible (*content.component);
    content.component->toBack();

    if (auto* d = content.display)
    {
        d->extendMenu = [this] (juce::PopupMenu& m)
        {
            m.addSeparator();
            m.addItem ("Always on top", true, isAlwaysOnTop(), [this] { setPinned (! isAlwaysOnTop()); });
            m.addItem ("Unstick from the group", true, false, [this] { unstick(); });
            m.addItem ("Put back into the plugin window", [this] { dockBack(); });
        };
        d->onSwitch = [this] (ViewType v)
        {
            juce::Component::SafePointer<FloatingPanel> sp (this);
            juce::MessageManager::callAsync ([sp, v]
            {
                if (sp == nullptr) return;
                sp->spec.type = (int) v;
                sp->setName ("Visualhzr  //  " + sp->spec.name());
                sp->rebuildContent();
                sp->resized();
                sp->proc.saveFloating();
            });
        };
    }
    else
    {
        auto menu = [this]
        {
            juce::PopupMenu m;
            m.addItem ("Always on top", true, isAlwaysOnTop(), [this] { setPinned (! isAlwaysOnTop()); });
            m.addItem ("Unstick from the group", [this] { unstick(); });
            m.addItem ("Put back into the plugin window", [this] { dockBack(); });
            suite::showMenu (m, *this, juce::PopupMenu::Options().withMousePosition());
        };
        if (auto* l = dynamic_cast<LevelsPanel*> (content.component.get())) l->onContextMenu = menu;
        if (auto* b = dynamic_cast<MeterBlock*> (content.component.get()))  b->onContextMenu = menu;
    }
}

bool FloatingPanel::hitTest (int x, int y)
{
    return body().contains (x, y);         // the transparent margin lets clicks through
}

void FloatingPanel::paint (juce::Graphics& g)
{
    paintStart = juce::Time::getMillisecondCounterHiRes();
    const auto& t = theme();
    juce::Graphics::ScopedSaveState state (g);
    // (behind a display's glass nothing of it can be seen: with a large window, another whole picture a frame)
    if (spec.kind == PanelKind::display && content.component != nullptr)
        g.excludeClipRegion (body().reduced (juce::roundToInt (juce::jmax (t.cornerRadius, t.chamfer)) + 8));
    // soft shadow around the body (the window itself has no frame), kept as a picture
    frame.draw (g, getLocalBounds().toFloat(), *this, [&] (juce::Graphics& fg)
    {
        juce::DropShadow (juce::Colours::black.withAlpha (0.45f), margin, { 0, 2 }).drawForRectangle (fg, body());
        fg.setColour (t[Role::chassis]);
        fg.fillPath (suite::draw::shape (body().toFloat(), t));
    });
    proc.liquid.paint (g, *this, t);      // the liquid sides, in the margin
}

void FloatingPanel::paintOverChildren (juce::Graphics&)
{
    // (what it takes decides which refreshes of the screen are whose; handing the window over takes a little too)
    pacer.painted (juce::Time::getMillisecondCounterHiRes() - paintStart + 0.15);
}

void FloatingPanel::themeChanged()
{
    frame.invalidate();
    repaint();
}

void FloatingPanel::updateHover()
{
    const bool h = isMouseOver (true) || (chrome != nullptr && chrome->active);
    if (h != hot)
    {
        hot = h;
        if (chrome) chrome->repaint();
    }
    // the REC button only shows up when the mouse is in its corner
    rec.trackMouse (h ? std::optional<juce::Point<int>> (getMouseXYRelative()) : std::nullopt);
}

void FloatingPanel::updateRecLeader()
{
    // a group of windows has one REC button: on its right-most (then top-most) monitor
    if (spec.kind == PanelKind::block) return;
    const auto group = WindowGroupDrag::groupOf (*this, proc.getFloatingWindows());
    const FloatingPanel* leader = nullptr;
    juce::Rectangle<int> lb;
    for (auto* c : group)
        if (auto* fp = dynamic_cast<FloatingPanel*> (c); fp != nullptr && fp->spec.kind != PanelKind::block)
        {
            const auto b = WindowGroupDrag::bodyOf (*fp);
            if (leader == nullptr || b.getRight() > lb.getRight() || (b.getRight() == lb.getRight() && b.getY() < lb.getY()))
            { leader = fp; lb = b; }
        }
    const bool show = leader == nullptr || leader == this || (proc.recorder.isRecording() && proc.recorder.lastClipOwner == &rec);
    if (rec.isVisible() != show) rec.setVisible (show);
}

void FloatingPanel::onFrame (double refreshMs)
{
    WindowGlider::step();               // window glides move with the screen's refresh
    if ((++recCheck & 15) == 0) updateRecLeader();
    if ((recCheck & 31) == 7) syncPinWithGroup();
    // pinned windows stay above every other app: asserted again twice a second (another app that makes
    // itself topmost later - a video player, an overlay - would otherwise stay over it)
    if ((recCheck & 31) == 16 && isAlwaysOnTop()) ghost::keepOnTop (*this);
    // about once a second (one window does it for all): every group back inside a screen if
    // anything pushed it out (a monitor unplugged, the OS moving windows...), never mid-drag
    if ((recCheck & 63) == 32)
    {
        const auto all = proc.getFloatingWindows();
        const bool busy = juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()
                       || juce::Desktop::getInstance().getAnimator().isAnimating() || WindowGlider::any();
        if (! busy && ! all.empty() && all.front() == this)
            WindowGroupDrag::keepGroupsOnScreen (all);
    }
    proc.liquid.update (proc.getLiquidWindows());
    const bool liquidMoving = proc.liquid.isAnimating (this);
    pacer.follow (*this);
    // (moving liquid keeps the full rate, also at the 30 fps setting; without sound the window goes on at the same
    // pace, and each display decides whether it has something new to show)
    if (! pacer.due (refreshMs, sight.rate (*this, proc.settings.getInt (id::fps) <= 30 && ! liquidMoving ? 30.0 : 60.0))) return;
    if (liquidMoving || liquidWasMoving) repaint();   // keep the liquid smooth (and clear it when done)
    liquidWasMoving = liquidMoving;
    ++frameIndex;
    proc.analyzer.tick();
    if (content.frame) content.frame (frameIndex % 2 == 0);
    lookForGuests();
}

void FloatingPanel::dockBack()
{
    juce::Component::SafePointer<FloatingPanel> sp (this);
    auto* p = &proc;
    juce::MessageManager::callAsync ([sp, p] { if (sp != nullptr) p->dockPanel (sp.getComponent()); });
}

void FloatingPanel::unstick()
{
    const auto target = WindowGroupDrag::unstuckBounds (*this, proc.getFloatingWindows());
    if (target == getBounds()) return;
    // a short glide away: the liquid bridge stretches and snaps
    WindowGlider::glide (this, target, 280.0);
}

void FloatingPanel::setPinned (bool onTop)
{
    // a group of windows is pinned (always on top) or not as a whole: no member left behind another app
    for (auto* c : WindowGroupDrag::groupOf (*this, proc.getFloatingWindows()))
        if (auto* fp = dynamic_cast<FloatingPanel*> (c))
        {
            fp->setAlwaysOnTop (onTop);
            if (fp->chrome) fp->chrome->repaint();
        }
    proc.saveFloating();
}

void FloatingPanel::syncPinWithGroup()
{
    // a window joining a pinned group gets pinned too
    if (isAlwaysOnTop()) return;
    for (auto* c : WindowGroupDrag::groupOf (*this, proc.getFloatingWindows()))
        if (c != this && c->isAlwaysOnTop() && dynamic_cast<FloatingPanel*> (c) != nullptr)
        {
            setAlwaysOnTop (true);
            if (chrome) chrome->repaint();
            proc.saveFloating();
            return;
        }
}

void FloatingPanel::moved()   { proc.saveFloating(); }

void FloatingPanel::resized()
{
    const auto b = body();
    if (content.component != nullptr) content.component->setBounds (b);
    if (roamLayer) roamLayer->setBounds (b);
    const auto w = rec.getPreferredWidth();
    rec.setBounds (b.getRight() - w - 8, b.getY() + Chrome::headerH + 4, w, 24);
    if (chrome) chrome->setBounds (getLocalBounds());
    proc.saveFloating();
}

} // namespace visualhzr
