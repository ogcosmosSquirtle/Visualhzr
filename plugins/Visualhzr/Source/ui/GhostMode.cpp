#include "GhostMode.h"

namespace visualhzr
{

juce::KeyPress GhostMode::defaultKey()
{
    return juce::KeyPress ('V', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
}

GhostMode::GhostMode()
{
    const auto stored = manager->getSuiteSettings().getValue ("ghostKey");
    key = stored.isNotEmpty() ? juce::KeyPress::createFromDescription (stored) : defaultKey();
    if (! key.isValid()) key = defaultKey();
    startTimerHz (25);
}

GhostMode::~GhostMode()   { stopTimer(); }

void GhostMode::setKey (const juce::KeyPress& k)
{
    if (! k.isValid()) return;
    key = k;
    manager->getSuiteSettings().setValue ("ghostKey", k.getTextDescription());
    manager->getSuiteSettings().saveIfNeeded();
    sendChangeMessage();
}

void GhostMode::setActive (bool b)
{
    if (b == active) return;
    active = b;
    sendChangeMessage();
}

void GhostMode::timerCallback()
{
    const bool down = ghost::isComboDown (key);
    if (down && ! wasDown) toggle();
    wasDown = down;
}

void GhostMode::applyTo (juce::Component& window) const
{
    window.setAlpha (active ? ghostAlpha : 1.0f);
    ghost::setClickThrough (window, active);
}

} // namespace visualhzr
