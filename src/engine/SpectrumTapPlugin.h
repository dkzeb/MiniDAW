#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <array>
#include <atomic>
#include <cstdint>

namespace minidaw {

namespace te = tracktion;

// Transient, lock-free audio tap plugin used by EqualiserEditor to feed a
// real-time FFT spectrum analyzer on the UI thread without allocating or locking
// on the audio callback thread.
class SpectrumTapPlugin : public te::Plugin {
public:
    static constexpr const char* xmlTypeName = "minidawSpectrumTap";
    static constexpr uint32_t bufferSize = 4096;
    static constexpr uint32_t bufferMask = bufferSize - 1;

    explicit SpectrumTapPlugin(te::PluginCreationInfo info) : te::Plugin(info) {}

    juce::String getName() const override { return "Spectrum Tap"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getName(); }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }
    bool takesAudioInput() override { return true; }
    bool takesMidiInput() override { return false; }
    bool isSynth() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    int getNumOutputChannelsGivenInputs(int numInputChannels) override { return numInputChannels; }

    void initialise(const te::PluginInitialisationInfo& info) override {
        lastSampleRate.store(info.sampleRate > 0.0 ? info.sampleRate : 48000.0, std::memory_order_relaxed);
        ring.fill(0.0f);
        writeIndex.store(0, std::memory_order_release);
    }

    void deinitialise() override {}

    void applyToBuffer(const te::PluginRenderContext& fc) override {
        if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0) return;
        const int numCh = fc.destBuffer->getNumChannels();
        if (numCh <= 0) return;

        const float* ch0 = fc.destBuffer->getReadPointer(0, fc.bufferStartSample);
        const float* ch1 = numCh > 1 ? fc.destBuffer->getReadPointer(1, fc.bufferStartSample) : nullptr;
        uint32_t w = writeIndex.load(std::memory_order_relaxed);
        const int n = fc.bufferNumSamples;

        if (ch1 != nullptr) {
            for (int i = 0; i < n; ++i)
                ring[(w + (uint32_t)i) & bufferMask] = 0.5f * (ch0[i] + ch1[i]);
        } else {
            for (int i = 0; i < n; ++i)
                ring[(w + (uint32_t)i) & bufferMask] = ch0[i];
        }
        writeIndex.store(w + (uint32_t)n, std::memory_order_release);
    }

    double currentSampleRate() const noexcept {
        return lastSampleRate.load(std::memory_order_relaxed);
    }

    uint32_t currentWriteIndex() const noexcept {
        return writeIndex.load(std::memory_order_acquire);
    }

    void copyLatestSamples(float* dest, int numSamples) const noexcept {
        const uint32_t w = writeIndex.load(std::memory_order_acquire);
        const uint32_t start = w - (uint32_t)numSamples;
        for (int i = 0; i < numSamples; ++i)
            dest[i] = ring[(start + (uint32_t)i) & bufferMask];
    }

private:
    std::array<float, bufferSize> ring {};
    std::atomic<uint32_t> writeIndex { 0 };
    std::atomic<double> lastSampleRate { 48000.0 };
};

} // namespace minidaw
