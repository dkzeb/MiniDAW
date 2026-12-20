#include "controllers/KompleteKontrolS49.h"
#include "core/MusicTheory.h"
#include "ui/theme/Theme.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

#if defined(MINIDAW_HAS_LIBUSB) && MINIDAW_HAS_LIBUSB
#include <libusb.h>
#endif

namespace minidaw {

using namespace juce;

namespace {

struct NiHardwareSpec {
    uint16_t pid;
    const char* name;
    int displayInterface;
    uint8_t displayEndpoint;
    int hidInterface;
    uint8_t hidInEndpoint;
    uint8_t hidOutEndpoint;
    int numKeys;
};

constexpr NiHardwareSpec kSupportedNiDevices[] = {
    { 0x1610, "Komplete Kontrol S49 MK2", 3, 0x03, 2, 0x82, 0x02, 49 },
    { 0x1620, "Komplete Kontrol S61 MK2", 3, 0x03, 2, 0x82, 0x02, 61 },
    { 0x1630, "Komplete Kontrol S88 MK2", 3, 0x03, 2, 0x82, 0x02, 88 },
    { 0x1600, "Maschine MK3",             5, 0x04, 4, 0x83, 0x03, 0  },
};

// NI colour palette indices for Light Guide (Report ID 0x81)
constexpr uint8_t kNiLedOff   = 0x00;
constexpr uint8_t kNiLedCyan  = 0x26; // Root note (bright teal/cyan)
constexpr uint8_t kNiLedBlue  = 0x29; // In-scale note (soft blue)
constexpr uint8_t kNiLedWhite = 0x45; // Chromatic neutral

} // namespace

KompleteKontrolS49::KompleteKontrolS49(NiControllerCallbacks callbacks)
    : Thread("MiniDAW NI Controller"), cb(std::move(callbacks)) {}

KompleteKontrolS49::~KompleteKontrolS49() {
    stopController();
}

void KompleteKontrolS49::startController() {
   #if defined(MINIDAW_HAS_LIBUSB) && MINIDAW_HAS_LIBUSB
    if (!isThreadRunning())
        startThread(Thread::Priority::low);
   #endif
}

void KompleteKontrolS49::stopController() {
    signalThreadShouldExit();
    stopThread(2000);
}

void KompleteKontrolS49::updateSnapshot(const NiControllerSnapshot& snap) {
    {
        const ScopedLock sl(stateLock);
        snapshot = snap;
    }
    if (!connected.load(std::memory_order_acquire))
        return;
    const uint32_t now = Time::getMillisecondCounter();
    if (now - lastRenderMs < 60 && pendingFrameRevision != 0)
        return;
    lastRenderMs = now;
    renderFramesOnMessageThread(snap);
}

void KompleteKontrolS49::renderFramesOnMessageThread(const NiControllerSnapshot& snap) {
    // Runs strictly on the JUCE message thread so FreeType/TypefaceCache is never accessed concurrently.
    String devLabel;
    {
        const ScopedLock sl(stateLock);
        devLabel = deviceName;
    }
    renderLeftScreen(leftImg, snap, devLabel);
    renderRightScreen(rightImg, snap, touchedKnobsMask.load(std::memory_order_acquire));

    std::vector<uint16_t> f0, f1;
    NiDisplayProtocol::imageToRgb565(leftImg, f0);
    NiDisplayProtocol::imageToRgb565(rightImg, f1);
    {
        const ScopedLock sl(stateLock);
        pendingFrame[0] = std::move(f0);
        pendingFrame[1] = std::move(f1);
        pendingFrameRevision = snap.revision > 0 ? snap.revision : (pendingFrameRevision + 1);
    }
}

String KompleteKontrolS49::connectedDeviceName() const {
    const ScopedLock sl(stateLock);
    return deviceName;
}

void KompleteKontrolS49::renderLeftScreen(Image& img, const NiControllerSnapshot& snap, const String& devName) {
    Graphics g(img);
    g.fillAll(Colour(0xff0d1419));

    // Top header bar
    g.setColour(Colour(0xff16222a));
    g.fillRect(0, 0, 480, 38);
    g.setColour(Palette::accent);
    g.fillRect(0, 36, 480, 2);

    g.setFont(FontOptions(16.0f, Font::bold));
    g.setColour(Palette::accent);
    g.drawText("MiniDAW", 12, 6, 95, 26, Justification::centredLeft);

    g.setFont(FontOptions(13.0f));
    g.setColour(Palette::ink.withAlpha(0.75f));
    g.drawText(snap.projectName.isNotEmpty() ? snap.projectName : devName,
               110, 8, 175, 22, Justification::centredLeft, true);

    // BPM + TimeSig + Scale on right of top bar
    g.setFont(FontOptions(14.0f, Font::bold));
    g.setColour(Palette::ink);
    g.drawText(String(snap.bpm, 1) + " BPM  " + snap.timeSig + "  " + snap.scaleName,
               280, 7, 190, 24, Justification::centredRight, true);

    // Transport status strip
    auto drawPill = [&](int x, int y, int w, const String& text, bool active, Colour onCol) {
        g.setColour(active ? onCol : Colour(0xff1b2831));
        g.fillRoundedRectangle((float)x, (float)y, (float)w, 26.0f, 5.0f);
        g.setColour(active ? Colours::black : Palette::ink.withAlpha(0.55f));
        g.setFont(FontOptions(12.0f, Font::bold));
        g.drawText(text, x, y, w, 26, Justification::centred);
    };
    drawPill(12,  48, 66, "PLAY",  snap.playing,      Colour(0xff35d07f));
    drawPill(84,  48, 66, "REC",   snap.recording,    Colour(0xffe04848));
    drawPill(156, 48, 66, "LOOP",  snap.looping,      Palette::accent);
    drawPill(228, 48, 66, "CLICK", snap.clickEnabled, Colour(0xffe8a938));

    // Position readout
    g.setColour(Colour(0xff131e26));
    g.fillRoundedRectangle(304.0f, 48.0f, 164.0f, 26.0f, 5.0f);
    g.setColour(Palette::accent);
    g.setFont(FontOptions(15.0f, Font::bold));
    g.drawText(snap.positionText, 304, 48, 164, 26, Justification::centred);

    // Active track / channel card
    g.setColour(Colour(0xff142028));
    g.fillRoundedRectangle(12.0f, 86.0f, 456.0f, 118.0f, 7.0f);
    g.setColour(snap.trackColour);
    g.fillRoundedRectangle(12.0f, 86.0f, 7.0f, 118.0f, 3.0f);

    g.setFont(FontOptions(12.0f, Font::bold));
    g.setColour(Palette::ink.withAlpha(0.6f));
    String chTag = snap.masterSelected
        ? "MASTER BUS"
        : ("CHANNEL " + String(snap.trackIndex + 1) + " / " + String(jmax(1, snap.trackCount)));
    g.drawText(chTag, 28, 94, 200, 18, Justification::centredLeft);

    g.setFont(FontOptions(22.0f, Font::bold));
    g.setColour(Palette::ink);
    g.drawText(snap.trackName.isNotEmpty() ? snap.trackName : "Track 1",
               28, 112, 270, 30, Justification::centredLeft, true);

    // Mute / Solo / Arm pills inside card
    drawPill(310, 96, 46, "M",   snap.muted,  Colour(0xffe8a938));
    drawPill(362, 96, 46, "S",   snap.soloed, Colour(0xff4da6ff));
    drawPill(414, 96, 46, "ARM", snap.armed,  Colour(0xffe04848));

    // Volume & Pan + live meter bar
    g.setFont(FontOptions(13.0f, Font::bold));
    g.setColour(Palette::ink.withAlpha(0.85f));
    g.drawText("VOL " + String(snap.volumeDb, 1) + " dB", 28, 148, 140, 20, Justification::centredLeft);
    String panStr = std::abs(snap.pan) < 0.02f ? "C"
        : (snap.pan < 0.0f ? "L" + String(roundToInt(-snap.pan * 100)) : "R" + String(roundToInt(snap.pan * 100)));
    g.drawText("PAN " + panStr, 175, 148, 110, 20, Justification::centredLeft);

    // Horizontal meter bar
    g.setColour(Colour(0xff0b1217));
    g.fillRoundedRectangle(28.0f, 174.0f, 428.0f, 18.0f, 4.0f);
    const float normMeter = jlimit(0.0f, 1.0f, (snap.meterDb + 60.0f) / 66.0f);
    if (normMeter > 0.01f) {
        g.setColour(snap.meterDb > -3.0f ? Colour(0xffe04848) : Palette::accent);
        g.fillRoundedRectangle(28.0f, 174.0f, 428.0f * normMeter, 18.0f, 4.0f);
    }

    // Bottom mode & plugin summary bar
    g.setColour(Colour(0xff142028));
    g.fillRoundedRectangle(12.0f, 214.0f, 456.0f, 46.0f, 6.0f);
    g.setFont(FontOptions(12.0f, Font::bold));
    g.setColour(Palette::accent);
    g.drawText(snap.browserMode ? "MODE: BROWSER" : (snap.mixerMode ? "MODE: MIXER" : "MODE: PLUGIN"),
               24, 220, 140, 16, Justification::centredLeft);
    g.setFont(FontOptions(14.0f));
    g.setColour(Palette::ink);
    String fxSummary = snap.pluginName.isNotEmpty()
        ? (snap.pluginName + "  (" + String(snap.pluginIndex + 1) + "/" + String(jmax(1, snap.pluginCount))
           + "  Pg " + String(snap.paramPage + 1) + "/" + String(jmax(1, snap.paramPageCount)) + ")")
        : "No inserts on channel";
    g.drawText(fxSummary, 24, 236, 432, 20, Justification::centredLeft, true);

    if (snap.midiLearn) {
        g.setColour(Colour(0xffe8a938));
        g.setFont(FontOptions(12.0f, Font::bold));
        g.drawText("MIDI LEARN ON", 330, 220, 126, 16, Justification::centredRight);
    }
}

void KompleteKontrolS49::renderRightScreen(Image& img, const NiControllerSnapshot& snap, uint8_t touchedMask) {
    Graphics g(img);
    g.fillAll(Colour(0xff0d1419));

    // Top bar
    g.setColour(Colour(0xff16222a));
    g.fillRect(0, 0, 480, 34);
    g.setColour(Palette::accent);
    g.fillRect(0, 32, 480, 2);

    g.setFont(FontOptions(14.0f, Font::bold));
    g.setColour(Palette::ink);
    if (snap.browserMode) {
        g.drawText("BROWSER", 12, 6, 95, 22, Justification::centredLeft);
        const char* tabNames[3] { "Plugins", "Files", "Sounds" };
        for (int t = 0; t < 3; ++t) {
            const int tx = 112 + t * 88;
            const bool active = (snap.browserTab == t);
            g.setColour(active ? Palette::accent : Colour(0xff1e2d37));
            g.fillRoundedRectangle((float)tx, 5.0f, 82.0f, 22.0f, 4.0f);
            g.setColour(active ? Colours::black : Palette::ink.withAlpha(0.75f));
            g.setFont(FontOptions(12.0f, Font::bold));
            g.drawText(tabNames[t], tx, 5, 82, 22, Justification::centred);
        }
        g.setColour(Colour(0xff233744));
        g.fillRoundedRectangle(384.0f, 5.0f, 86.0f, 22.0f, 4.0f);
        g.setColour(Palette::accent);
        g.setFont(FontOptions(11.5f, Font::bold));
        g.drawText("PREVIEW", 384, 5, 86, 22, Justification::centred);

        // 8 scrollable browser rows
        for (int i = 0; i < 8; ++i) {
            const auto& r = snap.browserRows[(size_t)i];
            const int y = 39 + i * 26;
            if (!r.valid) continue;
            const int absIdx = snap.browserStartRow + i;
            const bool sel = (absIdx == snap.browserSelectedRow);
            g.setColour(sel ? Colour(0xff1f3c4a) : (i % 2 == 0 ? Colour(0xff111a21) : Colour(0xff141f27)));
            g.fillRoundedRectangle(8.0f, (float)y, 464.0f, 24.0f, 4.0f);
            if (sel) {
                g.setColour(Palette::accent);
                g.fillRect(8, y, 4, 24);
            }
            const int x = 18 + jmin(4, r.indent) * 14;
            g.setFont(FontOptions(13.0f, r.isGroup ? Font::bold : Font::plain));
            g.setColour(sel ? Palette::accent : (r.isGroup ? Palette::ink : Palette::ink.withAlpha(0.88f)));
            const String prefix = r.isGroup ? (r.expanded ? "v " : "> ") : "";
            g.drawText(prefix + r.label, x, y, 365 - x, 24, Justification::centredLeft, true);
            if (r.sub.isNotEmpty()) {
                g.setFont(FontOptions(11.0f));
                g.setColour(Palette::ink.withAlpha(0.55f));
                g.drawText(r.sub, 370, y, 94, 24, Justification::centredRight, true);
            }
        }

        // Bottom hint strip
        g.setColour(Colour(0xff16222a));
        g.fillRect(0, 248, 480, 24);
        g.setFont(FontOptions(11.0f));
        g.setColour(Palette::ink.withAlpha(0.65f));
        g.drawText("4D: Scroll  |  Push / Preset: Load/Insert  |  </>: Tab  |  Btn8: Preview",
                   8, 250, 464, 20, Justification::centred);
        return;
    }
    if (snap.mixerMode) {
        g.drawText("MIXER CHANNELS (ENCODERS 1-8)", 12, 6, 360, 22, Justification::centredLeft);
    } else {
        String hdr = snap.pluginName.isNotEmpty() ? snap.pluginName : "TRACK PARAMETERS";
        g.drawText(hdr, 12, 6, 320, 22, Justification::centredLeft, true);
        g.setColour(Palette::accent);
        g.drawText("PAGE " + String(snap.paramPage + 1) + "/" + String(jmax(1, snap.paramPageCount)),
                   340, 6, 128, 22, Justification::centredRight);
    }

    if (snap.mixerMode) {
        // 8 vertical channel strips aligned with the 8 physical encoders
        const int colW = 58;
        for (int i = 0; i < 8; ++i) {
            const auto& m = snap.mixerSlots[(size_t)i];
            const bool touched = (touchedMask & (1u << i)) != 0;
            const int x = 8 + i * colW;
            g.setColour(m.selected ? Colour(0xff1f3340) : Colour(0xff131e26));
            g.fillRoundedRectangle((float)x, 42.0f, (float)(colW - 4), 220.0f, 5.0f);
            if (touched) {
                g.setColour(Palette::accent);
                g.drawRoundedRectangle((float)x, 42.0f, (float)(colW - 4), 220.0f, 5.0f, 1.8f);
            }
            if (!m.valid) continue;

            g.setColour(m.colour);
            g.fillRect(x, 42, colW - 4, 4);

            g.setFont(FontOptions(11.0f, Font::bold));
            g.setColour(Palette::ink);
            g.drawText(m.name, x + 2, 50, colW - 8, 16, Justification::centred, true);

            // Vertical fader bar
            const float fX = (float)(x + 19);
            const float fY = 74.0f;
            const float fH = 122.0f;
            g.setColour(Colour(0xff0b1217));
            g.fillRoundedRectangle(fX, fY, 16.0f, fH, 4.0f);
            const float norm = jlimit(0.0f, 1.0f, (m.volumeDb + 60.0f) / 72.0f);
            g.setColour(m.muted ? Colour(0xff55636d) : Palette::accent);
            g.fillRoundedRectangle(fX, fY + fH * (1.0f - norm), 16.0f, fH * norm, 4.0f);

            g.setFont(FontOptions(10.5f));
            g.setColour(Palette::ink.withAlpha(0.85f));
            g.drawText(String(m.volumeDb, 1), x + 2, 202, colW - 8, 16, Justification::centred);

            if (m.muted || m.soloed) {
                g.setColour(m.muted ? Colour(0xffe8a938) : Colour(0xff4da6ff));
                g.setFont(FontOptions(10.5f, Font::bold));
                g.drawText(m.muted ? "MUTE" : "SOLO", x + 2, 222, colW - 8, 16, Justification::centred);
            }
        }
        return;
    }

    // Plugin / Track Parameter mode: 4x2 grid of crisp rotary arc gauges (Encoders 1-8)
    for (int i = 0; i < 8; ++i) {
        const auto& p = snap.params[(size_t)i];
        const bool touched = (touchedMask & (1u << i)) != 0;
        const int col = i % 4;
        const int row = i / 4;
        const int x = 10 + col * 116;
        const int y = 42 + row * 112;
        const int w = 110;
        const int h = 104;

        g.setColour(touched ? Colour(0xff1b2d38) : Colour(0xff142028));
        g.fillRoundedRectangle((float)x, (float)y, (float)w, (float)h, 6.0f);
        g.setColour(touched ? Palette::accent : Colour(0xff223440));
        g.drawRoundedRectangle((float)x, (float)y, (float)w, (float)h, 6.0f, touched ? 1.8f : 1.0f);

        if (!p.valid) {
            g.setColour(Palette::ink.withAlpha(0.22f));
            g.setFont(FontOptions(11.0f));
            g.drawText("K" + String(i + 1) + "  —", x, y + 40, w, 20, Justification::centred);
            continue;
        }

        // Parameter label
        g.setFont(FontOptions(11.5f, Font::bold));
        g.setColour(Palette::ink.withAlpha(0.92f));
        g.drawText(p.name, x + 5, y + 5, w - 10, 18, Justification::centred, true);

        // Rotary arc
        const float cx = x + w * 0.5f;
        const float cy = y + 54.0f;
        const float rad = 24.0f;
        const float startAng = MathConstants<float>::pi * 1.25f;
        const float endAng   = MathConstants<float>::pi * 2.75f;
        const float valAng   = startAng + jlimit(0.0f, 1.0f, p.normalised) * (endAng - startAng);

        Path bgArc, fgArc;
        bgArc.addCentredArc(cx, cy, rad, rad, 0.0f, startAng, endAng, true);
        g.setColour(Colour(0xff263844));
        g.strokePath(bgArc, PathStrokeType(4.5f, PathStrokeType::curved, PathStrokeType::rounded));

        fgArc.addCentredArc(cx, cy, rad, rad, 0.0f, startAng, valAng, true);
        g.setColour(Palette::accent);
        g.strokePath(fgArc, PathStrokeType(4.5f, PathStrokeType::curved, PathStrokeType::rounded));

        // Value readout
        g.setFont(FontOptions(11.5f, Font::bold));
        g.setColour(Palette::accent);
        g.drawText(p.valueText, x + 4, y + 81, w - 8, 18, Justification::centred, true);
    }
}

void KompleteKontrolS49::processHidReport(const uint8_t* data, int len) {
    if (len < 2) return;

    // Report ID 0xaa (51 bytes on S49/S61/S88 MK2): standalone/MIDI-mode 8 knob values (0..127 at bytes 17 + i*2)
    if (data[0] == 0xaa && len >= 33) {
        for (int i = 0; i < 8; ++i) {
            const uint8_t val = data[17 + i * 2];
            if (knobsAaInitialised && val != lastKnobAa[(size_t)i]) {
                if (hidDebugEnabled)
                    std::cerr << "[NI HID 0xaa] knob[" << i << "] = " << (int)val << "\n";
                const float norm = jlimit(0.0f, 1.0f, (float)val / 127.0f);
                if (cb.onEncoderAbsolute) {
                    auto fn = cb.onEncoderAbsolute;
                    MessageManager::callAsync([fn, i, norm] { fn(i, norm); });
                } else if (cb.onEncoderDelta) {
                    const float d = ((int)val - (int)lastKnobAa[(size_t)i]) / 127.0f;
                    auto fn = cb.onEncoderDelta;
                    MessageManager::callAsync([fn, i, d] { fn(i, d); });
                }
            }
            lastKnobAa[(size_t)i] = val;
        }
        knobsAaInitialised = true;
        return;
    }

    if (len < 10 || data[0] != 0x01) {
        if (hidDebugEnabled)
            std::cerr << "[NI HID] unhandled report id=0x" << std::hex << (int)data[0] << std::dec << " len=" << len << "\n";
        return;
    }

    if (hidDebugEnabled && hasLastHidReport) {
        for (int i = 0; i < jmin(len, 64); ++i) {
            if (data[i] != lastHidReport[(size_t)i])
                std::cerr << "[NI HID len=" << len << "] byte[" << i << "] 0x" << std::hex
                          << (int)lastHidReport[(size_t)i] << " -> 0x" << (int)data[i] << std::dec << "\n";
        }
    }

    // Capacitive touch on the 8 endless encoders (byte 7: bit 7 = Knob 1 .. bit 0 = Knob 8)
    if (len > 7) {
        uint8_t newTouch = 0;
        for (int i = 0; i < 8; ++i)
            if ((data[7] & (0x80u >> i)) != 0)
                newTouch |= (uint8_t)(1u << i);
        if (newTouch != touchedKnobsMask.load(std::memory_order_relaxed)) {
            touchedKnobsMask.store(newTouch, std::memory_order_release);
            if (!snapshot.browserMode && cb.onSetMixerMode) {
                bool curMixer = false;
                {
                    const ScopedLock sl(stateLock);
                    curMixer = snapshot.mixerMode;
                }
                auto fn = cb.onSetMixerMode;
                MessageManager::callAsync([fn, curMixer] { fn(curMixer); });
            }
        }
    }

    const bool shiftHeld = (data[2] & 0x80u) != 0;
    const bool tempoHeld = (data[3] & 0x04u) != 0;
    bool inBrowserMode = false;
    int curBrowserTab = 0;
    {
        const ScopedLock sl(stateLock);
        inBrowserMode = snapshot.browserMode;
        curBrowserTab = snapshot.browserTab;
    }

    // 4D encoder wheel (byte 9, 4-bit wraparound 0..15)
    if (len > 9) {
        const uint8_t wheel = data[9] & 0x0Fu;
        if (wheel4DInitialised && wheel != lastWheel4D) {
            int delta = (int)wheel - (int)lastWheel4D;
            if (delta > 8) delta -= 16;
            if (delta < -8) delta += 16;
            if (delta != 0) {
                const int dir = delta > 0 ? 1 : -1;
                if (tempoHeld && cb.onAdjustBpm) {
                    const double bpmStep = (shiftHeld ? 0.5 : 1.0) * (double)delta;
                    auto fn = cb.onAdjustBpm;
                    MessageManager::callAsync([fn, bpmStep] { fn(bpmStep); });
                } else if (inBrowserMode && cb.onBrowserScroll) {
                    auto fn = cb.onBrowserScroll;
                    MessageManager::callAsync([fn, dir] { fn(dir); });
                } else if (shiftHeld && cb.onStepPage) {
                    auto fn = cb.onStepPage;
                    MessageManager::callAsync([fn, dir] { fn(dir); });
                } else if (cb.onStepTrack) {
                    auto fn = cb.onStepTrack;
                    MessageManager::callAsync([fn, dir] { fn(dir); });
                }
            }
        }
        lastWheel4D = wheel;
        wheel4DInitialised = true;
    }

    // 8 endless encoders (16-bit LE values starting at byte 10 on S49 MK2 32-byte report 0x01)
    if (len >= 26) {
        for (int i = 0; i < 8; ++i) {
            const int off = 10 + i * 2;
            const uint16_t raw = (uint16_t)((uint16_t)data[off] | ((uint16_t)data[off + 1] << 8));
            if (encodersInitialised) {
                int diff = (int)raw - (int)lastEncoderRaw[(size_t)i];
                if (diff > 500) diff -= 1000;
                if (diff < -500) diff += 1000;
                if (diff != 0 && std::abs(diff) < 120 && cb.onEncoderDelta) {
                    const float stepScale = shiftHeld ? 0.0012f : 0.004f;
                    const float deltaNorm = (float)diff * stepScale;
                    auto fn = cb.onEncoderDelta;
                    MessageManager::callAsync([fn, i, deltaNorm] { fn(i, deltaNorm); });
                }
            }
            lastEncoderRaw[(size_t)i] = raw;
        }
        encodersInitialised = true;
    }

    // Verified Komplete Kontrol S49/S61/S88 MK2 button rising-edge map (rebellion + qKontrol)
    if (hasLastHidReport) {
        auto pressed = [&](int byteIdx, uint8_t mask) -> bool {
            return byteIdx < len && ((data[byteIdx] & mask) != 0) && ((lastHidReport[(size_t)byteIdx] & mask) == 0);
        };
        auto fire = [](const std::function<void()>& fn) {
            if (fn) MessageManager::callAsync([fn] { fn(); });
        };

        // Byte 1: Top display buttons DBTN5(0x01)=Plugins, DBTN6(0x02)=Files, DBTN7(0x04)=Sounds, DBTN8(0x08)=Preview (in Browser mode)
        if (inBrowserMode) {
            if (pressed(1, 0x01) && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; MessageManager::callAsync([fn] { fn(0); }); }
            if (pressed(1, 0x02) && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; MessageManager::callAsync([fn] { fn(1); }); }
            if (pressed(1, 0x04) && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; MessageManager::callAsync([fn] { fn(2); }); }
            if (pressed(1, 0x08)) fire(shiftHeld ? cb.onBrowserActivate : cb.onBrowserAudition);
        }

        // Byte 2: AUTO(0x01), QUANTIZE(0x02), ARP(0x04), SCALE(0x08), PLAY(0x10), LOOP(0x20), UNDO(0x40), SHIFT(0x80)
        if (pressed(2, 0x01)) fire(cb.onToggleMidiLearn);
        if (pressed(2, 0x02)) fire(cb.onQuantize);
        if (pressed(2, 0x04)) fire(cb.onOpenStep);
        if (pressed(2, 0x08)) fire(cb.onCycleScale);
        if (pressed(2, 0x10)) fire(shiftHeld ? cb.onRestart : cb.onPlay);
        if (pressed(2, 0x20)) fire(cb.onToggleLoop);
        if (pressed(2, 0x40)) fire(shiftHeld ? cb.onRedo : cb.onUndo);

        // Byte 3: STOP(0x01), REC(0x02), TEMPO(0x04), METRO(0x08), PRESET_UP(0x10), PAGE_R(0x20), PRESET_DN(0x40), PAGE_L(0x80)
        if (pressed(3, 0x01)) fire(cb.onStop);
        if (pressed(3, 0x02)) fire(shiftHeld ? cb.onToggleCountIn : cb.onRecord);
        if (pressed(3, 0x08)) fire(cb.onToggleClick);
        if (pressed(3, 0x10)) {
            if (inBrowserMode && cb.onBrowserScroll) { auto fn = cb.onBrowserScroll; MessageManager::callAsync([fn] { fn(-1); }); }
            else if (cb.onStepPlugin) { auto fn = cb.onStepPlugin; MessageManager::callAsync([fn] { fn(-1); }); }
        }
        if (pressed(3, 0x40)) {
            if (inBrowserMode && cb.onBrowserScroll) { auto fn = cb.onBrowserScroll; MessageManager::callAsync([fn] { fn(+1); }); }
            else if (cb.onStepPlugin) { auto fn = cb.onStepPlugin; MessageManager::callAsync([fn] { fn(+1); }); }
        }
        if (pressed(3, 0x80)) {
            if (tempoHeld && cb.onAdjustBpm) { auto fn = cb.onAdjustBpm; MessageManager::callAsync([fn] { fn(-1.0); }); }
            else if (inBrowserMode && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; int next = jmax(0, curBrowserTab - 1); MessageManager::callAsync([fn, next] { fn(next); }); }
            else if (shiftHeld && cb.onStepTrack) { auto fn = cb.onStepTrack; MessageManager::callAsync([fn] { fn(-1); }); }
            else if (cb.onStepPage) { auto fn = cb.onStepPage; MessageManager::callAsync([fn] { fn(-1); }); }
        }
        if (pressed(3, 0x20)) {
            if (tempoHeld && cb.onAdjustBpm) { auto fn = cb.onAdjustBpm; MessageManager::callAsync([fn] { fn(+1.0); }); }
            else if (inBrowserMode && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; int next = jmin(2, curBrowserTab + 1); MessageManager::callAsync([fn, next] { fn(next); }); }
            else if (shiftHeld && cb.onStepTrack) { auto fn = cb.onStepTrack; MessageManager::callAsync([fn] { fn(+1); }); }
            else if (cb.onStepPage) { auto fn = cb.onStepPage; MessageManager::callAsync([fn] { fn(+1); }); }
        }

        // Byte 4: MUTE(0x01), SOLO(0x02), SCENE(0x04), PATTERN(0x08), TRACK(0x10), KEY_MODE(0x20), CLEAR(0x40)
        if (pressed(4, 0x01)) fire(cb.onToggleMute);
        if (pressed(4, 0x02)) fire(cb.onToggleSolo);
        if (pressed(4, 0x04)) fire(cb.onFocusPlaylist);
        if (pressed(4, 0x08)) fire(shiftHeld ? cb.onOpenStep : cb.onOpenPattern);
        if (pressed(4, 0x10)) fire(cb.onOpenPiano);
        if (pressed(4, 0x40)) fire(cb.onCloseSecondaryWindows);

        // Byte 5: MIXER(0x01), PLUG-IN(0x02), BROWSER(0x04), MIDI(0x20)
        if (pressed(5, 0x01)) {
            if (shiftHeld) fire(cb.onShowMixerWindow);
            else if (cb.onSetMixerMode) { auto fn = cb.onSetMixerMode; MessageManager::callAsync([fn] { fn(true); }); }
        }
        if (pressed(5, 0x02) && cb.onSetMixerMode) {
            auto fn = cb.onSetMixerMode;
            MessageManager::callAsync([fn] { fn(false); });
        }
        if (pressed(5, 0x04)) fire(shiftHeld ? cb.onToggleBrowser : cb.onToggleBrowserMode);
        if (pressed(5, 0x20)) fire(cb.onToggleMidiLearn);

        // Byte 6: 4D directional switches: LEFT(0x10), UP(0x20), DOWN/PRESS(0x40), RIGHT(0x80)
        if (pressed(6, 0x10)) {
            if (tempoHeld && cb.onAdjustBpm) { auto fn = cb.onAdjustBpm; MessageManager::callAsync([fn] { fn(-1.0); }); }
            else if (inBrowserMode && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; int next = jmax(0, curBrowserTab - 1); MessageManager::callAsync([fn, next] { fn(next); }); }
            else if (cb.onStepTrack) { auto fn = cb.onStepTrack; MessageManager::callAsync([fn] { fn(-1); }); }
        }
        if (pressed(6, 0x80)) {
            if (tempoHeld && cb.onAdjustBpm) { auto fn = cb.onAdjustBpm; MessageManager::callAsync([fn] { fn(+1.0); }); }
            else if (inBrowserMode && cb.onBrowserSetTab) { auto fn = cb.onBrowserSetTab; int next = jmin(2, curBrowserTab + 1); MessageManager::callAsync([fn, next] { fn(next); }); }
            else if (cb.onStepTrack) { auto fn = cb.onStepTrack; MessageManager::callAsync([fn] { fn(+1); }); }
        }
        if (pressed(6, 0x20)) {
            if (inBrowserMode && cb.onBrowserScroll) { auto fn = cb.onBrowserScroll; MessageManager::callAsync([fn] { fn(-1); }); }
            else if (cb.onStepPlugin) { auto fn = cb.onStepPlugin; MessageManager::callAsync([fn] { fn(-1); }); }
        }
        if (pressed(6, 0x40)) {
            if (inBrowserMode) fire(cb.onBrowserActivate);
            else if (cb.onStepPlugin) { auto fn = cb.onStepPlugin; MessageManager::callAsync([fn] { fn(+1); }); }
        }
    }

    std::memcpy(lastHidReport.data(), data, (size_t)jmin(len, 64));
    hasLastHidReport = true;
}

void KompleteKontrolS49::run() {
   #if defined(MINIDAW_HAS_LIBUSB) && MINIDAW_HAS_LIBUSB
    hidDebugEnabled = (std::getenv("MINIDAW_NI_HID_DEBUG") != nullptr);
    libusb_context* ctx = nullptr;
    if (libusb_init(&ctx) != 0) return;

    while (!threadShouldExit()) {
        libusb_device_handle* handle = nullptr;
        const NiHardwareSpec* activeSpec = nullptr;

        for (const auto& spec : kSupportedNiDevices) {
            handle = libusb_open_device_with_vid_pid(ctx, 0x17cc, spec.pid);
            if (handle) {
                activeSpec = &spec;
                break;
            }
        }

        if (!handle || !activeSpec) {
            connected.store(false, std::memory_order_release);
            wait(2000);
            continue;
        }

        libusb_set_auto_detach_kernel_driver(handle, 1);
        const int dispRc = libusb_claim_interface(handle, activeSpec->displayInterface);
        const int hidRc  = libusb_claim_interface(handle, activeSpec->hidInterface);
        const bool displayClaimed = (dispRc == 0);
        const bool hidClaimed = (hidRc == 0);

        std::cerr << "[NI] Opened " << activeSpec->name
                  << " (display=" << (displayClaimed ? "ok" : libusb_error_name(dispRc))
                  << ", hid=" << (hidClaimed ? "ok" : libusb_error_name(hidRc)) << ")\n";

        if (!displayClaimed && !hidClaimed) {
            libusb_close(handle);
            connected.store(false, std::memory_order_release);
            wait(2000);
            continue;
        }

        {
            const ScopedLock sl(stateLock);
            deviceName = activeSpec->name;
        }
        connected.store(true, std::memory_order_release);
        lastFrame[0].clear();
        lastFrame[1].clear();
        lastSentRevision = 0;
        lastScaleKey = -1;
        lastLedSignature = -1;
        hasLastHidReport = false;
        encodersInitialised = false;
        knobsAaInitialised = false;
        wheel4DInitialised = false;
        touchedKnobsMask.store(0, std::memory_order_release);
        // Request initial frame render on the message thread right after connecting
        if (cb.onSetMixerMode) {
            bool curMixer = false;
            {
                const ScopedLock sl(stateLock);
                curMixer = snapshot.mixerMode;
            }
            auto fn = cb.onSetMixerMode;
            MessageManager::callAsync([fn, curMixer] { fn(curMixer); });
        }

        bool usbOk = true;
        while (!threadShouldExit() && usbOk) {
            // 1. Poll HID input (non-blocking 40ms timeout)
            if (hidClaimed) {
                uint8_t hidBuf[96] {};
                int transferred = 0;
                const int rc = libusb_interrupt_transfer(handle, activeSpec->hidInEndpoint,
                                                         hidBuf, sizeof(hidBuf), &transferred, 40);
                if (rc == 0 && transferred > 0) {
                    processHidReport(hidBuf, transferred);
                } else if (rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO) {
                    usbOk = false;
                    break;
                }
            } else {
                wait(50);
            }

            // 2. Copy pre-rendered RGB565 frames & snapshot state, then blit only dirty rects over USB Bulk
            NiControllerSnapshot localSnap;
            std::vector<uint16_t> localFrames[2];
            uint64_t frameRev = 0;
            {
                const ScopedLock sl(stateLock);
                localSnap = snapshot;
                frameRev = pendingFrameRevision;
                if (displayClaimed && frameRev != lastSentRevision && !pendingFrame[0].empty() && !pendingFrame[1].empty()) {
                    localFrames[0] = pendingFrame[0];
                    localFrames[1] = pendingFrame[1];
                }
            }

            if (displayClaimed && frameRev != lastSentRevision && !localFrames[0].empty() && !localFrames[1].empty()) {
                for (int scr = 0; scr < 2 && usbOk; ++scr) {
                    auto dirtyRect = NiDisplayProtocol::computeDirtyRect(lastFrame[scr], localFrames[scr]);
                    if (!dirtyRect.isEmpty() && NiDisplayProtocol::encodeFrame(scr, dirtyRect, localFrames[scr], txPacket)) {
                        int sent = 0;
                        const int rc = libusb_bulk_transfer(handle, activeSpec->displayEndpoint,
                                                            txPacket.data(), (int)txPacket.size(), &sent, 500);
                        if (rc == 0) {
                            lastFrame[scr] = std::move(localFrames[scr]);
                        } else if (rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO) {
                            usbOk = false;
                        }
                    }
                }
                if (usbOk) lastSentRevision = frameRev;
            }

            // 3. Update button LEDs (Report ID 0x80) when transport/mode/mute/solo state changes
            if (hidClaimed && usbOk && activeSpec->numKeys > 0) {
                const uint8_t sig = (uint8_t)((localSnap.playing ? 1 : 0)
                    | (localSnap.recording ? 2 : 0)
                    | (localSnap.looping ? 4 : 0)
                    | (localSnap.clickEnabled ? 8 : 0)
                    | (localSnap.muted ? 16 : 0)
                    | (localSnap.soloed ? 32 : 0)
                    | (localSnap.mixerMode ? 64 : 0)
                    | (localSnap.midiLearn ? 128 : 0));
                if (sig != lastLedSignature) {
                    uint8_t leds[107] {};
                    leds[0]  = 0x80;
                    leds[1]  = localSnap.muted ? 0x06 : 0x04;
                    leds[2]  = localSnap.soloed ? 0x12 : 0x10;
                    leds[25] = localSnap.looping ? 0xFF : 0x20;
                    leds[26] = localSnap.clickEnabled ? 0xFF : 0x20;
                    leds[30] = localSnap.playing ? 0xFF : 0x20;
                    leds[31] = localSnap.recording ? 0xFF : 0x20;
                    leds[32] = localSnap.playing ? 0x20 : 0xFF;
                    leds[36] = localSnap.mixerMode ? 0xFF : 0x20;
                    leds[37] = localSnap.mixerMode ? 0x20 : 0xFF;
                    leds[40] = localSnap.midiLearn ? 0xFF : 0x20;
                    int sent = 0;
                    libusb_interrupt_transfer(handle, activeSpec->hidOutEndpoint,
                                              leds, sizeof(leds), &sent, 200);
                    lastLedSignature = sig;
                }
            }

            // 4. Update 49-key RGB Light Guide when Project Key/Scale changes
            if (hidClaimed && usbOk && activeSpec->numKeys > 0 && localSnap.scaleKey != lastScaleKey) {
                std::vector<uint8_t> ledReport((size_t)(1 + activeSpec->numKeys), kNiLedOff);
                ledReport[0] = 0x81;
                const int baseMidiNote = 36; // C2 on S49 MK2
                const int rootPitchClass = localSnap.scaleKey > 0 ? ((localSnap.scaleKey - 1) % 12) : -1;
                for (int k = 0; k < activeSpec->numKeys; ++k) {
                    const int note = baseMidiNote + k;
                    if (localSnap.scaleKey == 0) {
                        ledReport[(size_t)(1 + k)] = (note % 12 == 0) ? kNiLedCyan : kNiLedWhite;
                    } else if (MusicTheory::inScale(localSnap.scaleKey, note)) {
                        ledReport[(size_t)(1 + k)] = (note % 12 == rootPitchClass) ? kNiLedCyan : kNiLedBlue;
                    } else {
                        ledReport[(size_t)(1 + k)] = kNiLedOff;
                    }
                }
                int sent = 0;
                libusb_interrupt_transfer(handle, activeSpec->hidOutEndpoint,
                                          ledReport.data(), (int)ledReport.size(), &sent, 200);
                lastScaleKey = localSnap.scaleKey;
            }
        }

        if (displayClaimed) libusb_release_interface(handle, activeSpec->displayInterface);
        if (hidClaimed) libusb_release_interface(handle, activeSpec->hidInterface);
        libusb_close(handle);
        connected.store(false, std::memory_order_release);
        {
            const ScopedLock sl(stateLock);
            deviceName.clear();
        }
        if (!threadShouldExit()) wait(1500);
    }

    libusb_exit(ctx);
   #endif
}

} // namespace minidaw
