#pragma once

#include "controllers/NiDisplayProtocol.h"
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

namespace minidaw {

struct NiControllerSnapshot {
    uint64_t revision = 0;
    juce::String projectName;
    juce::String trackName;
    int trackIndex = 0;
    int trackCount = 0;
    bool masterSelected = false;
    juce::Colour trackColour { 0xff00d2a8 };

    double bpm = 120.0;
    juce::String timeSig { "4/4" };
    int scaleKey = 0;
    juce::String scaleName { "Chromatic" };
    juce::String positionText { "1:1.0" };

    bool playing = false;
    bool recording = false;
    bool looping = false;
    bool clickEnabled = false;
    bool muted = false;
    bool soloed = false;
    bool armed = false;
    bool midiLearn = false;

    float volumeDb = 0.0f;
    float pan = 0.0f;
    float meterDb = -100.0f;

    bool mixerMode = false;
    bool browserMode = false;
    int browserTab = 0; // 0 Plugins, 1 Files, 2 Sounds
    int browserSelectedRow = 0;
    int browserStartRow = 0;
    int browserTotalRows = 0;
    struct BrowserSlot {
        juce::String label;
        juce::String sub;
        bool isGroup = false;
        bool expanded = false;
        int indent = 0;
        bool valid = false;
    };
    std::array<BrowserSlot, 8> browserRows {};

    juce::String pluginName;
    int pluginIndex = 0;
    int pluginCount = 0;
    int paramPage = 0;
    int paramPageCount = 1;

    struct ParamSlot {
        juce::String name;
        juce::String valueText;
        float normalised = 0.0f;
        bool valid = false;
    };
    std::array<ParamSlot, 8> params {};

    struct MixerSlot {
        juce::String name;
        float volumeDb = 0.0f;
        float pan = 0.0f;
        bool muted = false;
        bool soloed = false;
        bool selected = false;
        juce::Colour colour { 0xff00d2a8 };
        bool valid = false;
    };
    std::array<MixerSlot, 8> mixerSlots {};
};

struct NiControllerCallbacks {
    std::function<void()> onPlay;
    std::function<void()> onRestart;
    std::function<void()> onStop;
    std::function<void()> onRecord;
    std::function<void()> onToggleCountIn;
    std::function<void()> onToggleLoop;
    std::function<void()> onToggleClick;
    std::function<void()> onUndo;
    std::function<void()> onRedo;
    std::function<void()> onQuantize;
    std::function<void()> onCycleScale;
    std::function<void()> onToggleMidiLearn;
    std::function<void()> onToggleMute;
    std::function<void()> onToggleSolo;
    std::function<void()> onFocusPlaylist;
    std::function<void()> onOpenPattern;
    std::function<void()> onOpenStep;
    std::function<void()> onOpenPiano;
    std::function<void()> onCloseSecondaryWindows;
    std::function<void(double deltaBpm)> onAdjustBpm;
    std::function<void()> onToggleBrowser;
    std::function<void()> onToggleBrowserMode;
    std::function<void(int delta)> onBrowserScroll;
    std::function<void()> onBrowserActivate;
    std::function<void()> onBrowserAudition;
    std::function<void(int tab)> onBrowserSetTab;
    std::function<void()> onShowMixerWindow;
    std::function<void(bool mixerMode)> onSetMixerMode;
    std::function<void(int delta)> onStepTrack;
    std::function<void(int delta)> onStepPlugin;
    std::function<void(int delta)> onStepPage;
    std::function<void(int encoderIndex, float deltaNorm)> onEncoderDelta;
    std::function<void(int encoderIndex, float absNorm)> onEncoderAbsolute;
};

class KompleteKontrolS49 : private juce::Thread {
public:
    explicit KompleteKontrolS49(NiControllerCallbacks callbacks);
    ~KompleteKontrolS49() override;

    void startController();
    void stopController();
    void updateSnapshot(const NiControllerSnapshot& snap);

    bool isConnected() const noexcept { return connected.load(std::memory_order_acquire); }
    juce::String connectedDeviceName() const;

    // Exposed for unit testing display rendering without USB hardware
    static void renderLeftScreen(juce::Image& img, const NiControllerSnapshot& snap, const juce::String& deviceName);
    static void renderRightScreen(juce::Image& img, const NiControllerSnapshot& snap, uint8_t touchedKnobsMask = 0);

private:
    NiControllerCallbacks cb;
    mutable juce::CriticalSection stateLock;
    NiControllerSnapshot snapshot;
    juce::String deviceName;
    std::atomic<bool> connected { false };

    juce::Image leftImg { juce::Image::ARGB, NiDisplayProtocol::kWidth, NiDisplayProtocol::kHeight, true };
    juce::Image rightImg { juce::Image::ARGB, NiDisplayProtocol::kWidth, NiDisplayProtocol::kHeight, true };
    std::vector<uint16_t> pendingFrame[2];
    uint64_t pendingFrameRevision = 0;
    std::vector<uint16_t> lastFrame[2];
    std::vector<uint8_t> txPacket;
    uint64_t lastSentRevision = 0;
    uint32_t lastRenderMs = 0;
    int lastScaleKey = -1;
    int lastLedSignature = -1;

    // HID state for edge & delta detection
    std::array<uint8_t, 64> lastHidReport {};
    bool hasLastHidReport = false;
    std::array<uint16_t, 8> lastEncoderRaw {};
    bool encodersInitialised = false;
    std::array<uint8_t, 8> lastKnobAa {};
    bool knobsAaInitialised = false;
    uint8_t lastWheel4D = 0;
    bool wheel4DInitialised = false;
    std::atomic<uint8_t> touchedKnobsMask { 0 };
    bool hidDebugEnabled = false;

    void renderFramesOnMessageThread(const NiControllerSnapshot& snap);
    void run() override;
    void processHidReport(const uint8_t* data, int len);
};

} // namespace minidaw
