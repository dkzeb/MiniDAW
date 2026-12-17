#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>

namespace minidaw {

namespace te = tracktion;

class PresetManager {
public:
    static bool supportsLocalPreset(const juce::String& type);
    static bool loadLocalPreset(te::Edit& edit, te::AudioTrack& target, const juce::File& file);
    static juce::ValueTree createPresetTree(te::Plugin& plugin);
};

} // namespace minidaw
