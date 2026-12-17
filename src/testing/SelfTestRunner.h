#pragma once

#include <JuceHeader.h>

namespace minidaw {

class Session;

class SelfTestRunner {
public:
    static bool runAll(Session& session, const juce::File& outputDir);

private:
    static bool runPlaylistTests(Session& session, const juce::File& outputDir);
};

} // namespace minidaw
