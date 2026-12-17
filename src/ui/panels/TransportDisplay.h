#pragma once

#include <JuceHeader.h>

namespace minidaw {

class Session;

class TransportDisplay : public juce::Component {
public:
    explicit TransportDisplay(Session& session);
    void paint(juce::Graphics& g) override;

private:
    Session& s;
};

} // namespace minidaw
