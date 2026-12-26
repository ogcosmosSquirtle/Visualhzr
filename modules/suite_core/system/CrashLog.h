#pragma once

/**
    What the program was doing when it was closed by a fault: a small text file next to the settings, written with the
    fault itself.  Only for programs of our own (the Standalone, the tools): inside a DAW the DAW has its own.

    Nothing of the user's is in it: the version, where in the program it happened, and the last notes.
*/
namespace suite::crashlog
{

/** Call once, early.  What an earlier crash left stays until the next one (see last()). */
void install (const juce::File& file, const juce::String& program);

/** Remembers what is being done now ("art 1920 x 1080, by the card"); the last of them go into the file.  From any thread,
    cheap enough for every new size of a window. */
void note (const juce::String& what) noexcept;

/** The report of the last crash, if there is one (with its date); empty otherwise. */
juce::String last();

} // namespace suite::crashlog
