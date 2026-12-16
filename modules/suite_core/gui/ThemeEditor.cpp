namespace suite
{

//==============================================================================
namespace
{
    /** ColourSelector wrapper that reports every change (live editing). */
    class ColourPopup : public juce::Component, private juce::ChangeListener
    {
    public:
        ColourPopup (juce::Colour initial, std::function<void (juce::Colour)> cb) : callback (std::move (cb))
        {
            selector.setCurrentColour (initial, juce::dontSendNotification);
            selector.addChangeListener (this);
            addAndMakeVisible (selector);
            setSize (250, 290);
        }
        ~ColourPopup() override   { selector.removeChangeListener (this); }
        void resized() override   { selector.setBounds (getLocalBounds()); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            if (callback) callback (selector.getCurrentColour().withAlpha (1.0f));
        }

        juce::ColourSelector selector { juce::ColourSelector::showColourAtTop
                                      | juce::ColourSelector::editableColour
                                      | juce::ColourSelector::showSliders
                                      | juce::ColourSelector::showColourspace };
        std::function<void (juce::Colour)> callback;
    };
}

//==============================================================================
namespace detail
{
    /** Small pictures of each theme's Art scene for the preset cards, made once and kept while
        any card is alive (shared): rendered by the CPU with a few frames of simulated music. */
    struct ThemeThumbCache
    {
        std::map<juce::String, juce::Image> images;

        juce::Image get (const Theme& t, int w, int h)
        {
            juce::String key = t.name + "|" + juce::String (w) + "x" + juce::String (h) + "|" + juce::String (t.artKind());
            for (auto c : t.colours) key << "|" << juce::String::toHexString ((int) c.getARGB());
            if (auto it = images.find (key); it != images.end()) return it->second;

            // drawn on a big canvas, then reduced: a miniature of the real Art (labels stay small)
            const float up = juce::jmax (1.0f, 360.0f / (float) juce::jmax (1, w));
            const int bw = juce::roundToInt ((float) w * up), bh = juce::roundToInt ((float) h * up);
            juce::Image img (juce::Image::RGB, juce::jmax (1, bw), juce::jmax (1, bh), true, juce::SoftwareImageType());
            scene::State st;
            st.softwareImages = true;
            scene::Input in;
            in.silent = false;
            in.level = 0.65f; in.low = 0.75f; in.mid = 0.5f; in.high = 0.45f;
            for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = 0.78f - 0.45f * (float) b / 24.0f + 0.15f * std::sin ((float) b * 1.3f);
            for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = 0.7f * std::sin ((float) k * 0.4f);
            for (size_t k = 0; k < in.left.size(); ++k) { in.left[k] = 0.7f * std::sin ((float) k * 0.15f); in.right[k] = 0.6f * std::sin ((float) k * 0.1f + 0.6f); }
            in.vuL = -6.0f; in.vuR = -7.0f;
            const auto area = img.getBounds().toFloat();
            for (int f = 0; f < 24; ++f)          // let the scene settle (smoothing, things in motion)
            {
                in.seconds = 12.0 + f / 30.0;
                in.beat = (f % 12 == 0) ? 1.0f : in.beat * 0.8f;
                juce::Graphics g (img);
                scene::paint (g, area, t, in, st, t.artKind(), false, true);
            }
            auto small = img.rescaled (juce::jmax (1, w), juce::jmax (1, h), juce::Graphics::highResamplingQuality);
            images[key] = small;
            return small;
        }
    };
}

class ThemeEditor::PresetCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    PresetCard (Theme t, bool user) : preview (std::move (t)), isUser (user)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (isUser ? "Click to apply. Right-click to delete." : "Click to apply this theme");
    }

    std::function<void (const Theme&)> onPick;
    std::function<void (const Theme&)> onDelete;
    bool active = false;

    void paint (juce::Graphics& g) override
    {
        const auto& p = preview;
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        auto nameArea = r.removeFromBottom (15.0f);

        g.setColour (p[Role::chassis]);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (active ? p[Role::accent] : (hover ? p[Role::label].withAlpha (0.5f) : p[Role::chassisEdge]));
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, active ? 2.0f : 1.0f);

        auto scr = r.reduced (6.0f, 6.0f).withTrimmedBottom (6.0f);
        g.setColour (p[Role::screen]);
        g.fillRoundedRectangle (scr, 3.0f);
        {
            // a picture of the theme: its own Art scene
            const float k = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));
            const auto img = thumbs->get (p, juce::roundToInt (scr.getWidth() * k), juce::roundToInt (scr.getHeight() * k));
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path clip;
            clip.addRoundedRectangle (scr, 3.0f);
            g.reduceClipRegion (clip);
            g.drawImage (img, scr);
        }

        // tiny meter strip with the meter gradient + accent dot
        auto strip = r.removeFromBottom (5.0f).reduced (6.0f, 1.0f);
        g.setGradientFill (juce::ColourGradient::horizontal (p[Role::meterLow], strip.getX(), p[Role::meterHigh], strip.getRight()));
        g.fillRect (strip);

        draw::label (g, p.name, nameArea, active ? theme()[Role::label] : theme()[Role::labelDim], 9.5f,
                     juce::Justification::centred, active);
        if (isUser)
            draw::label (g, "user", getLocalBounds().toFloat().reduced (9.0f, 5.0f).removeFromTop (9.0f),
                         p[Role::labelDim], 7.5f, juce::Justification::topRight, false);
    }

    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  repaint(); }
    void mouseExit  (const juce::MouseEvent&) override  { hover = false; repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (! isUser) return;
            juce::PopupMenu m;
            m.addItem ("Apply", [this] { if (onPick) onPick (preview); });
            m.addItem ("Delete \"" + preview.name + "\"", [this] { if (onDelete) onDelete (preview); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
            return;
        }
        if (e.mouseWasClicked() && onPick) onPick (preview);
    }

private:
    const Theme& theme() const { return manager->current(); }
    juce::SharedResourcePointer<ThemeManager> manager;
    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    Theme preview;
    bool isUser = false, hover = false;
};

