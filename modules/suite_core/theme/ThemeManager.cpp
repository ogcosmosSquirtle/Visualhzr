namespace suite
{

ThemeManager::ThemeManager()
{
    theme = Theme::defaultTheme();

    const auto file = getCurrentThemeFile();
    if (file.existsAsFile())
    {
        theme = Theme::fromJson (file.loadFileAsString(), theme);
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

    auto loaded = Theme::fromJson (file.loadFileAsString(), theme);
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

std::vector<Theme> ThemeManager::getUserThemes() const
{
    std::vector<Theme> result;
    for (const auto& f : getThemesFolder().findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        auto t = Theme::fromJson (f.loadFileAsString(), Theme::defaultTheme());
        if (t.name.isEmpty()) t.name = f.getFileNameWithoutExtension();
        result.push_back (t);
    }
    std::sort (result.begin(), result.end(), [] (const Theme& a, const Theme& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return result;
}

std::vector<Theme> ThemeManager::getAllThemes() const
{
    auto all = Theme::factoryPresets();
    for (auto& t : getUserThemes()) all.push_back (t);
    return all;
}

bool ThemeManager::saveUserTheme (Theme t)
{
    t.isFactory = false;
    for (const auto& f : Theme::factoryPresets())
        if (f.name.equalsIgnoreCase (t.name))
            t.name << " (custom)";

    auto folder = getThemesFolder();
    folder.createDirectory();
    const bool ok = folder.getChildFile (sanitiseFileName (t.name) + ".json").replaceWithText (t.toJson());
    if (ok) setCurrent (t);
    sendChangeMessage();   // lists of themes changed
    return ok;
}

bool ThemeManager::deleteUserTheme (const juce::String& name)
{
    auto f = getThemesFolder().getChildFile (sanitiseFileName (name) + ".json");
    const bool ok = f.existsAsFile() && f.deleteFile();
    sendChangeMessage();
    return ok;
}

bool ThemeManager::exportTheme (const Theme& t, const juce::File& file) const
{
    return file.replaceWithText (t.toJson());
}

std::optional<Theme> ThemeManager::importTheme (const juce::File& file)
{
    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (! parsed.isObject() || ! parsed.hasProperty ("colours"))
        return std::nullopt;

    auto t = Theme::fromVar (parsed, theme);
    if (t.name.isEmpty()) t.name = file.getFileNameWithoutExtension();
    saveUserTheme (t);
    return t;
}

} // namespace suite
