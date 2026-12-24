#pragma once
#include <suite_core/suite_core.h>

namespace visualhzr
{

/** Which of the computer's graphics cards draws Night Drive.  A laptop usually has two: the one the screen is on
    (inside the processor) and a stronger one.  The choice is remembered for the computer, for every window and project;
    whether a card is used at all is not (gpu::nightDriveTest). */
struct GraphicsCard
{
    /** The cards' names, the screen's first; empty where the system decides (Mac, Linux).  Asked for once. */
    static const juce::StringArray& list()
    {
        JUCE_ASSERT_MESSAGE_THREAD
        static const juce::StringArray found = pretend.isEmpty() ? suite::gpu::cards() : pretend;
        return found;
    }
    static inline juce::StringArray pretend;            // the preview: names to show where there is nothing to choose

    /** The chosen card's name; empty: automatic. */
    static juce::String chosen()
    {
        juce::SharedResourcePointer<suite::ThemeManager> m;
        return m->getSuiteSettings().getValue ("graphicsCard");
    }
    static void choose (const juce::String& name)
    {
        juce::SharedResourcePointer<suite::ThemeManager> m;
        m->getSuiteSettings().setValue ("graphicsCard", name);
        m->getSuiteSettings().saveIfNeeded();
    }

    static juce::String automatic()     { return "Automatic" + (list().isEmpty() ? juce::String() : " (" + shortName (list()[0]) + ")"); }

    /** "NVIDIA GeForce RTX 4050 Laptop GPU" -> "NVIDIA RTX 4050": what tells two cards apart. */
    static juce::String shortName (juce::String name)
    {
        for (auto* extra : { "(TM)", "(R)", " GeForce", " Laptop GPU", " Graphics", " Family" }) name = name.replace (extra, "", true);
        return name.replace ("  ", " ").trim();
    }
};

} // namespace visualhzr