//==============================================================================
class ThemeEditor::ColourRow : public juce::Component, public juce::SettableTooltipClient
{
public:
    ColourRow (Role r) : role (r)
    {
        setTooltip (getRoleInfo (r).help);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void (ColourRow&)> onClick;
    Role role;

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->current();
        auto r = getLocalBounds().toFloat().reduced (2.0f, 1.0f);
        if (hover)
        {
            g.setColour (t[Role::label].withAlpha (0.06f));
            g.fillRoundedRectangle (r, 4.0f);
        }

        auto sw = r.removeFromLeft (r.getHeight()).reduced (3.0f);
        g.setColour (t[role]);
        g.fillRoundedRectangle (sw, 3.0f);
        g.setColour (t[Role::chassisEdge]);
        g.drawRoundedRectangle (sw, 3.0f, 1.0f);

        r.removeFromLeft (8.0f);
        g.setColour (t[Role::label]);
        g.setFont (mono (12.0f));
        g.drawText (getRoleInfo (role).label, r, juce::Justification::centredLeft);
        g.setColour (t[Role::labelDim]);
        g.drawText ("#" + t[role].toDisplayString (false), r.withTrimmedRight (4.0f), juce::Justification::centredRight);
    }

    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  repaint(); }
    void mouseExit  (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp    (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick (*this); }

private:
    juce::SharedResourcePointer<ThemeManager> manager;
    bool hover = false;
};

//==============================================================================
class ThemeEditor::Content : public juce::Component
{
public:
    explicit Content (ThemeEditor& o) : owner (o)
    {
        auto setupSlider = [this] (juce::Slider& s, double lo, double hi, double step, const juce::String& tip)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s.setRange (lo, hi, step);
            s.setTooltip (tip);
            s.onValueChange = [this] { pushStyle(); };
            addAndMakeVisible (s);
        };
        setupSlider (glow,        0.0, 1.0,  0.01, "Bloom around every trace");
        setupSlider (width,       0.5, 4.0,  0.05, "Thickness of the beam");
        setupSlider (persistence, 0.0, 0.95, 0.01, "Phosphor afterglow on the X-Y display");
        setupSlider (corner,      0.0, 16.0, 0.5,  "Roundness of panels and displays");
        setupSlider (grit,        0.0, 1.0,  0.01, "Grain, scratches and dust: from clean to well-worn");
        setupSlider (chamfer,     0.0, 16.0, 0.5,  "Cut corners (futuristic). 0 = rounded corners");

