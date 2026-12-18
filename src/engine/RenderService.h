#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>

namespace minidaw {

namespace te = tracktion;
class Session;

class RenderService {
public:
    using CompletionCallback = std::function<void(bool ok, const juce::String& message)>;

    RenderService() = default;
    ~RenderService();

    RenderService(const RenderService&) = delete;
    RenderService& operator=(const RenderService&) = delete;

    bool isRendering() const noexcept { return rendering; }
    void cancel();

    void renderMix(Session& session, const juce::File& dest, bool midi, CompletionCallback onComplete);
    void renderStems(Session& session, const juce::File& folder, CompletionCallback onComplete);
    void bounceRange(Session& session, te::TimeRange range, const juce::Array<te::Track*>& tracks,
                     const juce::File& dest, CompletionCallback onComplete);

private:
    void renderNextStem(Session& session, juce::File folder, juce::Array<te::Track*> tracks, int index, CompletionCallback onComplete);

    juce::WavAudioFormat wavFormat;
    std::shared_ptr<te::EditRenderer::Handle> activeHandle;
    bool rendering = false;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};

} // namespace minidaw
