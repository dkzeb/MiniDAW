#include "engine/PresetManager.h"

namespace minidaw {

using namespace juce;

bool PresetManager::supportsLocalPreset(const String& type) {
    return type == te::FourOscPlugin::xmlTypeName
        || type == te::EqualiserPlugin::xmlTypeName
        || type == te::CompressorPlugin::xmlTypeName
        || type == te::DelayPlugin::xmlTypeName
        || type == te::ReverbPlugin::xmlTypeName;
}

bool PresetManager::loadLocalPreset(te::Edit& edit, te::AudioTrack& target, const File& file) {
    if (!file.existsAsFile() || file.getSize() > 1024 * 1024) return false;
    auto xml = XmlDocument::parse(file);
    if (!xml) return false;
    auto root = ValueTree::fromXml(*xml);
    ValueTree state;
    if (xml->hasTagName("MINIDAW_PRESET") && xml->getIntAttribute("version") == 1) {
        state = root.getChildWithName(te::IDs::PLUGIN).createCopy();
    } else if (file.hasFileExtension("trkpreset")) {
        if (root.hasType(te::IDs::PLUGIN))
            state = root.createCopy();
        else if (root.hasType("PRESET") && root.getNumChildren() == 1 && root.getChild(0).hasType(te::IDs::PLUGIN))
            state = root.getChild(0).createCopy();
    }
    if (!state.isValid() || !supportsLocalPreset(state[te::IDs::type].toString())) return false;
    te::EditItemID::remapIDs(state, nullptr, edit);
    if (auto plugin = edit.getPluginCache().createNewPlugin(state)) {
        if (plugin->isSynth()) {
            for (auto* existing : target.pluginList.getPlugins())
                if (existing->isSynth()) existing->deleteFromParent();
        }
        target.pluginList.insertPlugin(
            plugin,
            plugin->isSynth() ? 0 : target.pluginList.indexOf(target.getVolumePlugin()),
            nullptr);
        return true;
    }
    return false;
}

ValueTree PresetManager::createPresetTree(te::Plugin& plugin) {
    plugin.flushPluginStateToValueTree();
    ValueTree preset("MINIDAW_PRESET");
    preset.setProperty("version", 1, nullptr);
    preset.addChild(plugin.state.createCopy(), -1, nullptr);
    return preset;
}

} // namespace minidaw