        surface.addItemList ({ "Plain", "Brushed metal", "Glossy plastic", "Frosted glass", "Comic ink (paper)", "Wood planks" }, 1);
        surface.setTooltip ("Material of the body and panels");
        surface.onChange = [this] { pushStyle(); };
        addAndMakeVisible (surface);
        background.addItemList ({ "HUD grid", "Light towers", "Clean", "Cockpit HUD" }, 1);
        background.setTooltip ("What is drawn behind the panels");
        background.onChange = [this] { pushStyle(); };
        addAndMakeVisible (background);
        sceneBox.addItemList (scene::names(), 1);
        sceneBox.setTooltip ("Living artwork that reacts to the music: behind the panels and in the Art monitor (+ > Art)");
        sceneBox.onChange = [this] { pushStyle(); };
        addAndMakeVisible (sceneBox);
        artBox.addItemList (scene::names(), 1);
        artBox.setTooltip ("What the Art monitor shows (+ > Art) when the theme has no scene behind the panels");
        artBox.onChange = [this] { pushStyle(); };
        addAndMakeVisible (artBox);
        for (auto* b : { &lcd, &grat, &mascot })
        {
            b->onClick = [this] { pushStyle(); };
            addAndMakeVisible (b);
        }
        lcd.setButtonText ("LCD numbers");
        lcd.setTooltip ("Big readouts as 7-segment display digits");
        grat.setButtonText ("Scope graticule");
        grat.setTooltip ("Oscilloscope-style divisions and minor ticks on the scope and X-Y displays");
        mascot.setButtonText ("Dolphin");
        mascot.setTooltip ("A dolphin swims across the displays while there is no sound");

        hud.setButtonText ("HUD marks");
        hud.setTooltip ("Corner brackets and tick marks on panels and displays");
        hud.onClick = [this] { pushStyle(); };
        addAndMakeVisible (hud);

        scan.setButtonText ("CRT scanlines");
        scan.onClick = [this] { pushStyle(); };
        addAndMakeVisible (scan);

        lightBody.setButtonText ("Light body");
        lightBody.setTooltip ("Used by ONE COLOUR: light (cream) or dark chassis");
        addAndMakeVisible (lightBody);

        oneColour.setTooltip ("Pick a single colour and get a complete, legible theme built around it");
        oneColour.onClick = [this]
        {
            owner.openColourPicker (manager->current()[Role::accent], oneColour.getScreenBounds(), [this] (juce::Colour c)
            {
                auto t = Theme::derivedFrom (c, lightBody.getToggleState(), "Custom");
                t.glow = manager->current().glow; t.beamWidth = manager->current().beamWidth;
                t.persistence = manager->current().persistence; t.cornerRadius = manager->current().cornerRadius;
                t.scanlines = manager->current().scanlines;
                t.grit = manager->current().grit; t.chamfer = manager->current().chamfer; t.hud = manager->current().hud;
                t.face = manager->current().face; t.segment = manager->current().segment; t.graticule = manager->current().graticule;
                t.backdrop = manager->current().backdrop; t.mascot = manager->current().mascot;
                t.scene = manager->current().scene; t.art = manager->current().art;
                manager->setCurrent (t);
            });
        };
        addAndMakeVisible (oneColour);

        for (int i = 0; i < numRoles; ++i)
        {
            auto* row = rows.add (new ColourRow ((Role) i));
            row->onClick = [this] (ColourRow& rw)
            {
                const auto role = rw.role;
                owner.openColourPicker (manager->current()[role], rw.getScreenBounds(), [this, role] (juce::Colour c)
                {
                    auto t = manager->current();
                    t[role] = c;
                    if (t.isFactory) { t.isFactory = false; t.name = t.name + " edit"; }
                    manager->setCurrent (t);
                });
            };
            addAndMakeVisible (row);
        }

