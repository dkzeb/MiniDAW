#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <atomic>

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

    void setFocusedEdit(te::Edit* e) noexcept { focusedEdit.store(e, std::memory_order_release); }
    te::Edit* getCurrentlyFocusedEdit() override { return focusedEdit.load(std::memory_order_acquire); }
    te::Edit* getLastFocusedEdit() override { return focusedEdit.load(std::memory_order_acquire); }

private:
    bool offline;
    std::atomic<te::Edit*> focusedEdit { nullptr };
};

} // namespace minidaw
