#pragma once
#include "engine/SpectrumTapPlugin.h"
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <array>
#include <cmath>

namespace minidaw {

class EqualiserEditor : public juce::Component,
                        private tracktion::AutomatableParameter::Listener,
                        private juce::ValueTree::Listener,
                        private juce::AsyncUpdater,
                        private juce::Timer {
public:
    explicit EqualiserEditor(tracktion::EqualiserPlugin& plugin)
        : eq(plugin) {
        bands = {{
            {"Low",   juce::Colour(0xff39c7aa), eq.loFreq,   eq.loGain,   eq.loQ,   100.0f, 0.0f, 0.7f},
            {"Mid 1", juce::Colour(0xffeeb259), eq.midFreq1, eq.midGain1, eq.midQ1, 600.0f, 0.0f, 1.0f},
            {"Mid 2", juce::Colour(0xffa48be3), eq.midFreq2, eq.midGain2, eq.midQ2, 2400.0f, 0.0f, 1.0f},
            {"High",  juce::Colour(0xff2bd5ad), eq.hiFreq,   eq.hiGain,   eq.hiQ,   8000.0f, 0.0f, 0.7f}
        }};

        for (int i = 0; i < 4; ++i) {
            bands[(size_t)i].freq->addListener(this);
            bands[(size_t)i].gain->addListener(this);
            bands[(size_t)i].q->addListener(this);

            auto& btn = bandButtons[(size_t)i];
            btn.setButtonText(bands[(size_t)i].name);
            btn.setClickingTogglesState(false);
            btn.onClick = [this, i] { selectBand(i); };
            addAndMakeVisible(btn);
        }
        eq.state.addListener(this);

        auto setupKnob = [this](juce::Slider& s, double minV, double maxV, double skewMid, const juce::String& suffix) {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 20);
            s.setRange(minV, maxV, 0.01);
            if (skewMid > 0.0) s.setSkewFactorFromMidPoint(skewMid);
            s.setTextValueSuffix(suffix);
            addAndMakeVisible(s);
        };

        setupKnob(freqKnob, tracktion::EqualiserPlugin::minFreq, tracktion::EqualiserPlugin::maxFreq, 1000.0, " Hz");
        setupKnob(gainKnob, tracktion::EqualiserPlugin::minGain, tracktion::EqualiserPlugin::maxGain, 0.0, " dB");
        setupKnob(qKnob,    tracktion::EqualiserPlugin::minQ,    tracktion::EqualiserPlugin::maxQ,    1.0, "");

        freqKnob.onDragStart = [this] { beginEdit("EQ frequency"); };
        gainKnob.onDragStart = [this] { beginEdit("EQ gain"); };
        qKnob.onDragStart    = [this] { beginEdit("EQ Q"); };

        freqKnob.onValueChange = [this] {
            if (!syncingControls) {
                bands[(size_t)selectedBand].freq->setParameter((float)freqKnob.getValue(), juce::sendNotification);
                repaint();
            }
        };
        gainKnob.onValueChange = [this] {
            if (!syncingControls) {
                bands[(size_t)selectedBand].gain->setParameter((float)gainKnob.getValue(), juce::sendNotification);
                repaint();
            }
        };
        qKnob.onValueChange = [this] {
            if (!syncingControls) {
                bands[(size_t)selectedBand].q->setParameter((float)qKnob.getValue(), juce::sendNotification);
                repaint();
            }
        };

        for (auto* label : {&freqLabel, &gainLabel, &qLabel}) {
            label->setJustificationType(juce::Justification::centredRight);
            label->setColour(juce::Label::textColourId, juce::Colour(0xff9bb0b8));
            label->setFont(juce::FontOptions(11.5f));
            addAndMakeVisible(label);
        }

        phaseBtn.setClickingTogglesState(true);
        phaseBtn.onClick = [this] {
            beginEdit("EQ phase invert");
            eq.phaseInvert = phaseBtn.getToggleState();
            repaint();
        };
        addAndMakeVisible(phaseBtn);

        resetBtn.onClick = [this] {
            beginEdit("Reset EQ");
            eq.resetToDefault();
            syncFromPlugin();
        };
        addAndMakeVisible(resetBtn);

        setSize(680, 400);
        selectBand(0);
        syncFromPlugin();

        smoothedSpectrumDb.fill(-90.0f);
        if (auto p = eq.edit.getPluginCache().createNewPlugin(SpectrumTapPlugin::xmlTypeName, {})) {
            tapPlugin = dynamic_cast<SpectrumTapPlugin*>(p.get());
            if (tapPlugin != nullptr) {
                if (auto* ownerTrack = eq.getOwnerTrack()) {
                    const int eqIdx = ownerTrack->pluginList.indexOf(&eq);
                    ownerTrack->pluginList.insertPlugin(p, eqIdx >= 0 ? eqIdx + 1 : -1, nullptr);
                } else {
                    const int eqIdx = eq.edit.getMasterPluginList().indexOf(&eq);
                    eq.edit.getMasterPluginList().insertPlugin(p, eqIdx >= 0 ? eqIdx + 1 : -1, nullptr);
                }
            }
        }
        startTimerHz(30);
    }