        rebuildPresets();
        syncFromTheme();
    }

    void rebuildPresets()
    {
        for (auto* c : cards) removeChildComponent (c);
        cards.clear();

        auto factory = Theme::factoryPresets();
        auto user = manager->getUserThemes();
        auto add = [this] (const Theme& t, bool isUser)
        {
            auto* card = cards.add (new PresetCard (t, isUser));
            card->onPick = [this] (const Theme& th) { manager->setCurrent (th); };
            card->onDelete = [this] (const Theme& th)
            {
                manager->deleteUserTheme (th.name);
                juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ThemeEditor> (&owner)] { if (sp) sp->rebuild(); });
            };
            addAndMakeVisible (card);
        };
        for (auto& t : factory) add (t, false);
        for (auto& t : user)    add (t, true);
        resized();
    }

    void syncFromTheme()
    {
        const auto& t = manager->current();
        glow.setValue (t.glow, juce::dontSendNotification);
        width.setValue (t.beamWidth, juce::dontSendNotification);
        persistence.setValue (t.persistence, juce::dontSendNotification);
        corner.setValue (t.cornerRadius, juce::dontSendNotification);
        scan.setToggleState (t.scanlines, juce::dontSendNotification);
        grit.setValue (t.grit, juce::dontSendNotification);
        chamfer.setValue (t.chamfer, juce::dontSendNotification);
        hud.setToggleState (t.hud, juce::dontSendNotification);
        surface.setSelectedItemIndex (t.face, juce::dontSendNotification);
        background.setSelectedItemIndex (t.backdrop, juce::dontSendNotification);
        sceneBox.setSelectedItemIndex (t.scene, juce::dontSendNotification);
        artBox.setSelectedItemIndex (t.art, juce::dontSendNotification);
        lcd.setToggleState (t.segment, juce::dontSendNotification);
        grat.setToggleState (t.graticule, juce::dontSendNotification);
        mascot.setToggleState (t.mascot == 1, juce::dontSendNotification);
        lightBody.setToggleState (t.isLightChassis(), juce::dontSendNotification);

        for (int i = 0; i < cards.size(); ++i)
        {
            cards[i]->active = false;
        }
        // highlight the card whose content matches the current theme
        auto all = manager->getAllThemes();
        for (int i = 0; i < cards.size() && i < (int) all.size(); ++i)
            cards[i]->active = (all[(size_t) i].colours == t.colours && all[(size_t) i].name == t.name);

        for (auto* c : cards) c->repaint();
        for (auto* r : rows)  r->repaint();
        repaint();
    }

    int layoutHeight (int w)
    {
        // must mirror resized()
        const int cols = 3;
        const int cardRows = (cards.size() + cols - 1) / cols;
        juce::ignoreUnused (w);
        return 26 + cardRows * 64 + 12 + 26 + 30 + 12 + 26 + rows.size() * 24 + (4 * 14) + 12 + 26 + 5 * 30 + 20;
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 0);
        int y = 0;

        sections.clear();
        auto section = [&] (const juce::String& title)
        {
            sections.push_back ({ title, juce::Rectangle<int> (r.getX(), y, r.getWidth(), 26) });
            y += 26;
        };

        section ("Presets");
        const int cols = 3, gap = 6;
        const int cw = (r.getWidth() - gap * (cols - 1)) / cols;
        for (int i = 0; i < cards.size(); ++i)
            cards[i]->setBounds (r.getX() + (i % cols) * (cw + gap), y + (i / cols) * 64, cw, 60);
        y += ((cards.size() + cols - 1) / cols) * 64 + 12;

        section ("Build from one colour");
        oneColour.setBounds (r.getX(), y, r.getWidth() / 2 - 4, 26);
        lightBody.setBounds (r.getX() + r.getWidth() / 2 + 4, y, r.getWidth() / 2 - 4, 26);
        y += 30 + 12;

        section ("Colours");
        juce::String lastGroup;
        for (auto* row : rows)
        {
            const juce::String group = getRoleInfo (row->role).group;
            if (group != lastGroup && lastGroup.isNotEmpty())
            {
                groupLabels.set (group, y);
                y += 14;
            }
            else if (lastGroup.isEmpty())
            {
                groupLabels.set (group, y);
                y += 14;
            }
            lastGroup = group;
            row->setBounds (r.getX(), y, r.getWidth(), 24);
            y += 24;
        }
        y += 12;

        section ("Style");
        auto styleRow = [&] (juce::Component& c, const juce::String& name)
        {
            styleLabels.set (name, y);
            c.setBounds (r.getX() + 96, y, r.getWidth() - 96, 26);
            y += 30;
        };
        styleRow (glow, "Glow");
        styleRow (width, "Beam");
        styleRow (persistence, "Afterglow");
        styleRow (corner, "Roundness");
        styleRow (grit, "Grit");
        styleRow (chamfer, "Cut corners");
        styleRow (surface, "Surface");
        styleRow (background, "Background");
        styleRow (sceneBox, "Scene");
        styleRow (artBox, "Art");
        scan.setBounds (r.getX(), y, r.getWidth() / 2, 26);
        hud.setBounds (r.getX() + r.getWidth() / 2, y, r.getWidth() / 2, 26);
        y += 30;
        lcd.setBounds (r.getX(), y, r.getWidth() / 2, 26);
        grat.setBounds (r.getX() + r.getWidth() / 2, y, r.getWidth() / 2, 26);
        y += 30;
        mascot.setBounds (r.getX(), y, r.getWidth() / 2, 26);
        y += 30;

        if (getHeight() < y + 20) setSize (getWidth(), y + 20);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->current();
        for (auto& s : sections)
        {
            draw::label (g, s.title, s.area.toFloat(), t[Role::labelDim], 10.0f, juce::Justification::centredLeft);
            g.setColour (t[Role::chassisEdge].withAlpha (0.6f));
            g.fillRect (s.area.toFloat().withTop ((float) s.area.getBottom() - 4.0f).withHeight (1.0f)
                           .withTrimmedLeft (textWidth (labelFont (10.0f), s.title.toUpperCase()) + 10.0f));
        }
        for (auto it = groupLabels.begin(); it != groupLabels.end(); ++it)
            draw::label (g, it.getKey(), juce::Rectangle<float> (14.0f, (float) it.getValue(), 200.0f, 14.0f),
                         t[Role::labelDim].withAlpha (0.7f), 8.5f, juce::Justification::centredLeft, false);
        for (auto it = styleLabels.begin(); it != styleLabels.end(); ++it)
        {
            g.setColour (t[Role::label]);
            g.setFont (mono (12.0f));
            g.drawText (it.getKey(), juce::Rectangle<int> (14, it.getValue(), 90, 26), juce::Justification::centredLeft);
        }
    }

