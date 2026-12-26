namespace suite
{

/** The theme that was on, as an earlier version kept it: one of ours that has changed since comes back as it is now.
    (Only if it still has exactly the colours it had then: anything else is the user's own.) */
static Theme broughtUpToDate (const Theme& kept)
{
    struct Before { const char* name; const char* now; std::array<juce::uint32, (size_t) numRoles> colours; };
    static const Before before[] = {
        { "Tower Boot", "OG Towers", { 0x05070F, 0x1A2140, 0x02040C, 0x0F1838, 0xDFE8FF, 0x6A7499, 0x9FB8FF, 0x8FB7FF, 0xC9A7FF, 0x3D7BFF, 0x6FE0FF, 0xFFD36A, 0xFF4F6D, 0x2B5CFF, 0x8FB7FF, 0xFF4F6D } },
        { "Signal", "Signal", { 0x000000, 0xFFFFFF, 0x000000, 0x3A3A3A, 0xFFFFFF, 0xC4C4C4, 0xFFFFFF, 0xFFFF00, 0x00FFFF, 0xFFFF00, 0x00FF66, 0xFFAA00, 0xFF3355, 0x00FF66, 0xFFFF00, 0xFF3355 } },
        { "Rust", "Rust", { 0x1A1512, 0x3A2C22, 0x0C0907, 0x2A1D14, 0xE8D7C3, 0x8C7560, 0xD9A066, 0xFF9A3D, 0x61C0B5, 0xFF4E1A, 0x9BCB5C, 0xFFC247, 0xFF3D2E, 0xB8742E, 0xFFB347, 0xFF3D2E } },
        { "Grime", "Grime", { 0x141618, 0x2D3236, 0x0A0C0D, 0x1B2226, 0xCFD2C8, 0x6E756F, 0x9DB5A2, 0xE4FF5E, 0x3ED6C8, 0xFF5F1F, 0x8FD14F, 0xFFB000, 0xFF3B30, 0x6FBF4A, 0xE4FF5E, 0xFF3B30 } } };
    for (auto& [name, now, colours] : before)
        if (kept.name == name)
        {
            bool same = true;
            for (size_t i = 0; i < colours.size(); ++i) same = same && (kept.colours[i].getARGB() & 0xffffffu) == colours[i];
            if (same) for (auto& f : Theme::factoryPresets()) if (f.name == now) return f;
        }
    return kept;
}

ThemeManager::ThemeManager (juce::File dataFolder) : folder (std::move (dataFolder))
{
    theme = Theme::defaultTheme();

    const auto file = getCurrentThemeFile();
    if (file.existsAsFile())
    {
        theme = broughtUpToDate (Theme::fromJson (file.loadFileAsString(), theme));
        lastKnownFileTime = file.getLastModificationTime();
    }

    startTimer (250);
}

ThemeManager::~ThemeManager()
{
    stopTimer();
    if (dirty) writeCurrentToDisk();
}

juce::File ThemeManager::getDataFolder() const
{
    if (folder != juce::File()) return folder;
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile (SUITE_DATA_FOLDER_NAME);
}

juce::File ThemeManager::getThemesFolder() const     { return getDataFolder().getChildFile ("Themes"); }
juce::File ThemeManager::getCurrentThemeFile() const { return getDataFolder().getChildFile ("current-theme.json"); }

juce::PropertiesFile& ThemeManager::getSuiteSettings()
{
    if (suiteSettings == nullptr)
    {
        juce::PropertiesFile::Options o;
        o.applicationName     = "suite";
        o.filenameSuffix      = ".settings";
        o.folderName          = SUITE_DATA_FOLDER_NAME;
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat       = juce::PropertiesFile::storeAsXML;
        suiteSettings = std::make_unique<juce::PropertiesFile> (o);
    }
    return *suiteSettings;
}

void ThemeManager::setCurrent (const Theme& t)
{
    if (t == theme) return;
    theme = t;
    shownValid = false;
    dirty = true;
    ticksSinceChange = 0;
    sendChangeMessage();
}

void ThemeManager::timerCallback()
{
    if (dirty)
    {
        // debounce: write once the user stops dragging a colour for ~0.5 s
        if (++ticksSinceChange >= 2)
            writeCurrentToDisk();
        return;
    }

    // other processes (sandboxed / bridged hosts) may have changed the theme
    static int slowTick = 0;
    if (++slowTick % 6 == 0)
        reloadFromDiskIfChanged();
}

void ThemeManager::writeCurrentToDisk()
{
    const auto file = getCurrentThemeFile();
    file.getParentDirectory().createDirectory();
    if (file.replaceWithText (theme.toJson()))
        lastKnownFileTime = file.getLastModificationTime();
    dirty = false;
}

void ThemeManager::reloadFromDiskIfChanged()
{
    const auto file = getCurrentThemeFile();
    if (! file.existsAsFile()) return;

    const auto t = file.getLastModificationTime();
    if (t == lastKnownFileTime) return;
    lastKnownFileTime = t;

    auto loaded = broughtUpToDate (Theme::fromJson (file.loadFileAsString(), theme));
    if (! (loaded == theme))
    {
        theme = loaded;
        shownValid = false;
        sendChangeMessage();
    }
}

juce::String ThemeManager::sanitiseFileName (const juce::String& s)
{
    auto r = juce::File::createLegalFileName (s.trim());
    return r.isEmpty() ? juce::String ("Untitled") : r;
}

/** The theme in a file, if there is one.  What it leaves out comes from the default theme (not from the one that
    happens to be on: the same file is always the same theme), and its name, if it has none, from the file's. */
static std::optional<Theme> readThemeFile (const juce::File& file)
{
    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (! parsed.getProperty ("colours", {}).isObject()) return {};
    auto t = Theme::fromVar (parsed, Theme::defaultTheme());
    if (parsed.getProperty ("name", {}).toString().trim().isEmpty())
        t.name = file.getFileNameWithoutExtension().substring (0, 48);
    return t;
}

static bool isFactoryName (const juce::String& name)
{
    const auto& all = Theme::factoryPresets();
    return std::any_of (all.begin(), all.end(), [&name] (const Theme& f) { return f.name.equalsIgnoreCase (name); });
}

/** A theme is chosen, replaced and deleted by its name, so no two have the same one: of files copied into the folder by
    hand (one called like a factory theme, two copies of the same) the later ones are shown with the name of their file:
    "Name (file)".  A number would move on to another theme when one before it is deleted. */
std::vector<ThemeManager::Stored> ThemeManager::stored() const
{
    auto files = getThemesFolder().findChildFiles (juce::File::findFiles, false, "*.json");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    std::vector<Stored> all;
    for (const auto& f : files)
        if (auto t = readThemeFile (f)) all.push_back ({ f, *t });

    auto taken = [&all] (const juce::String& name, const Stored& but)
    {
        return isFactoryName (name) || std::any_of (all.begin(), all.end(), [&] (const Stored& s) { return &s != &but && s.theme.name.equalsIgnoreCase (name); });
    };
    for (auto s = all.rbegin(); s != all.rend(); ++s)
    {
        const auto its = s->theme.name;
        if (! taken (its, *s)) continue;
        const auto shown = its.substring (0, 22).trimEnd() + " (" + s->file.getFileNameWithoutExtension().substring (0, 19).trim() + ")";
        s->theme.name = shown;
        for (int i = 2; taken (s->theme.name, *s); ++i) s->theme.name = shown + " " + juce::String (i);
    }
    return all;
}

std::vector<Theme> ThemeManager::getUserThemes() const
{
    std::vector<Theme> result;
    for (auto& s : stored()) result.push_back (s.theme);
    std::sort (result.begin(), result.end(), [] (const Theme& a, const Theme& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return result;
}

std::vector<Theme> ThemeManager::getAllThemes() const
{
    auto all = Theme::factoryPresets();
    for (auto& t : getUserThemes()) all.push_back (t);
    return all;
}

juce::File ThemeManager::fileFor (const juce::String& name) const
{
    for (const auto& s : stored())
        if (s.theme.name.equalsIgnoreCase (name)) return s.file;            // (whatever the file itself is called)
    const auto usual = getThemesFolder().getChildFile (sanitiseFileName (name) + ".json");
    return usual.existsAsFile() ? usual.getNonexistentSibling() : usual;     // another theme's, or one that cannot be read
}

bool ThemeManager::hasUserTheme (const juce::String& name) const   { return fileFor (name).existsAsFile(); }

juce::String ThemeManager::freeName (const juce::String& wanted) const
{
    auto name = wanted;
    for (int i = 2; isFactoryName (name) || hasUserTheme (name); ++i)
        name = wanted.substring (0, 44).trimEnd() + " " + juce::String (i);      // (a theme's name has 48 characters at most)
    return name;
}

Theme ThemeManager::asUserTheme (Theme t) const
{
    if (isFactoryName (t.name)) t.name = freeName (t.name + " edit");
    t.isFactory = false;
    return t;
}

juce::Result ThemeManager::saveUserTheme (Theme& t)
{
    t.isFactory = false;
    if (isFactoryName (t.name)) t.name = freeName (t.name + " (custom)");

    getThemesFolder().createDirectory();
    if (! fileFor (t.name).replaceWithText (t.toJson()))
        return juce::Result::fail ("Could not save \"" + t.name + "\": the disk may be full or protected.");
    setCurrent (t);
    sendChangeMessage();   // lists of themes changed
    return juce::Result::ok();
}

juce::Result ThemeManager::deleteUserTheme (const juce::String& name)
{
    const auto f = fileFor (name);
    const bool gone = f.existsAsFile() && (f.moveToTrash() || f.deleteFile());
    sendChangeMessage();
    return gone ? juce::Result::ok() : juce::Result::fail ("Could not delete \"" + name + "\".");
}

juce::Result ThemeManager::exportTheme (const Theme& t, const juce::File& file) const
{
    return file.replaceWithText (t.toJson()) ? juce::Result::ok()
                                             : juce::Result::fail ("Could not write \"" + file.getFileName() + "\" there: try another folder.");
}

ThemeManager::Import ThemeManager::importTheme (const juce::File& file)
{
    Import in;
    const auto read = readThemeFile (file);
    if (! read)
    {
        in.result = juce::Result::fail ("\"" + file.getFileName() + "\" is not a Visualhzr theme.");
        return in;
    }

    auto& t = in.theme;
    t = *read;
    const auto itsName = t.name;
    for (const auto& known : getAllThemes())
    {
        t.name = known.name;                      // the same look under any name: added before, perhaps renamed then
        if (known == t) { t = known; setCurrent (t); return in; }
    }

    t.name = freeName (itsName);
    in.renamed = t.name != itsName;
    in.result = saveUserTheme (t);
    in.added = in.result.wasOk();
    return in;
}

} // namespace suite