    ~EqualiserEditor() override {
        stopTimer();
        cancelPendingUpdate();
        if (tapPlugin != nullptr) {
            tapPlugin->deleteFromParent();
            tapPlugin = nullptr;
        }
        eq.state.removeListener(this);
        for (auto& b : bands) {
            b.freq->removeListener(this);
            b.gain->removeListener(this);
            b.q->removeListener(this);
        }
    }

    static double biquadMagnitudeDb(const juce::IIRCoefficients& c, double freqHz, double sampleRate) {
        const double w = 2.0 * juce::MathConstants<double>::pi * freqHz / juce::jmax(1000.0, sampleRate);
        const double cw = std::cos(w), sw = std::sin(w);
        const double c2w = std::cos(2.0 * w), s2w = std::sin(2.0 * w);
        const double b0 = c.coefficients[0], b1 = c.coefficients[1], b2 = c.coefficients[2];
        const double a1 = c.coefficients[3], a2 = c.coefficients[4];
        const double numRe = b0 + b1 * cw + b2 * c2w;
        const double numIm = -b1 * sw - b2 * s2w;
        const double denRe = 1.0 + a1 * cw + a2 * c2w;
        const double denIm = -a1 * sw - a2 * s2w;
        const double magSq = (numRe * numRe + numIm * numIm) / juce::jmax(1e-24, denRe * denRe + denIm * denIm);
        return 10.0 * std::log10(juce::jmax(1e-12, magSq));
    }

    static juce::IIRCoefficients makeBandCoefficients(int bandIndex, double sampleRate, float freqHz, float q, float gainDb) {
        const double sr = juce::jmax(8000.0, sampleRate);
        const double f = juce::jlimit(10.0, sr * 0.45, (double)freqHz);
        const double qClamped = juce::jmax(0.05, (double)q);
        const float linearGain = juce::Decibels::decibelsToGain(gainDb);
        if (bandIndex == 0) return juce::IIRCoefficients::makeLowShelf(sr, f, qClamped, linearGain);
        if (bandIndex == 3) return juce::IIRCoefficients::makeHighShelf(sr, f, qClamped, linearGain);
        return juce::IIRCoefficients::makePeakFilter(sr, f, qClamped, linearGain);
    }

