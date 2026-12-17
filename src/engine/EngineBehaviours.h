#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>

namespace minidaw {

namespace te = tracktion;

class MiniDAWProperties : public te::PropertyStorage {
public:
    MiniDAWProperties();
    juce::File getAppPrefsFolder() override;
    juce::String getApplicationVersion() override;
};

class DeviceBehaviour : public te::EngineBehaviour {
public:
    explicit DeviceBehaviour(bool noDevices);
    bool autoInitialiseDeviceManager() override;
    int getNumberOfCPUsToUseForAudio() override;

private:
    bool offline;
};

class NativeUIBehaviour : public te::UIBehaviour {
public:
    explicit NativeUIBehaviour(bool headless);
    void runTaskWithProgressBar(te::ThreadPoolJobWithProgress& task) override;
    void showWarningMessage(const juce::String& text) override;

private:
    bool offline;
};

} // namespace minidaw
