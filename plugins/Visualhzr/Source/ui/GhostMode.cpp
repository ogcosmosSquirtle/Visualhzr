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
    clearness = juce::jlimit (least, most, manager->getSuiteSettings().getIntValue ("ghostClearness", usual));
    hotKey.isOn = [this] { return active; };
    hotKey.onChange = [this] (bool on) { if (windows > 0) setActive (on); };
}

GhostMode::~GhostMode() = default;

void GhostMode::setKey (const juce::KeyPress& k)
{
    if (! k.isValid()) return;
    key = k;
    if (windows > 0) hotKey.set (key);
    manager->getSuiteSettings().setValue ("ghostKey", k.getTextDescription());
    manager->getSuiteSettings().saveIfNeeded();
    sendChangeMessage();
}

void GhostMode::setClearness (int percent)
{
    percent = juce::jlimit (least, most, percent);
    if (percent == clearness) return;
    clearness = percent;
    manager->getSuiteSettings().setValue ("ghostClearness", percent);
    manager->getSuiteSettings().saveIfNeeded();
    sendChangeMessage();
}

void GhostMode::setTrying (bool b)
{
    if (b == trying) return;
    trying = b;
    sendChangeMessage();
}

void GhostMode::setActive (bool b)
{
    if (b == active) return;
    active = b;
    sendChangeMessage();
}

void GhostMode::applyTo (juce::Component& window) const
{
    window.setAlpha (active || trying ? 1.0f - 0.01f * (float) clearness : 1.0f);
    ghost::setClickThrough (window, active);
}

} // namespace visualhzr