private:
    void pushStyle()
    {
        auto t = manager->current();
        t.glow = (float) glow.getValue();
        t.beamWidth = (float) width.getValue();
        t.persistence = (float) persistence.getValue();
        t.cornerRadius = (float) corner.getValue();
        t.scanlines = scan.getToggleState();
        t.grit = (float) grit.getValue();
        t.chamfer = (float) chamfer.getValue();
        t.hud = hud.getToggleState();
        t.face = juce::jmax (0, surface.getSelectedItemIndex());
        t.backdrop = juce::jmax (0, background.getSelectedItemIndex());
        t.scene = juce::jmax (0, sceneBox.getSelectedItemIndex());
        t.art = juce::jmax (0, artBox.getSelectedItemIndex());
        t.segment = lcd.getToggleState();
        t.graticule = grat.getToggleState();
        t.mascot = mascot.getToggleState() ? 1 : 0;
        manager->setCurrent (t);
    }

    struct Section { juce::String title; juce::Rectangle<int> area; };

    ThemeEditor& owner;
    juce::SharedResourcePointer<ThemeManager> manager;
    juce::OwnedArray<PresetCard> cards;
    juce::OwnedArray<ColourRow> rows;
    juce::Slider glow, width, persistence, corner, grit, chamfer;
    juce::ToggleButton scan, lightBody, hud, lcd, grat, mascot;
    juce::ComboBox surface, background, sceneBox, artBox;
    juce::TextButton oneColour { "ONE COLOUR" };
    std::vector<Section> sections;
    juce::HashMap<juce::String, int> groupLabels, styleLabels;
};

//==============================================================================
ThemeEditor::ThemeEditor()
{
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    content = std::make_unique<Content> (*this);
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (6);
    addAndMakeVisible (viewport);

    nameField.setFont (mono (12.0f));
    nameField.setTooltip ("Name used when saving this theme");
    nameField.setText (theme().name, false);
    nameField.setIndents (6, 5);
    addAndMakeVisible (nameField);

    saveButton.setTooltip ("Save as a user theme (available in every plugin of the suite)");
    saveButton.onClick = [this]
    {
        auto t = theme();
        t.name = nameField.getText().trim().isEmpty() ? juce::String ("My theme") : nameField.getText().trim();
        themeManager().saveUserTheme (t);
        rebuild();
    };
    importButton.setTooltip ("Load a theme file (.json)");
    importButton.onClick = [this] { doImport(); };
    exportButton.setTooltip ("Save the current theme to a file to share it");
    exportButton.onClick = [this] { doExport(); };
    deleteButton.setTooltip ("Delete this user theme");
    deleteButton.onClick = [this]
    {
        themeManager().deleteUserTheme (theme().name);
        themeManager().setCurrent (Theme::defaultTheme());
        rebuild();
    };

    for (auto* b : { &saveButton, &importButton, &exportButton, &deleteButton })
        addAndMakeVisible (b);

    themeChanged();
}

