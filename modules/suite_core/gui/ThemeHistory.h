#pragma once

namespace suite::detail
{

//==============================================================================
/** What was done to the theme, so that nothing tried out is ever lost: steps back and forward, and the themes that were
    changed but not saved.  Shared by every open editor, and kept for as long as a plugin window is open. */
struct ThemeHistory
{
    struct Draft
    {
        int id = 0;
        Theme theme;
        Theme from;                 // the theme it was made of
        juce::String replaces;      // the user's own theme that saving it changes (none: it is a new one)
        bool found = false;         // it was on when the editor came: what it was made of is not known (`from`: as it was found)
        bool changedHere = false;   // since then
    };
    struct Step { Theme theme; Draft draft; int made = 0, ended = 0; };      // the draft that the step after this one began, or put away by saving it

    std::vector<Step> back, forward;
    std::vector<Draft> drafts;
    int draft = 0, lastId = 0;      // the draft that is on; 0: a theme from the lists
    Theme on;                       // as this editor left it (another one: changed somewhere else)
    bool known = false;

    Draft* find (int id)
    {
        for (auto& d : drafts) if (d.id == id) return &d;
        return nullptr;
    }
    void drop (int id)
    {
        drafts.erase (std::remove_if (drafts.begin(), drafts.end(), [id] (const Draft& d) { return d.id == id; }), drafts.end());
        if (draft == id) draft = 0;
    }
    void keep (const Draft& d)
    {
        if (auto* there = find (d.id)) { *there = d; return; }
        drafts.push_back (d);
        // (the oldest goes, never the one that is on: far more than anyone makes without saving one)
        if (drafts.size() > 100) drafts.erase (drafts.begin() + (drafts.front().id == draft ? 1 : 0));
    }
};

} // namespace suite::detail
