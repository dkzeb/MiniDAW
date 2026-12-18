#pragma once

#include <JuceHeader.h>
#include <memory>

namespace minidaw {

// Isolates VST3/LV2 plugin scanning in a dedicated child process with a timeout
// so crashing or hanging third-party plugins are blacklisted without crashing MiniDAW.
class OutOfProcessPluginScanner : public juce::KnownPluginList::CustomScanner {
public:
    explicit OutOfProcessPluginScanner(int timeoutMs = 10000);

    bool findPluginTypesFor(juce::AudioPluginFormat& format,
                            juce::OwnedArray<juce::PluginDescription>& result,
                            const juce::String& fileOrIdentifier) override;

    void scanFinished() override;

    // Entry point for the helper child process. Returns true if the command line
    // was a child scan request (caller should quit immediately with outExitCode).
    static bool runChildScanIfRequested(const juce::String& commandLine, int& outExitCode);

private:
    int timeoutMillis;
    std::unique_ptr<juce::ChildProcess> activeChild;
};

} // namespace minidaw
