#pragma once

#include <algorithm>

namespace visualhzr
{

/**
    When a warning is said, and when it stops being said.

    A condition has to last (`needMs`) before it is worth a warning, and a short dip does not take the
    warning away (`holdMs` at most).  What it says is always about the sound of now: it leaves at once in
    silence, or when the reading says the opposite, however long the condition had lasted before.
*/
class Sustained
{
public:
    Sustained (float needMilliseconds, float holdMilliseconds) noexcept : needMs (needMilliseconds), holdMs (holdMilliseconds) {}

    /** live: there is sound.  on: clearly the case now.  still: true enough to go on saying it (a looser limit). */
    bool update (bool live, bool on, bool still, float dtMs) noexcept
    {
        if (! live)  ms = 0.0f;
        else if (on) ms = std::min (ms + dtMs, needMs + holdMs);
        else         ms = std::max (0.0f, ms - dtMs);
        return ms > needMs && still;
    }
    void reset() noexcept { ms = 0.0f; }

private:
    float needMs, holdMs, ms = 0.0f;
};

} // namespace visualhzr