    static double bandMagnitudeDb(int bandIndex, double sampleRate, float bandFreq, float bandQ, float bandGainDb, double evalFreqHz) {
        if (std::abs(bandGainDb) < 1e-4f) return 0.0;
        return biquadMagnitudeDb(makeBandCoefficients(bandIndex, sampleRate, bandFreq, bandQ, bandGainDb), evalFreqHz, sampleRate);
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff101518));

        auto plot = plotBounds();
        g.setColour(juce::Colour(0xff141b20));
        g.fillRoundedRectangle(plot, 6.0f);
        g.setColour(juce::Colour(0xff2e3b43));
        g.drawRoundedRectangle(plot, 6.0f, 1.0f);

        g.saveState();
        g.reduceClipRegion(plot.toNearestInt().reduced(1));

        // Frequency grid lines (logarithmic 20 Hz - 20 kHz)
        constexpr float gridFreqs[] {30.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f};
        for (float f : gridFreqs) {
            float x = freqToX(f, plot);
            bool major = (f == 100.f || f == 1000.f || f == 10000.f);
            g.setColour(juce::Colour(major ? 0xff28353d : 0xff1c252b));
            g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());

            if (f < 20000.f) {
                juce::String label = f >= 1000.f ? juce::String(juce::roundToInt(f / 1000.f)) + "k"
                                                 : juce::String(juce::roundToInt(f));
                g.setColour(juce::Colour(0xff6f848d));
                g.setFont(juce::FontOptions(10.5f));
                g.drawText(label, juce::roundToInt(x) + 3, juce::roundToInt(plot.getBottom()) - 16, 32, 14,
                           juce::Justification::left, false);
            }
        }

        // Gain grid lines (-20 to +20 dB)
        constexpr float gridGains[] {-15.f, -10.f, -5.f, 0.f, 5.f, 10.f, 15.f};
        for (float db : gridGains) {
            float y = gainToY(db, plot);
            bool zero = (db == 0.f);
            g.setColour(juce::Colour(zero ? 0xff364751 : 0xff1c252b));
            g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
            if ((int)db % 10 == 0) {
                g.setColour(juce::Colour(0xff6f848d));
                g.setFont(juce::FontOptions(10.5f));
                juce::String txt = db > 0.f ? "+" + juce::String((int)db) : juce::String((int)db);
                g.drawText(txt + " dB", juce::roundToInt(plot.getX()) + 6, juce::roundToInt(y) - 13, 44, 12,
                           juce::Justification::left, false);
            }
        }

        // Exact analytical biquad frequency response per band + combined curve
        const double devSr = eq.engine.getDeviceManager().getSampleRate();
        const double sr = devSr > 0.0 ? devSr : 48000.0;
        std::array<juce::IIRCoefficients, 4> coeffs;
        std::array<bool, 4> bandActiveGain {};
        for (int bIdx = 0; bIdx < 4; ++bIdx) {
            const auto& b = bands[(size_t)bIdx];
            const float gDb = b.gain->getCurrentValue();
            bandActiveGain[(size_t)bIdx] = std::abs(gDb) > 0.01f;
            if (bandActiveGain[(size_t)bIdx])
                coeffs[(size_t)bIdx] = makeBandCoefficients(bIdx, sr, b.freq->getCurrentValue(), b.q->getCurrentValue(), gDb);
        }

        const int focusBand = draggingBand >= 0 ? draggingBand : (hoveredBand >= 0 ? hoveredBand : selectedBand);
        const float zeroY = gainToY(0.0f, plot);
        const int steps = juce::jmax(96, (int)plot.getWidth() / 2);

        std::array<juce::Path, 4> bandPaths;
        juce::Path focusFillPath;
        juce::Path curvePath;
        juce::Path fillPath;

        for (int i = 0; i <= steps; ++i) {
            const float norm = (float)i / (float)steps;
            const float x = plot.getX() + norm * plot.getWidth();
            const float f = xToFreq(x, plot);
            double totalDb = 0.0;
            for (int bIdx = 0; bIdx < 4; ++bIdx) {
                const double bDb = bandActiveGain[(size_t)bIdx] ? biquadMagnitudeDb(coeffs[(size_t)bIdx], f, sr) : 0.0;
                totalDb += bDb;
                const float by = gainToY(juce::jlimit(tracktion::EqualiserPlugin::minGain,
                                                      tracktion::EqualiserPlugin::maxGain,
                                                      (float)bDb), plot);
                if (i == 0) {
                    bandPaths[(size_t)bIdx].startNewSubPath(x, by);
                    if (bIdx == focusBand) {
                        focusFillPath.startNewSubPath(x, zeroY);
                        focusFillPath.lineTo(x, by);
                    }
                } else {
                    bandPaths[(size_t)bIdx].lineTo(x, by);
                    if (bIdx == focusBand) focusFillPath.lineTo(x, by);
                }
            }
            const float clampedTotal = juce::jlimit(tracktion::EqualiserPlugin::minGain,
                                                    tracktion::EqualiserPlugin::maxGain,
                                                    (float)totalDb);
            const float y = gainToY(clampedTotal, plot);
            if (i == 0) {
                curvePath.startNewSubPath(x, y);
                fillPath.startNewSubPath(x, zeroY);
                fillPath.lineTo(x, y);
            } else {
                curvePath.lineTo(x, y);
                fillPath.lineTo(x, y);
            }
        }
        focusFillPath.lineTo(plot.getRight(), zeroY);
        focusFillPath.closeSubPath();
        fillPath.lineTo(plot.getRight(), zeroY);
        fillPath.closeSubPath();

        // Live post-EQ FFT audio spectrum in the background
        if (spectrumVisible) {
            const double specSr = tapPlugin ? tapPlugin->currentSampleRate() : sr;
            const int numBins = fftSize / 2;
            juce::Path specLine, specFill;
            const int specSteps = juce::jmax(96, (int)plot.getWidth() / 2);
            for (int i = 0; i <= specSteps; ++i) {
                const float norm = (float)i / (float)specSteps;
                const float x = plot.getX() + norm * plot.getWidth();
                const float f = xToFreq(x, plot);
                const float binF = juce::jlimit(1.0f, (float)(numBins - 2), (float)(f * (double)fftSize / juce::jmax(1000.0, specSr)));
                const int b0 = (int)binF;
                const float frac = binF - (float)b0;
                const float db = smoothedSpectrumDb[(size_t)b0] * (1.0f - frac)
                               + smoothedSpectrumDb[(size_t)(b0 + 1)] * frac;
                const float dbNorm = juce::jlimit(0.0f, 1.0f, (db + 84.0f) / 84.0f);
                const float y = plot.getBottom() - dbNorm * plot.getHeight();
                if (i == 0) {
                    specLine.startNewSubPath(x, y);
                    specFill.startNewSubPath(x, plot.getBottom());
                    specFill.lineTo(x, y);
                } else {
                    specLine.lineTo(x, y);
                    specFill.lineTo(x, y);
                }
            }
            specFill.lineTo(plot.getRight(), plot.getBottom());
            specFill.closeSubPath();

            juce::ColourGradient grad(juce::Colour(0xff4ea8de).withAlpha(0.32f), plot.getX(), plot.getY(),
                                      juce::Colour(0xff2bd5ad).withAlpha(0.05f), plot.getX(), plot.getBottom(), false);
            g.setGradientFill(grad);
            g.fillPath(specFill);
            g.setColour(juce::Colour(0xff6ec6f5).withAlpha(0.55f));
            g.strokePath(specLine, juce::PathStrokeType(1.3f));
        }

        // Draw subtle background curves for non-focused active bands
        for (int bIdx = 0; bIdx < 4; ++bIdx) {
            if (bIdx == focusBand || !bandActiveGain[(size_t)bIdx]) continue;
            g.setColour(bands[(size_t)bIdx].colour.withAlpha(0.32f));
            g.strokePath(bandPaths[(size_t)bIdx], juce::PathStrokeType(1.2f));
        }

        // Draw focused/active band response fill + curve in the background
        if (bandActiveGain[(size_t)focusBand]) {
            const auto focusCol = bands[(size_t)focusBand].colour;
            g.setColour(focusCol.withAlpha(0.18f));
            g.fillPath(focusFillPath);
            g.setColour(focusCol.withAlpha(0.75f));
            g.strokePath(bandPaths[(size_t)focusBand], juce::PathStrokeType(1.6f));
        }

        // Draw combined 4-band EQ response curve on top
        g.setColour(juce::Colour(0xff2bd5ad).withAlpha(0.14f));
        g.fillPath(fillPath);
        g.setColour(juce::Colour(0xff2bd5ad));
        g.strokePath(curvePath, juce::PathStrokeType(2.3f));

        // Band handles
        for (int i = 0; i < 4; ++i) {
            const auto& b = bands[(size_t)i];
            float cx = freqToX(b.freq->getCurrentValue(), plot);
            float cy = gainToY(b.gain->getCurrentValue(), plot);
            bool active = (i == selectedBand || i == hoveredBand || i == draggingBand);

            if (active) {
                float qNorm = juce::jmap(b.q->getCurrentValue(),
                                         tracktion::EqualiserPlugin::minQ,
                                         tracktion::EqualiserPlugin::maxQ, 22.0f, 10.0f);
                g.setColour(b.colour.withAlpha(0.22f));
                g.fillEllipse(cx - qNorm, cy - qNorm, qNorm * 2.0f, qNorm * 2.0f);
                g.setColour(b.colour.withAlpha(0.65f));
                g.drawEllipse(cx - qNorm, cy - qNorm, qNorm * 2.0f, qNorm * 2.0f, 1.0f);
            }

            float r = active ? 7.0f : 5.5f;
            g.setColour(juce::Colour(0xff101518));
            g.fillEllipse(cx - r - 1.5f, cy - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f);
            g.setColour(b.colour);
            g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            if (i == selectedBand) {
                g.setColour(juce::Colours::white.withAlpha(0.9f));
                g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 1.4f);
            }

            g.setColour(juce::Colour(0xffe7edef).withAlpha(active ? 0.95f : 0.65f));
            g.setFont(juce::FontOptions(11.0f, active ? juce::Font::bold : juce::Font::plain));
            g.drawText(b.name, juce::roundToInt(cx) - 24, juce::roundToInt(cy) - 22, 48, 14,
                       juce::Justification::centred, false);
        }

        // Active band readout badge
        int readoutIdx = draggingBand >= 0 ? draggingBand : (hoveredBand >= 0 ? hoveredBand : selectedBand);
        const auto& rb = bands[(size_t)readoutIdx];
        float fVal = rb.freq->getCurrentValue();
        juce::String fStr = fVal >= 1000.0f ? juce::String(fVal / 1000.0f, 2) + " kHz"
                                            : juce::String(juce::roundToInt(fVal)) + " Hz";
        float gVal = rb.gain->getCurrentValue();
        juce::String gStr = (gVal >= 0.0f ? "+" : "") + juce::String(gVal, 1) + " dB";
        juce::String badge = rb.name + "   " + fStr + "   " + gStr + "   Q " + juce::String(rb.q->getCurrentValue(), 2);

        auto badgeRect = juce::Rectangle<float>(plot.getRight() - 256.0f, plot.getY() + 8.0f, 248.0f, 22.0f);
        g.setColour(juce::Colour(0xff101518).withAlpha(0.85f));
        g.fillRoundedRectangle(badgeRect, 4.0f);
        g.setColour(rb.colour.withAlpha(0.6f));
        g.drawRoundedRectangle(badgeRect, 4.0f, 1.0f);
        g.setColour(juce::Colour(0xffe7edef));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(badge, badgeRect.toNearestInt(), juce::Justification::centred, false);

        g.restoreState();
    }

    void resized() override {
        auto r = getLocalBounds().reduced(10);
        auto bar = r.removeFromBottom(52);
        r.removeFromBottom(6);

        int x = bar.getX();
        int y = bar.getY() + 12;
        for (int i = 0; i < 4; ++i) {
            bandButtons[(size_t)i].setBounds(x, y, 56, 28);
            x += 60;
        }

        resetBtn.setBounds(bar.getRight() - 62, y, 62, 28);
        phaseBtn.setBounds(bar.getRight() - 126, y, 58, 28);

        int controlsRight = phaseBtn.getX() - 8;
        int avail = juce::jmax(180, controlsRight - x);
        int slotW = avail / 3;

        auto layoutKnob = [&](juce::Label& lbl, juce::Slider& knob, int idx) {
            int sx = x + idx * slotW;
            lbl.setBounds(sx, bar.getY() + 14, 34, 24);
            knob.setBounds(sx + 36, bar.getY() + 2, juce::jmax(76, slotW - 40), 48);
        };
        layoutKnob(freqLabel, freqKnob, 0);
        layoutKnob(gainLabel, gainKnob, 1);
        layoutKnob(qLabel,    qKnob,    2);
    }

    void mouseMove(const juce::MouseEvent& e) override {
        int hit = hitTestBand(e.position);
        if (hit != hoveredBand) {
            hoveredBand = hit;
            setMouseCursor(hit >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override {
        if (hoveredBand != -1) {
            hoveredBand = -1;
            setMouseCursor(juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        auto plot = plotBounds();
        if (!plot.contains(e.position)) return;

        int hit = hitTestBand(e.position);
        if (hit >= 0) {
            selectBand(hit);
            draggingBand = hit;
            beginEdit("EQ " + bands[(size_t)hit].name);
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (draggingBand < 0) return;
        auto plot = plotBounds();
        float f = xToFreq(juce::jlimit(plot.getX(), plot.getRight(), e.position.x), plot);
        float g = yToGain(juce::jlimit(plot.getY(), plot.getBottom(), e.position.y), plot);
        auto& b = bands[(size_t)draggingBand];
        b.freq->setParameter(f, juce::sendNotification);
        b.gain->setParameter(g, juce::sendNotification);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override {
        if (draggingBand >= 0) {
            draggingBand = -1;
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override {
        int hit = hitTestBand(e.position);
        if (hit < 0) return;
        selectBand(hit);
        beginEdit("Reset EQ band");
        auto& b = bands[(size_t)hit];
        b.gain->setParameter(b.defaultGain, juce::sendNotification);
        b.q->setParameter(b.defaultQ, juce::sendNotification);
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        auto plot = plotBounds();
        if (!plot.contains(e.position)) return;
        int target = hitTestBand(e.position);
        if (target < 0) target = selectedBand;
        else selectBand(target);

        auto& b = bands[(size_t)target];
        float nextQ = juce::jlimit(tracktion::EqualiserPlugin::minQ,
                                   tracktion::EqualiserPlugin::maxQ,
                                   b.q->getCurrentValue() + wheel.deltaY * 0.45f);
        beginEdit("EQ Q");
        b.q->setParameter(nextQ, juce::sendNotification);
        repaint();
    }

private:
    struct Band {
        juce::String name;
        juce::Colour colour;
        tracktion::AutomatableParameter::Ptr freq;
        tracktion::AutomatableParameter::Ptr gain;
        tracktion::AutomatableParameter::Ptr q;
        float defaultFreq = 1000.0f;
        float defaultGain = 0.0f;
        float defaultQ = 1.0f;
    };

    tracktion::EqualiserPlugin& eq;
    std::array<Band, 4> bands;
    std::array<juce::TextButton, 4> bandButtons;
    juce::Label freqLabel {"", "Freq"}, gainLabel {"", "Gain"}, qLabel {"", "Q"};
    juce::Slider freqKnob, gainKnob, qKnob;
    juce::TextButton phaseBtn {"Phase"}, resetBtn {"Reset"};
    int selectedBand = 0;
    int hoveredBand = -1;
    int draggingBand = -1;
    bool syncingControls = false;

    static constexpr int fftOrder = 11;
    static constexpr int fftSize = 1 << fftOrder;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize * 2> fftData {};
    std::array<float, fftSize / 2> smoothedSpectrumDb {};
    SpectrumTapPlugin* tapPlugin = nullptr;
    uint32_t lastTapWriteIndex = 0;
    bool spectrumVisible = false;

    void timerCallback() override {
        if (!isShowing() || tapPlugin == nullptr) return;
        const uint32_t w = tapPlugin->currentWriteIndex();
        const bool hasNewAudio = (w != lastTapWriteIndex);
        lastTapWriteIndex = w;

        bool anyEnergy = false;
        if (hasNewAudio) {
            fftData.fill(0.0f);
            tapPlugin->copyLatestSamples(fftData.data(), fftSize);
            window.multiplyWithWindowingTable(fftData.data(), fftSize);
            fft.performFrequencyOnlyForwardTransform(fftData.data());

            const float scale = 2.0f / (float)fftSize;
            for (int i = 0; i < fftSize / 2; ++i) {
                const float mag = fftData[(size_t)i] * scale;
                const float db = juce::jlimit(-90.0f, 0.0f, juce::Decibels::gainToDecibels(mag, -90.0f));
                float& cur = smoothedSpectrumDb[(size_t)i];
                cur = db > cur ? (cur * 0.35f + db * 0.65f) : (cur * 0.84f + db * 0.16f);
                if (cur > -82.0f) anyEnergy = true;
            }
        } else if (spectrumVisible) {
            for (float& cur : smoothedSpectrumDb) {
                cur = juce::jmax(-90.0f, cur - 3.5f);
                if (cur > -82.0f) anyEnergy = true;
            }
        }

        if (anyEnergy || spectrumVisible) {
            spectrumVisible = anyEnergy;
            repaint(plotBounds().toNearestInt());
        }
    }

    juce::Rectangle<float> plotBounds() const {
        auto r = getLocalBounds().reduced(10);
        r.removeFromBottom(58);
        return r.toFloat();
    }

    static float freqToX(float f, juce::Rectangle<float> plot) {
        const float minLog = std::log10(tracktion::EqualiserPlugin::minFreq);
        const float maxLog = std::log10(tracktion::EqualiserPlugin::maxFreq);
        float clamped = juce::jlimit(tracktion::EqualiserPlugin::minFreq,
                                     tracktion::EqualiserPlugin::maxFreq, f);
        float norm = (std::log10(clamped) - minLog) / (maxLog - minLog);
        return plot.getX() + norm * plot.getWidth();
    }

    static float xToFreq(float x, juce::Rectangle<float> plot) {
        const float minLog = std::log10(tracktion::EqualiserPlugin::minFreq);
        const float maxLog = std::log10(tracktion::EqualiserPlugin::maxFreq);
        float norm = juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / juce::jmax(1.0f, plot.getWidth()));
        return std::pow(10.0f, minLog + norm * (maxLog - minLog));
    }

    static float gainToY(float db, juce::Rectangle<float> plot) {
        float norm = (db - tracktion::EqualiserPlugin::minGain)
                   / (tracktion::EqualiserPlugin::maxGain - tracktion::EqualiserPlugin::minGain);
        return plot.getBottom() - juce::jlimit(0.0f, 1.0f, norm) * plot.getHeight();
    }

    static float yToGain(float y, juce::Rectangle<float> plot) {
        float norm = 1.0f - juce::jlimit(0.0f, 1.0f, (y - plot.getY()) / juce::jmax(1.0f, plot.getHeight()));
        return tracktion::EqualiserPlugin::minGain
             + norm * (tracktion::EqualiserPlugin::maxGain - tracktion::EqualiserPlugin::minGain);
    }

    int hitTestBand(juce::Point<float> p) const {
        auto plot = plotBounds();
        int best = -1;
        float bestDist = 16.0f;
        for (int i = 0; i < 4; ++i) {
            const auto& b = bands[(size_t)i];
            float dx = freqToX(b.freq->getCurrentValue(), plot) - p.x;
            float dy = gainToY(b.gain->getCurrentValue(), plot) - p.y;
            float d = std::hypot(dx, dy);
            if (d < bestDist) {
                bestDist = d;
                best = i;
            }
        }
        return best;
    }

    void beginEdit(const juce::String& name) {
        eq.edit.getUndoManager().beginNewTransaction(name);
    }

    void selectBand(int index) {
        selectedBand = juce::jlimit(0, 3, index);
        for (int i = 0; i < 4; ++i) {
            auto& btn = bandButtons[(size_t)i];
            bool active = (i == selectedBand);
            btn.setColour(juce::TextButton::buttonColourId,
                          active ? bands[(size_t)i].colour.withAlpha(0.32f) : juce::Colour(0xff232c33));
            btn.setColour(juce::TextButton::textColourOffId,
                          active ? juce::Colours::white : juce::Colour(0xffe7edef));
        }
        syncFromPlugin();
        repaint();
    }

    void syncFromPlugin() {
        syncingControls = true;
        const auto& b = bands[(size_t)selectedBand];
        freqKnob.setValue(b.freq->getCurrentValue(), juce::dontSendNotification);
        gainKnob.setValue(b.gain->getCurrentValue(), juce::dontSendNotification);
        qKnob.setValue(b.q->getCurrentValue(), juce::dontSendNotification);
        phaseBtn.setToggleState(eq.phaseInvert.get(), juce::dontSendNotification);
        syncingControls = false;
    }

    void curveHasChanged(tracktion::AutomatableParameter&) override { triggerAsyncUpdate(); }
    void currentValueChanged(tracktion::AutomatableParameter&) override { triggerAsyncUpdate(); }
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }

    void handleAsyncUpdate() override {
        syncFromPlugin();
        repaint();
    }
};

} // namespace minidaw
