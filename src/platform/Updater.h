#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>

namespace minidaw {

class Updater : private juce::Thread {
public:
    struct Result {
        bool ok = false;
        bool updateAvailable = false;
        juce::String latestTag;
        juce::String currentVersion;
    };

    Updater();
    ~Updater() override;

    static std::array<int, 3> parseSemver(const juce::String& raw);
    static bool isNewerVersion(const juce::String& latest, const juce::String& current);

    void checkAsync(const juce::String& currentVersion, std::function<void(Result)> onDone);
    static void launchUpdate(const juce::String& tag, std::function<void(const juce::String&)> statusMessage);

private:
    juce::String currentVer;
    std::function<void(Result)> callback;

    void run() override;
    juce::String fetchLatestTag();
};

} // namespace minidaw