ThemeEditor::~ThemeEditor() = default;

void ThemeEditor::rebuild()
{
    content->rebuildPresets();
    content->syncFromTheme();
    resized();
}

void ThemeEditor::themeChanged()
{
    const auto count = (int) themeManager().getAllThemes().size();
    if (count != lastThemeCount)
    {
        lastThemeCount = count;
        content->rebuildPresets();
    }
    content->syncFromTheme();

    if (! nameField.hasKeyboardFocus (true))
        nameField.setText (theme().name, false);

    bool isUser = false;
    for (auto& t : themeManager().getUserThemes())
        if (t.name == theme().name) isUser = true;
    deleteButton.setEnabled (isUser);

    nameField.applyColourToAllText (theme()[Role::label]);
    repaint();
}

void ThemeEditor::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();

    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (r.removeFromLeft (6.0f));
    draw::chassis (g, r, t);
    g.setColour (t[Role::chassisEdge]);
    g.fillRect (r.getX(), r.getY(), 1.0f, r.getHeight());

    auto header = r.removeFromTop (44.0f).reduced (14.0f, 0.0f);
    draw::label (g, "Theme", header, t[Role::label], 13.0f);
    g.setColour (t[Role::chassisEdge]);
    g.fillRect (r.getX(), r.getY(), r.getWidth(), 1.0f);
    g.fillRect (r.getX(), (float) getHeight() - 86.0f, r.getWidth(), 1.0f);
}

void ThemeEditor::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (6);
    auto header = r.removeFromTop (44);
    closeButton.setBounds (header.removeFromRight (44).reduced (10));

    auto footer = r.removeFromBottom (86).reduced (14, 10);
    auto row1 = footer.removeFromTop (28);
    saveButton.setBounds (row1.removeFromRight (70));
    row1.removeFromRight (6);
    nameField.setBounds (row1);
    footer.removeFromTop (8);
    const int bw = (footer.getWidth() - 12) / 3;
    importButton.setBounds (footer.removeFromLeft (bw));
    footer.removeFromLeft (6);
    exportButton.setBounds (footer.removeFromLeft (bw));
    footer.removeFromLeft (6);
    deleteButton.setBounds (footer);

    viewport.setBounds (r.withTrimmedTop (6));
    content->setSize (viewport.getMaximumVisibleWidth(), 10);
    content->resized();
}

void ThemeEditor::openColourPicker (juce::Colour initial, juce::Rectangle<int> screenArea, std::function<void (juce::Colour)> onChange)
{
    auto* top = getTopLevelComponent();
    auto popup = std::make_unique<ColourPopup> (initial, std::move (onChange));
    juce::CallOutBox::launchAsynchronously (std::move (popup), top->getLocalArea (nullptr, screenArea), top);
}

void ThemeEditor::doImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import theme", themeManager().getThemesFolder(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [sp = juce::Component::SafePointer<ThemeEditor> (this)] (const juce::FileChooser& fc)
    {
        if (sp == nullptr || fc.getResult() == juce::File()) return;
        if (auto t = sp->themeManager().importTheme (fc.getResult()))
            sp->rebuild();
    });
}

void ThemeEditor::doExport()
{
    const auto t = theme();
    chooser = std::make_unique<juce::FileChooser> ("Export theme",
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                                                       .getChildFile (juce::File::createLegalFileName (t.name) + ".json"),
                                                   "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [sp = juce::Component::SafePointer<ThemeEditor> (this), t] (const juce::FileChooser& fc)
    {
        if (sp == nullptr || fc.getResult() == juce::File()) return;
        sp->themeManager().exportTheme (t, fc.getResult().withFileExtension ("json"));
    });
}

} // namespace suite
