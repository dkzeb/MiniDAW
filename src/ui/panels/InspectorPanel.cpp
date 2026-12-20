#include "ui/panels/InspectorPanel.h"
#include "core/TimeUtils.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

#include <cmath>

namespace minidaw {

using namespace juce;

InspectedKind InspectorPanel::classifySelection(const InspectorSelection& sel, bool hasValidLane) {
    const int total = sel.clips.size() + sel.autos.size();
    if (total > 1) return InspectedKind::MultiSelection;
    if (sel.clips.size() == 1 && sel.clips[0] != nullptr) {
        if (dynamic_cast<te::MidiClip*>(sel.clips[0].get())) return InspectedKind::MidiClip;
        return InspectedKind::AudioClip;
    }
    if (sel.autos.size() == 1 && sel.autos[0].isValid())
        return InspectedKind::AutomationClip;
    return hasValidLane ? InspectedKind::Lane : InspectedKind::Track;
}

String InspectorPanel::kindLabel(InspectedKind kind) {
    switch (kind) {
        case InspectedKind::AudioClip:      return "AUDIO CLIP";
        case InspectedKind::MidiClip:       return "MIDI CLIP";
        case InspectedKind::AutomationClip: return "AUTOMATION";
        case InspectedKind::MultiSelection: return "MULTI-CLIP";
        case InspectedKind::Lane:           return "LANE";
        case InspectedKind::Track:          return "TRACK";
    }
    return "TRACK";
}

ValueTree InspectorPanel::findClipEffect(te::AudioClipBase& clip, te::ClipEffect::EffectType effect) {
    const auto type = te::ClipEffect::create(effect)[te::IDs::type];
    for (auto node : clip.state.getChildWithName(te::IDs::EFFECTS))
        if (node[te::IDs::type] == type) return node;
    return {};
}

InspectorPanel::InspectorPanel(Session& session) : s(session) {
    addAndMakeVisible(dockButton);
    addAndMakeVisible(floatButton);
    addAndMakeVisible(hideButton);
    dockButton.setTooltip("Dock inspector on Left / Right side");
    floatButton.setTooltip("Float / dock Inspector window");
    hideButton.setTooltip("Hide Inspector sidebar");
    dockButton.onClick = [this] { if (onToggleDock) onToggleDock(); };
    floatButton.onClick = [this] { if (onToggleFloat) onToggleFloat(); };
    hideButton.onClick = [this] { if (onHide) onHide(); };

    addAndMakeVisible(bodyViewport);
    bodyViewport.setViewedComponent(&body, false);
    bodyViewport.setScrollBarsShown(true, false);

    // Context controls (added to body, toggled by activeKind)
    for (auto* c : std::initializer_list<Component*>{
            &objSummary, &objNameEditor, &waveformPreview,
            &clipStartLabel, &clipStartSlider, &clipEndLabel, &clipEndSlider,
            &clipLoopToggle, &clipLoopInLabel, &clipLoopInSlider, &clipLoopOutLabel, &clipLoopOutSlider,
            &clipTakeLabel, &clipTakeBox, &unpackTakesBtn,
            &stretchModeBox, &stretchResetBtn, &fitBarsLabel,
            &fit1BarBtn, &fit2BarBtn, &fit4BarBtn, &fit8BarBtn, &fit16BarBtn,
            &stretchHalfBtn, &stretchDoubleBtn,
            &clipGainLabel, &clipGainSlider,
            &clipPitchLabel, &clipPitchSlider, &clipFadeInLabel, &clipFadeInSlider,
            &clipFadeOutLabel, &clipFadeOutSlider,
            &objMuteBtn, &objSoloBtn, &objNormBtn, &objRevBtn, &objStepBtn,
            &objPrimaryBtn, &objSecondaryBtn, &objLoopBtn, &objDupBtn,
            &objCopyBtn, &objFadesBtn, &objDeleteBtn })
        body.addChildComponent(c);

    objSummary.setFont(FontOptions(11.0f));
    objSummary.setColour(Label::textColourId, Palette::ink.withAlpha(.72f));

    objNameEditor.onReturnKey = [this] {
        if (syncing) return;
        const auto text = objNameEditor.getText().trim();
        if (text.isEmpty()) return;
        if ((activeKind == InspectedKind::AudioClip || activeKind == InspectedKind::MidiClip)) {
            if (auto* c = activeClip()) {
                beginTransaction("Rename clip");
                c->setName(text);
                if (onRefreshNeeded) onRefreshNeeded();
            }
        } else if (activeKind == InspectedKind::Lane && s.playlist) {
            auto lane = s.playlist->lane(currentSelection.selectedLane);
            if (lane.isValid()) {
                beginTransaction("Rename playlist lane");
                lane.setProperty("name", text, s.playlist->undo());
                if (onRefreshNeeded) onRefreshNeeded();
            }
        }
    };
    objNameEditor.onFocusLost = objNameEditor.onReturnKey;

    waveformPreview.onBeginTransaction = [this](const String& name) { beginTransaction(name); };
    waveformPreview.onStartFracChanged = [this](double startFrac) {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const double effDur = effectiveSourceDuration(*ab);
            const auto pos = ab->getPosition();
            const double oldOffset = pos.getOffset().inSeconds();
            const double oldEndInSrc = oldOffset + pos.getLength().inSeconds();
            const double newOffset = jlimit(0.0, jmax(0.0, oldEndInSrc - 0.02), startFrac * effDur);
            const double newLen = jmax(0.02, oldEndInSrc - newOffset);
            ab->setPosition({ { pos.getStart(), pos.getStart() + td(newLen) }, td(newOffset) });
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };
    waveformPreview.onEndFracChanged = [this](double endFrac) {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const double effDur = effectiveSourceDuration(*ab);
            const auto pos = ab->getPosition();
            const double offset = pos.getOffset().inSeconds();
            const double newEndInSrc = jlimit(offset + 0.02, effDur, endFrac * effDur);
            ab->setLength(td(jmax(0.02, newEndInSrc - offset)), true);
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };
    waveformPreview.onLoopRangeFracChanged = [this](double lStartFrac, double lEndFrac) {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const double effDur = effectiveSourceDuration(*ab);
            const double lStart = jlimit(0.0, jmax(0.0, effDur - 0.02), lStartFrac * effDur);
            const double lEnd = jlimit(lStart + 0.02, effDur, lEndFrac * effDur);
            ab->setLoopRange({ tp(lStart), tp(lEnd) });
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipStartSlider.setRange(0.0, 60.0, 0.01);
    clipStartSlider.setTextValueSuffix("s");
    clipStartSlider.setTextBoxStyle(Slider::TextBoxRight, false, 52, 20);
    clipStartSlider.setTooltip("Clip start offset inside source audio (seconds)");
    clipStartSlider.onDragStart = [this] { beginTransaction("Clip start offset"); };
    clipStartSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const auto pos = ab->getPosition();
            const double oldOffset = pos.getOffset().inSeconds();
            const double oldEndInSrc = oldOffset + pos.getLength().inSeconds();
            const double newOffset = jlimit(0.0, jmax(0.0, oldEndInSrc - 0.02), clipStartSlider.getValue());
            const double newLen = jmax(0.02, oldEndInSrc - newOffset);
            ab->setPosition({ { pos.getStart(), pos.getStart() + td(newLen) }, td(newOffset) });
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipEndSlider.setRange(0.02, 60.0, 0.01);
    clipEndSlider.setTextValueSuffix("s");
    clipEndSlider.setTextBoxStyle(Slider::TextBoxRight, false, 52, 20);
    clipEndSlider.setTooltip("Clip stop point inside source audio (seconds)");
    clipEndSlider.onDragStart = [this] { beginTransaction("Clip end point"); };
    clipEndSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const double offset = ab->getPosition().getOffset().inSeconds();
            const double newLen = jmax(0.02, clipEndSlider.getValue() - offset);
            ab->setLength(td(newLen), true);
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipLoopToggle.setTooltip("Enable internal loop points on this audio clip");
    clipLoopToggle.onClick = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            beginTransaction("Toggle clip loop");
            if (clipLoopToggle.getToggleState()) {
                const double effDur = effectiveSourceDuration(*ab);
                const auto pos = ab->getPosition();
                const double lStart = jlimit(0.0, jmax(0.0, effDur - 0.05), pos.getOffset().inSeconds());
                const double lEnd = jlimit(lStart + 0.05, effDur, lStart + pos.getLength().inSeconds());
                ab->setLoopRange({ tp(lStart), tp(lEnd) });
            } else {
                ab->disableLooping();
            }
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            layoutBody();
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipLoopInSlider.setRange(0.0, 60.0, 0.01);
    clipLoopInSlider.setTextValueSuffix("s");
    clipLoopInSlider.setTextBoxStyle(Slider::TextBoxRight, false, 52, 20);
    clipLoopInSlider.setTooltip("Clip loop start point (seconds)");
    clipLoopInSlider.onDragStart = [this] { beginTransaction("Clip loop in"); };
    clipLoopInSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const auto lr = ab->getLoopRange();
            const double effDur = effectiveSourceDuration(*ab);
            const double lEnd = jmax(0.04, lr.getEnd().inSeconds());
            const double lStart = jlimit(0.0, jmax(0.0, jmin(effDur, lEnd) - 0.02), clipLoopInSlider.getValue());
            ab->setLoopRange({ tp(lStart), tp(jmax(lStart + 0.02, lEnd)) });
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipLoopOutSlider.setRange(0.02, 60.0, 0.01);
    clipLoopOutSlider.setTextValueSuffix("s");
    clipLoopOutSlider.setTextBoxStyle(Slider::TextBoxRight, false, 52, 20);
    clipLoopOutSlider.setTooltip("Clip loop end point (seconds)");
    clipLoopOutSlider.onDragStart = [this] { beginTransaction("Clip loop out"); };
    clipLoopOutSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const auto lr = ab->getLoopRange();
            const double lStart = lr.getStart().inSeconds();
            const double lEnd = jmax(lStart + 0.02, clipLoopOutSlider.getValue());
            ab->setLoopRange({ tp(lStart), tp(lEnd) });
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipTakeBox.setTooltip("Switch active recorded take on this clip");
    clipTakeBox.onChange = [this] {
        if (syncing) return;
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(activeAudioClip())) {
            const int idx = clipTakeBox.getSelectedItemIndex();
            if (idx >= 0) {
                beginTransaction("Switch clip take");
                wave->setCurrentTake(idx);
                syncing = true;
                refreshAudioClipControls(*wave);
                syncing = false;
                if (onRefreshNeeded) onRefreshNeeded();
            }
        }
    };
    unpackTakesBtn.setTooltip("Unpack all takes to grouped sub-tracks on the playlist");
    unpackTakesBtn.onClick = [this] {
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(activeAudioClip())) {
            beginTransaction("Unpack takes to sub-tracks");
            const int n = s.unpackClipTakesToSubTracks(*wave);
            s.message = n > 0 ? "Unpacked " + String(n) + " take(s) to sub-tracks" : "No takes to unpack";
            if (onSyncNeeded) onSyncNeeded();
        }
    };

    auto wireFitBars = [this](TextButton& btn, double bars) {
        btn.setTooltip("Time-stretch clip (or active loop region) to " + String(bars, 0) + " bar(s) at project tempo");
        btn.onClick = [this, bars] {
            if (auto* ab = activeAudioClip()) {
                beginTransaction("Fit clip to " + String(bars, 0) + " bar(s)");
                s.fitClipToBars(*ab, bars, true);
                s.message = "Stretched clip to " + String(bars, 0) + " bar(s)";
                syncing = true;
                refreshAudioClipControls(*ab);
                syncing = false;
                if (onRefreshNeeded) onRefreshNeeded();
            }
        };
    };
    wireFitBars(fit1BarBtn, 1.0);
    wireFitBars(fit2BarBtn, 2.0);
    wireFitBars(fit4BarBtn, 4.0);
    wireFitBars(fit8BarBtn, 8.0);
    wireFitBars(fit16BarBtn, 16.0);

    stretchHalfBtn.setTooltip("Half length / 2x playback speed (tempo-locked)");
    stretchHalfBtn.onClick = [this] {
        if (auto* ab = activeAudioClip()) {
            beginTransaction("Half clip length (2x speed)");
            s.scaleClipStretch(*ab, 0.5);
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };
    stretchDoubleBtn.setTooltip("Double length / 0.5x playback speed (tempo-locked)");
    stretchDoubleBtn.onClick = [this] {
        if (auto* ab = activeAudioClip()) {
            beginTransaction("Double clip length (0.5x speed)");
            s.scaleClipStretch(*ab, 2.0);
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };
    stretchResetBtn.setTooltip("Reset clip time-stretch to 1.0x");
    stretchResetBtn.onClick = [this] {
        if (auto* ab = activeAudioClip()) {
            beginTransaction("Reset audio stretch");
            s.resetClipStretch(*ab);
            syncing = true;
            refreshAudioClipControls(*ab);
            syncing = false;
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipGainSlider.setRange(-48.0, 24.0, 0.1);
    clipGainSlider.setDoubleClickReturnValue(true, 0.0);
    clipGainSlider.setTextValueSuffix(" dB");
    clipGainSlider.setTextBoxStyle(Slider::TextBoxRight, false, 52, 20);
    clipGainSlider.onDragStart = [this] { beginTransaction("Clip gain"); };
    clipGainSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            ab->setGainDB((float)clipGainSlider.getValue());
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipPitchSlider.setRange(-24.0, 24.0, 0.1);
    clipPitchSlider.setDoubleClickReturnValue(true, 0.0);
    clipPitchSlider.setTextValueSuffix(" st");
    clipPitchSlider.setTextBoxStyle(Slider::TextBoxRight, false, 52, 20);
    clipPitchSlider.setTooltip("Pitch shift in semitones (double-click to reset to 0)");
    clipPitchSlider.onDragStart = [this] { beginTransaction("Clip pitch"); };
    clipPitchSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            ab->setPitchChange((float)clipPitchSlider.getValue());
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipFadeInSlider.setRange(0.0, 4.0, 0.01);
    clipFadeInSlider.setTextBoxStyle(Slider::TextBoxRight, false, 48, 20);
    clipFadeInSlider.onDragStart = [this] { beginTransaction("Clip fade in"); };
    clipFadeInSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const double maxFade = jmax(0.0, ab->getPosition().getLength().inSeconds() - ab->getFadeOut().inSeconds());
            ab->setFadeIn(td(jmin(maxFade, clipFadeInSlider.getValue())));
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    clipFadeOutSlider.setRange(0.0, 4.0, 0.01);
    clipFadeOutSlider.setTextBoxStyle(Slider::TextBoxRight, false, 48, 20);
    clipFadeOutSlider.onDragStart = [this] { beginTransaction("Clip fade out"); };
    clipFadeOutSlider.onValueChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            const double maxFade = jmax(0.0, ab->getPosition().getLength().inSeconds() - ab->getFadeIn().inSeconds());
            ab->setFadeOut(td(jmin(maxFade, clipFadeOutSlider.getValue())));
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    stretchModeBox.onChange = [this] {
        if (syncing) return;
        if (auto* ab = activeAudioClip()) {
            auto modes = te::TimeStretcher::getPossibleModes(s.engine, true);
            const int idx = stretchModeBox.getSelectedItemIndex();
            if (isPositiveAndBelow(idx, modes.size())) {
                const auto mode = te::TimeStretcher::getModeFromName(s.engine, modes[idx]);
                beginTransaction("Time-stretch mode");
                s.setClipStretchMode(*ab, mode, mode != te::TimeStretcher::disabled);
                if (onRefreshNeeded) onRefreshNeeded();
            }
        }
    };

    objMuteBtn.onClick = [this] {
        if (syncing) return;
        const bool wantMute = objMuteBtn.getToggleState();
        if (activeKind == InspectedKind::AudioClip || activeKind == InspectedKind::MidiClip) {
            if (auto* c = activeClip()) {
                beginTransaction("Mute clip");
                c->state.setProperty("minidawOwnMute", wantMute, s.playlist ? s.playlist->undo() : nullptr);
                if (s.playlist) s.playlist->applyLaneMutes();
                if (onRefreshNeeded) onRefreshNeeded();
            }
        } else if (activeKind == InspectedKind::AutomationClip && !currentSelection.autos.isEmpty()) {
            beginTransaction("Mute automation clip");
            currentSelection.autos[0].setProperty("muted", wantMute, s.playlist ? s.playlist->undo() : nullptr);
            if (s.playlist) s.playlist->compileAutomation();
            if (onRefreshNeeded) onRefreshNeeded();
        } else if (activeKind == InspectedKind::Lane && s.playlist) {
            auto lane = s.playlist->lane(currentSelection.selectedLane);
            if (lane.isValid()) {
                beginTransaction("Mute playlist lane");
                lane.setProperty("muted", wantMute, s.playlist->undo());
                s.playlist->applyLaneMutes();
                s.playlist->compileAutomation();
                if (onRefreshNeeded) onRefreshNeeded();
            }
        }
    };

    objSoloBtn.onClick = [this] {
        if (syncing || activeKind != InspectedKind::Lane || !s.playlist) return;
        auto lane = s.playlist->lane(currentSelection.selectedLane);
        if (lane.isValid()) {
            beginTransaction("Solo playlist lane");
            lane.setProperty("solo", objSoloBtn.getToggleState(), s.playlist->undo());
            s.playlist->applyLaneMutes();
            s.playlist->compileAutomation();
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };

    objStepBtn.onClick = [this] {
        if (syncing || activeKind != InspectedKind::AutomationClip || currentSelection.autos.isEmpty()) return;
        beginTransaction("Automation shape");
        currentSelection.autos[0].setProperty("stepped", objStepBtn.getToggleState(), s.playlist ? s.playlist->undo() : nullptr);
        if (s.playlist) s.playlist->compileAutomation();
        if (onRefreshNeeded) onRefreshNeeded();
    };

    objNormBtn.onClick = [this] { if (!syncing && onToggleClipEffect) onToggleClipEffect(te::ClipEffect::EffectType::normalise); };
    objRevBtn.onClick = [this] { if (!syncing && onToggleClipEffect) onToggleClipEffect(te::ClipEffect::EffectType::reverse); };

    objPrimaryBtn.onClick = [this] {
        if (activeKind == InspectedKind::AudioClip && onOpenWave) onOpenWave();
        else if (activeKind == InspectedKind::MidiClip && onOpenPiano) onOpenPiano();
        else if (activeKind == InspectedKind::AutomationClip && onOpenAutomation) onOpenAutomation();
    };
    objSecondaryBtn.onClick = [this] {
        if (activeKind == InspectedKind::AutomationClip && onRetargetAutomation) onRetargetAutomation();
        else if (activeKind == InspectedKind::MidiClip && onOpenMidiTools) onOpenMidiTools();
        else if (onRouteSource) onRouteSource();
    };
    objLoopBtn.onClick = [this] { if (onLoopSelection) onLoopSelection(); };
    objDupBtn.onClick = [this] { if (onDuplicateSelection) onDuplicateSelection(); };
    objCopyBtn.onClick = [this] { if (onCopySelection) onCopySelection(); };
    objFadesBtn.onClick = [this] { if (onApplyShortFades) onApplyShortFades(); };
    objDeleteBtn.onClick = [this] { if (onDeleteSelection) onDeleteSelection(); };

    // Track / Channel controls (always visible inside body)
    for (auto* c : std::initializer_list<Component*>{
            &eqBtn, &compBtn, &delayBtn, &reverbBtn, &trackTools, &trackTitle,
            &gain, &pan, &gainLabel, &panLabel, &catchMidi, &arm, &monitor, &mute, &solo,
            &inputs, &sourceSelector, &mixerRouteLabel, &mixerRouteBox, &trackName, &addPluginBtn })
        body.addAndMakeVisible(c);

    for (auto* lbl : { &clipStartLabel, &clipEndLabel, &clipLoopInLabel, &clipLoopOutLabel, &clipTakeLabel, &fitBarsLabel,
                       &clipGainLabel, &clipPitchLabel, &clipFadeInLabel, &clipFadeOutLabel,
                       &mixerRouteLabel, &gainLabel, &panLabel }) {
        lbl->setFont(FontOptions(10.5f));
        lbl->setColour(Label::textColourId, Palette::ink.withAlpha(.7f));
    }

    eqBtn.onClick = [this] { toggleQuickEffect(te::EqualiserPlugin::xmlTypeName); };
    compBtn.onClick = [this] { toggleQuickEffect(te::CompressorPlugin::xmlTypeName); };
    delayBtn.onClick = [this] { toggleQuickEffect(te::DelayPlugin::xmlTypeName); };
    reverbBtn.onClick = [this] { toggleQuickEffect(te::ReverbPlugin::xmlTypeName); };

    addPluginBtn.onClick = [this] { if (onShowPluginMenu) onShowPluginMenu(&addPluginBtn); };
    trackTools.onClick = [this] { if (onShowTrackMenu) onShowTrackMenu(&trackTools); };

    gain.setRange(-60, 12, .1);
    gain.setTextBoxStyle(Slider::TextBoxRight, false, 48, 20);
    pan.setRange(-1, 1, .01);
    pan.setTextBoxStyle(Slider::TextBoxRight, false, 48, 20);
    gain.onDragStart = pan.onDragStart = [this] { beginTransaction("Mixer"); };
    gain.onValueChange = [this] {
        if (syncing) return;
        if (s.masterSelected && s.edit) {
            if (auto v = s.edit->getMasterVolumePlugin()) v->setVolumeDb((float)gain.getValue());
        } else if (auto* t = s.track()) {
            if (auto* v = t->getVolumePlugin()) v->setVolumeDb((float)gain.getValue());
        }
    };
    pan.onValueChange = [this] {
        if (syncing) return;
        if (s.masterSelected && s.edit) {
            if (auto v = s.edit->getMasterVolumePlugin()) v->setPan((float)pan.getValue());
        } else if (auto* t = s.track()) {
            if (auto* v = t->getVolumePlugin()) v->setPan((float)pan.getValue());
        }
    };
    gain.addMouseListener(midiLearnListeners.add(new MidiLearnMouseListener(
        [this]() -> te::AutomatableParameter::Ptr {
            if (s.masterSelected && s.edit) { if (auto v = s.edit->getMasterVolumePlugin()) return v->volParam; }
            else if (auto* t = s.track()) { if (auto* v = t->getVolumePlugin()) return v->volParam; }
            return nullptr;
        })), false);
    pan.addMouseListener(midiLearnListeners.add(new MidiLearnMouseListener(
        [this]() -> te::AutomatableParameter::Ptr {
            if (s.masterSelected && s.edit) { if (auto v = s.edit->getMasterVolumePlugin()) return v->panParam; }
            else if (auto* t = s.track()) { if (auto* v = t->getVolumePlugin()) return v->panParam; }
            return nullptr;
        })), false);

    trackName.onReturnKey = [this] {
        if (auto* t = s.track()) {
            beginTransaction("Rename track");
            t->setName(trackName.getText());
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };
    trackName.onFocusLost = trackName.onReturnKey;

    mute.onClick = [this] {
        if (auto* t = s.track()) {
            beginTransaction("Track mute");
            t->setMute(mute.getToggleState());
        }
        if (onRefreshNeeded) onRefreshNeeded();
    };
    solo.onClick = [this] {
        if (auto* t = s.track()) {
            beginTransaction("Track solo");
            t->setSolo(solo.getToggleState());
        }
        if (onRefreshNeeded) onRefreshNeeded();
    };
    catchMidi.setTooltip("Route live MIDI input (e.g. USB keyboard) into this channel. Right-click to pick a specific MIDI port.");
    catchMidi.onClick = [this] {
        if (syncing) return;
        if (auto* t = s.track()) {
            beginTransaction("Toggle Catch MIDI");
            s.setCatchMidi(*t, catchMidi.getToggleState());
        }
        if (onSyncNeeded) onSyncNeeded();
    };
    catchMidi.onRightClick = [this] {
        auto* t = s.track();
        if (!t || !s.edit) return;
        PopupMenu menu;
        menu.addSectionHeader("Catch MIDI on " + t->getName());
        auto midiDevs = s.midiInputDevices();
        const bool catching = s.isCatchingMidi(*t);
        const String curName = s.catchMidiDeviceName(*t);
        StringArray devIds;
        for (int i = 0; i < midiDevs.size(); ++i) {
            auto& dev = midiDevs[i]->getInputDevice();
            devIds.add(dev.getDeviceID());
            menu.addItem(i + 1, dev.getName(), true, catching && dev.getName() == curName);
        }
        if (midiDevs.isEmpty())
            menu.addItem(-1, "No MIDI inputs detected", false);
        menu.addSeparator();
        menu.addItem(1000, "Off (stop catching MIDI)", catching, !catching);
        auto editState = s.edit->state;
        auto trackId = t->itemID;
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&catchMidi),
            [safe = Component::SafePointer<InspectorPanel>(this), editState, trackId, devIds](int id) {
                if (!safe || !id || !safe->s.edit || safe->s.edit->state != editState) return;
                auto* tr = dynamic_cast<te::AudioTrack*>(te::findTrackForID(*safe->s.edit, trackId));
                if (!tr) return;
                safe->beginTransaction("Catch MIDI device");
                if (id == 1000) safe->s.setCatchMidi(*tr, false);
                else if (isPositiveAndBelow(id - 1, devIds.size())) safe->s.setCatchMidi(*tr, true, devIds[id - 1]);
                if (safe->onSyncNeeded) safe->onSyncNeeded();
            });
    };
    arm.onClick = [this] {
        if (auto* t = s.track())
            for (auto* in : s.edit->getAllInputDevices())
                if (te::isOnTargetTrack(*in, *t, 0))
                    in->setRecordingEnabled(t->itemID, arm.getToggleState());
        if (onRefreshNeeded) onRefreshNeeded();
    };
    monitor.onClick = [this] {
        if (auto* t = s.track())
            for (auto* in : s.edit->getAllInputDevices())
                if (te::isOnTargetTrack(*in, *t, 0))
                    in->getInputDevice().setMonitorMode(monitor.getToggleState()
                        ? te::InputDevice::MonitorMode::on
                        : te::InputDevice::MonitorMode::off);
    };

    inputs.onChange = [this] { assignInput(); };
    mixerRouteBox.setTooltip("Assign this channel to Master (Direct) or a Mixer insert channel");
    mixerRouteBox.onChange = [this] {
        if (syncing) return;
        auto* t = s.track();
        if (!t) return;
        const int selId = mixerRouteBox.getSelectedId();
        beginTransaction("Assign mixer channel");
        if (selId <= 1) {
            s.assignToMixerChannel(*t, nullptr);
        } else {
            auto channels = s.mixerChannels();
            const int idx = selId - 2;
            if (isPositiveAndBelow(idx, channels.size()))
                s.assignToMixerChannel(*t, channels[idx]);
        }
        if (onSyncNeeded) onSyncNeeded();
    };
    sourceSelector.onChange = [this] {
        if (syncing) return;
        int source = sourceSelector.getSelectedId() - 1;
        if (source == te::getAudioTracks(*s.edit).size()) {
            s.masterSelected = true;
            if (onSyncNeeded) onSyncNeeded();
            return;
        }
        if (!isPositiveAndBelow(source, te::getAudioTracks(*s.edit).size())) return;
        s.masterSelected = false;
        if (s.selectedClip) {
            beginTransaction("Route playlist clip");
            if (!s.playlist->route(*s.selectedClip, *te::getAudioTracks(*s.edit)[source])) {
                s.message = "That source cannot play this clip type";
                if (onSyncNeeded) onSyncNeeded();
                return;
            }
        }
        s.selectedTrack = source;
        if (onSyncNeeded) onSyncNeeded();
    };
}

void InspectorPanel::updateDockButtons(bool floating) {
    dockButton.setButtonText(floating ? "Dock" : (dockLeft ? "R ->" : "<- L"));
    floatButton.setButtonText(floating ? "In" : "[]");
}

void InspectorPanel::beginTransaction(const String& name) {
    if (onTransaction) onTransaction(name);
    else if (s.edit) s.edit->getUndoManager().beginNewTransaction(name);
}

te::Plugin* InspectorPanel::quickEffect(const String& type) {
    if (s.masterSelected && s.edit) {
        for (auto* plugin : s.edit->getMasterPluginList().getPlugins())
            if (plugin->getPluginType() == type) return plugin;
        return nullptr;
    }
    if (auto* track = s.track())
        for (auto* plugin : track->pluginList.getPlugins())
            if (plugin->getPluginType() == type) return plugin;
    return nullptr;
}

void InspectorPanel::toggleQuickEffect(const String& type) {
    if (!s.masterSelected && !s.track()) return;
    beginTransaction(s.masterSelected ? "Toggle master effect" : "Toggle channel effect");
    if (auto* plugin = quickEffect(type)) plugin->setEnabled(!plugin->isEnabled());
    else s.addPlugin(type);
    if (onSyncNeeded) onSyncNeeded();
}

void InspectorPanel::syncQuickEffects() {
    for (auto [button, type] : std::initializer_list<std::pair<TextButton*, const char*>>{
            { &eqBtn, te::EqualiserPlugin::xmlTypeName },
            { &compBtn, te::CompressorPlugin::xmlTypeName },
            { &delayBtn, te::DelayPlugin::xmlTypeName },
            { &reverbBtn, te::ReverbPlugin::xmlTypeName } }) {
        auto* plugin = quickEffect(type);
        button->setEnabled(s.masterSelected || s.track() != nullptr);
        button->setToggleState(plugin && plugin->isEnabled(), dontSendNotification);
    }
}

void InspectorPanel::assignInput() {
    if (syncing || !s.track()) return;
    beginTransaction("Track input");
    auto* track = s.track();
    int index = inputs.getSelectedId() - 2;
    s.edit->getTransport().ensureContextAllocated();
    auto devices = s.edit->getAllInputDevices();
    for (auto* in : devices)
        if (te::isOnTargetTrack(*in, *track, 0)) {
            auto result = in->removeTarget(track->itemID, &s.edit->getUndoManager());
            ignoreUnused(result);
        }
    if (isPositiveAndBelow(index, devices.size())) {
        auto* in = devices[index];
        auto result = in->setTarget(track->itemID, false, &s.edit->getUndoManager(), 0);
        if (!result) s.message = String(result.error());
        else {
            in->setRecordingEnabled(track->itemID, true);
            s.message = "Input assigned; track armed";
        }
    }
    if (onSyncNeeded) onSyncNeeded();
}

void InspectorPanel::clearPlugins() {
    pluginButtons.clear();
    bypassButtons.clear();
    removeButtons.clear();
}

void InspectorPanel::clearSelection() {
    currentSelection.clips.clear();
    currentSelection.autos.clear();
}

te::Clip* InspectorPanel::activeClip() const {
    if (!s.edit || currentSelection.clips.isEmpty()) return nullptr;
    auto* c = currentSelection.clips[0].get();
    if (!c || c->getTrack() == nullptr || &c->edit != s.edit.get()) return nullptr;
    return c;
}

te::AudioClipBase* InspectorPanel::activeAudioClip() const {
    return dynamic_cast<te::AudioClipBase*>(activeClip());
}

void InspectorPanel::hideAllContextControls() {
    for (auto* c : std::initializer_list<Component*>{
            &objSummary, &objNameEditor, &waveformPreview,
            &clipStartLabel, &clipStartSlider, &clipEndLabel, &clipEndSlider,
            &clipLoopToggle, &clipLoopInLabel, &clipLoopInSlider, &clipLoopOutLabel, &clipLoopOutSlider,
            &clipTakeLabel, &clipTakeBox, &unpackTakesBtn,
            &stretchModeBox, &stretchResetBtn, &fitBarsLabel,
            &fit1BarBtn, &fit2BarBtn, &fit4BarBtn, &fit8BarBtn, &fit16BarBtn,
            &stretchHalfBtn, &stretchDoubleBtn,
            &clipGainLabel, &clipGainSlider,
            &clipPitchLabel, &clipPitchSlider, &clipFadeInLabel, &clipFadeInSlider,
            &clipFadeOutLabel, &clipFadeOutSlider,
            &objMuteBtn, &objSoloBtn, &objNormBtn, &objRevBtn, &objStepBtn,
            &objPrimaryBtn, &objSecondaryBtn, &objLoopBtn, &objDupBtn,
            &objCopyBtn, &objFadesBtn, &objDeleteBtn })
        c->setVisible(false);
}

double InspectorPanel::effectiveSourceDuration(te::AudioClipBase& clip) const {
    double sourceLen = clip.getSourceLength().inSeconds();
    if (sourceLen <= 0.0) {
        te::AudioFile af(s.engine, clip.getSourceFileReference().getFile());
        sourceLen = af.getLength();
    }
    if (sourceLen <= 0.0)
        return jmax(0.1, clip.getPosition().getOffset().inSeconds() + clip.getPosition().getLength().inSeconds());
    const double curBpm = (s.edit && s.edit->tempoSequence.getTempo(0))
        ? s.edit->tempoSequence.getTempo(0)->getBpm() : 120.0;
    if (clip.getAutoTempo() && clip.getLoopInfo().getNumBeats() > 0.0 && curBpm > 0.0)
        return jmax(0.05, clip.getLoopInfo().getNumBeats() * 60.0 / curBpm);
    return jmax(0.05, sourceLen / jmax(0.01, clip.getSpeedRatio()));
}

void InspectorPanel::refreshAudioClipControls(te::AudioClipBase& ab) {
    const auto pos = ab.getPosition();
    const double effDur = effectiveSourceDuration(ab);
    const double offset = jlimit(0.0, effDur, pos.getOffset().inSeconds());
    const double clipLen = pos.getLength().inSeconds();
    const double endInSrc = jlimit(offset + 0.01, jmax(effDur, offset + clipLen), offset + clipLen);

    const auto& ts = s.edit->tempoSequence;
    const auto startBeat = ts.toBeats(pos.getStart());
    const auto endBeat = ts.toBeats(pos.getEnd());
    const auto& timeSig = ts.getTimeSigAt(pos.getStart());
    const double beatsPerBar = jmax(1.0, (double)timeSig.numerator.get());
    const double bars = (endBeat - startBeat).inBeats() / beatsPerBar;

    String summary = String(bars, 2) + " bars  (" + String(clipLen, 2) + "s)";
    if (ab.getAutoTempo() && ab.getTimeStretchMode() != te::TimeStretcher::disabled)
        summary += "  |  Stretch";
    else if (std::abs(ab.getSpeedRatio() - 1.0) > 0.01)
        summary += "  (" + String(ab.getSpeedRatio(), 2) + "x)";
    objSummary.setText(summary, dontSendNotification);

    const double sliderMax = jmax(0.1, jmax(effDur, endInSrc));
    clipStartSlider.setRange(0.0, sliderMax, 0.01);
    clipStartSlider.setValue(offset, dontSendNotification);
    clipEndSlider.setRange(0.02, sliderMax, 0.01);
    clipEndSlider.setValue(endInSrc, dontSendNotification);

    const bool looping = ab.isLooping();
    clipLoopToggle.setToggleState(looping, dontSendNotification);
    const auto lr = ab.getLoopRange();
    const double lStart = looping ? jlimit(0.0, sliderMax, lr.getStart().inSeconds()) : offset;
    const double lEnd = looping ? jlimit(lStart + 0.01, sliderMax, lr.getEnd().inSeconds()) : endInSrc;
    clipLoopInSlider.setRange(0.0, sliderMax, 0.01);
    clipLoopInSlider.setValue(lStart, dontSendNotification);
    clipLoopOutSlider.setRange(0.02, sliderMax, 0.01);
    clipLoopOutSlider.setValue(lEnd, dontSendNotification);
    clipLoopInLabel.setVisible(looping);
    clipLoopInSlider.setVisible(looping);
    clipLoopOutLabel.setVisible(looping);
    clipLoopOutSlider.setVisible(looping);

    auto* waveClip = dynamic_cast<te::WaveAudioClip*>(&ab);
    const bool hasTakes = waveClip != nullptr && waveClip->hasAnyTakes();
    clipTakeLabel.setVisible(hasTakes);
    clipTakeBox.setVisible(hasTakes);
    unpackTakesBtn.setVisible(hasTakes);
    if (hasTakes) {
        clipTakeBox.clear(dontSendNotification);
        auto descs = waveClip->getTakeDescriptions();
        for (int i = 0; i < descs.size(); ++i)
            clipTakeBox.addItem(descs[i].isNotEmpty() ? descs[i] : "Take " + String(i + 1), i + 1);
        const int curTake = jlimit(0, jmax(0, descs.size() - 1), waveClip->getCurrentTake());
        if (descs.size() > 0) clipTakeBox.setSelectedItemIndex(curTake, dontSendNotification);
    }

    waveformPreview.setClipData(
        ab.getSourceFileReference().getFile(),
        offset / effDur,
        jmin(1.0, endInSrc / effDur),
        looping,
        lStart / effDur,
        jmin(1.0, lEnd / effDur));

    clipGainSlider.setValue(ab.getGainDB(), dontSendNotification);
    clipPitchSlider.setValue(ab.getPitchChange(), dontSendNotification);
    clipFadeInSlider.setValue(ab.getFadeIn().inSeconds(), dontSendNotification);
    clipFadeOutSlider.setValue(ab.getFadeOut().inSeconds(), dontSendNotification);

    stretchModeBox.clear(dontSendNotification);
    auto modes = te::TimeStretcher::getPossibleModes(s.engine, true);
    auto curMode = te::TimeStretcher::getNameOfMode(ab.getTimeStretchMode());
    int selIdx = 0;
    for (int i = 0; i < modes.size(); ++i) {
        stretchModeBox.addItem(modes[i], i + 1);
        if (modes[i] == curMode) selIdx = i;
    }
    if (modes.size() > 0) stretchModeBox.setSelectedItemIndex(selIdx, dontSendNotification);
}

void InspectorPanel::sync(const InspectorSelection& sel) {
    syncing = true;
    currentSelection = sel;
    const bool validLane = s.playlist && s.playlist->lane(sel.selectedLane).isValid();
    activeKind = classifySelection(sel, validLane);

    hideAllContextControls();

    if (activeKind == InspectedKind::AudioClip && !sel.clips.isEmpty() && sel.clips[0]) {
        auto* clip = sel.clips[0].get();
        auto* ab = dynamic_cast<te::AudioClipBase*>(clip);
        objNameEditor.setText(clip->getName(), false);
        objNameEditor.setVisible(true);
        objSummary.setVisible(true);
        if (ab) {
            refreshAudioClipControls(*ab);

            waveformPreview.setVisible(true);
            clipStartLabel.setVisible(true); clipStartSlider.setVisible(true);
            clipEndLabel.setVisible(true); clipEndSlider.setVisible(true);
            clipLoopToggle.setVisible(true);
            stretchModeBox.setVisible(true);
            stretchResetBtn.setVisible(true);
            fitBarsLabel.setVisible(true);
            fit1BarBtn.setVisible(true); fit2BarBtn.setVisible(true); fit4BarBtn.setVisible(true);
            fit8BarBtn.setVisible(true); fit16BarBtn.setVisible(true);
            stretchHalfBtn.setVisible(true); stretchDoubleBtn.setVisible(true);
            clipGainLabel.setVisible(true); clipGainSlider.setVisible(true);
            clipPitchLabel.setVisible(true); clipPitchSlider.setVisible(true);
            clipFadeInLabel.setVisible(true); clipFadeInSlider.setVisible(true);
            clipFadeOutLabel.setVisible(true); clipFadeOutSlider.setVisible(true);
            objMuteBtn.setToggleState((bool)clip->state.getProperty("minidawOwnMute", clip->isMuted()), dontSendNotification);
            objNormBtn.setToggleState(findClipEffect(*ab, te::ClipEffect::EffectType::normalise).isValid(), dontSendNotification);
            objRevBtn.setToggleState(findClipEffect(*ab, te::ClipEffect::EffectType::reverse).isValid(), dontSendNotification);
            objNormBtn.setEnabled(ab->canHaveEffects());
            objRevBtn.setEnabled(ab->canHaveEffects());
            objMuteBtn.setVisible(true); objNormBtn.setVisible(true); objRevBtn.setVisible(true);
            objPrimaryBtn.setButtonText("Wave Editor");
            objPrimaryBtn.setEnabled(dynamic_cast<te::WaveAudioClip*>(ab) != nullptr);
            objSecondaryBtn.setButtonText("Route");
            objPrimaryBtn.setVisible(true); objSecondaryBtn.setVisible(true); objLoopBtn.setVisible(true);
        }
    } else if (activeKind == InspectedKind::MidiClip && !sel.clips.isEmpty() && sel.clips[0]) {
        auto* mc = dynamic_cast<te::MidiClip*>(sel.clips[0].get());
        objNameEditor.setText(mc->getName(), false);
        objNameEditor.setVisible(true);
        const auto pos = mc->getPosition();
        objSummary.setText(String(mc->getSequence().getNumNotes()) + " notes  |  "
            + String(pos.getStart().inSeconds(), 2) + "s  (" + String(pos.getLength().inSeconds(), 2) + "s)", dontSendNotification);
        objSummary.setVisible(true);
        objMuteBtn.setToggleState((bool)mc->state.getProperty("minidawOwnMute", mc->isMuted()), dontSendNotification);
        objMuteBtn.setVisible(true);
        objPrimaryBtn.setButtonText("Piano Roll");
        objPrimaryBtn.setEnabled(true);
        objSecondaryBtn.setButtonText("MIDI Tools");
        objPrimaryBtn.setVisible(true); objSecondaryBtn.setVisible(true); objLoopBtn.setVisible(true);
    } else if (activeKind == InspectedKind::AutomationClip && !sel.autos.isEmpty()) {
        auto a = sel.autos[0];
        int pts = 0;
        for (auto child : a) if (child.hasType("POINT")) ++pts;
        objSummary.setText(a["name"].toString() + "  (" + String(pts) + " pts, "
            + String((double)a["length"], 2) + "s)", dontSendNotification);
        objSummary.setVisible(true);
        objStepBtn.setToggleState((bool)a["stepped"], dontSendNotification);
        objMuteBtn.setToggleState((bool)a["muted"], dontSendNotification);
        objStepBtn.setVisible(true); objMuteBtn.setVisible(true);
        objPrimaryBtn.setButtonText("Edit Curve");
        objPrimaryBtn.setEnabled(true);
        objSecondaryBtn.setButtonText("Retarget");
        objPrimaryBtn.setVisible(true); objSecondaryBtn.setVisible(true); objLoopBtn.setVisible(true);
    } else if (activeKind == InspectedKind::MultiSelection) {
        int audioCnt = 0, midiCnt = 0;
        for (auto* c : sel.clips) {
            if (dynamic_cast<te::MidiClip*>(c)) ++midiCnt;
            else if (dynamic_cast<te::AudioClipBase*>(c)) ++audioCnt;
        }
        const int total = sel.clips.size() + sel.autos.size();
        String parts;
        if (audioCnt) parts += String(audioCnt) + " audio";
        if (midiCnt) parts += (parts.isNotEmpty() ? ", " : "") + String(midiCnt) + " MIDI";
        if (!sel.autos.isEmpty()) parts += (parts.isNotEmpty() ? ", " : "") + String(sel.autos.size()) + " auto";
        objSummary.setText(String(total) + " selected (" + parts + ")", dontSendNotification);
        objSummary.setVisible(true);
        objDupBtn.setVisible(true);
        objCopyBtn.setVisible(true);
        objLoopBtn.setVisible(true);
        objSecondaryBtn.setButtonText("Route All");
        objSecondaryBtn.setVisible(!sel.clips.isEmpty());
        objFadesBtn.setVisible(audioCnt > 0);
        objDeleteBtn.setVisible(true);
    } else if (activeKind == InspectedKind::Lane && s.playlist) {
        auto lane = s.playlist->lane(sel.selectedLane);
        objNameEditor.setText(lane["name"].toString(), false);
        objNameEditor.setVisible(true);
        objMuteBtn.setToggleState((bool)lane["muted"], dontSendNotification);
        objSoloBtn.setToggleState((bool)lane["solo"], dontSendNotification);
        objMuteBtn.setVisible(true);
        objSoloBtn.setVisible(true);
    }

    // Track / Channel / Master section
    auto sources = te::getAudioTracks(*s.edit);
    sourceSelector.clear(dontSendNotification);
    for (int i = 0; i < sources.size(); ++i)
        sourceSelector.addItem(String(i + 1) + "  " + sources[i]->getName(), i + 1);
    sourceSelector.addItem("MASTER  (Main Out)", sources.size() + 1);

    auto buildPluginButtons = [this](const te::Plugin::Array& plugins, te::Plugin* skipVol, te::Plugin* skipMeter) {
        clearPlugins();
        for (te::Plugin::Ptr p : plugins) {
            if (p.get() == skipVol || p.get() == skipMeter
                || p->getPluginType() == "minidawSpectrumTap") continue;
            auto* b = pluginButtons.add(new TextButton(p->getName()));
            body.addAndMakeVisible(b);
            b->setTooltip("Click: editor. Shift-click: reorder insert.");
            b->onClick = [this, p] {
                if (!ModifierKeys::getCurrentModifiers().isShiftDown()) {
                    if (onOpenPlugin) onOpenPlugin(p);
                    return;
                }
                PopupMenu menu;
                menu.addItem(1, "Move earlier");
                menu.addItem(2, "Move later");
                if (Session::supportsLocalPreset(p->getPluginType()))
                    menu.addItem(3, "Save local preset...");
                auto state = s.edit->state;
                menu.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<InspectorPanel>(this), p, state](int choice) {
                    if (!safe || !choice || safe->s.edit->state != state) return;
                    if (choice == 3) {
                        if (safe->onSaveLocalPreset) safe->onSaveLocalPreset(*p);
                        return;
                    }
                    auto parent = p->state.getParent();
                    if (!parent.isValid()) return;
                    auto index = parent.indexOf(p->state);
                    auto dest = jlimit(0, parent.getNumChildren() - 1, index + (choice == 1 ? -1 : 1));
                    safe->beginTransaction("Reorder insert");
                    parent.moveChild(index, dest, &safe->s.edit->getUndoManager());
                    if (safe->onSyncNeeded) safe->onSyncNeeded();
                });
            };
            auto* toggle = bypassButtons.add(new ToggleButton());
            toggle->setToggleState(p->isEnabled(), dontSendNotification);
            body.addAndMakeVisible(toggle);
            toggle->setTooltip("Enable / bypass plugin");
            toggle->onClick = [this, p, toggle] {
                p->setEnabled(toggle->getToggleState());
                syncQuickEffects();
            };
            auto* remove = removeButtons.add(new TextButton("x"));
            body.addAndMakeVisible(remove);
            remove->onClick = [this, p] {
                auto* self = this;
                auto plug = p;
                if (self->onCloseEditors) self->onCloseEditors();
                plug->deleteFromParent();
                MessageManager::callAsync([safe = SafePointer<InspectorPanel>(self)] {
                    if (safe && safe->onSyncNeeded) safe->onSyncNeeded();
                });
            };
        }
    };

    if (s.masterSelected && s.edit) {
        trackTitle.setText("MASTER BUS", dontSendNotification);
        sourceSelector.setSelectedId(sources.size() + 1, dontSendNotification);
        trackName.setText("MASTER", false);
        trackName.setEnabled(false);
        inputs.setEnabled(false);
        mixerRouteBox.setEnabled(false);
        catchMidi.setEnabled(false);
        catchMidi.setToggleState(false, dontSendNotification);
        catchMidi.setButtonText("Catch MIDI");
        arm.setEnabled(false);
        monitor.setEnabled(false);
        mute.setEnabled(false);
        solo.setEnabled(false);
        if (auto v = s.edit->getMasterVolumePlugin()) {
            gain.setValue(v->getVolumeDb(), dontSendNotification);
            pan.setValue(v->getPan(), dontSendNotification);
        }
        buildPluginButtons(s.edit->getMasterPluginList().getPlugins(), s.edit->getMasterVolumePlugin().get(), nullptr);
    } else if (auto* t = s.track()) {
        trackTitle.setText("CHANNEL " + String(s.selectedTrack + 1), dontSendNotification);
        sourceSelector.setSelectedId(s.selectedTrack + 1, dontSendNotification);
        trackName.setEnabled(true);
        inputs.setEnabled(true);
        mixerRouteBox.setEnabled(true);
        catchMidi.setEnabled(true);
        arm.setEnabled(true);
        monitor.setEnabled(true);
        mute.setEnabled(true);
        solo.setEnabled(true);
        trackName.setText(t->getName(), false);
        mute.setToggleState(t->isMuted(false), dontSendNotification);
        solo.setToggleState(t->isSolo(false), dontSendNotification);
        const bool catchingMidi = s.isCatchingMidi(*t);
        const String midiDevName = s.catchMidiDeviceName(*t);
        catchMidi.setToggleState(catchingMidi, dontSendNotification);
        catchMidi.setButtonText(catchingMidi && midiDevName.isNotEmpty()
            ? ("Catch MIDI: " + midiDevName)
            : "Catch MIDI");
        if (auto* v = t->getVolumePlugin()) {
            gain.setValue(v->getVolumeDb(), dontSendNotification);
            pan.setValue(v->getPan(), dontSendNotification);
        }
        inputs.clear(dontSendNotification);
        inputs.addItem("No input", 1);
        int id = 2, current = 1;
        bool armed = false, mon = false;
        s.edit->getTransport().ensureContextAllocated();
        for (auto* in : s.edit->getAllInputDevices()) {
            const bool isMidi = Session::isMidiInput(*in);
            inputs.addItem(String(isMidi ? "[MIDI] " : "[Audio] ") + in->getInputDevice().getName(), id);
            if (te::isOnTargetTrack(*in, *t, 0)) {
                current = id;
                armed = in->isRecordingEnabled(t->itemID);
                mon = (in->getInputDevice().getMonitorMode() != te::InputDevice::MonitorMode::off);
            }
            ++id;
        }
        inputs.setSelectedId(current, dontSendNotification);
        arm.setToggleState(armed, dontSendNotification);

        mixerRouteBox.clear(dontSendNotification);
        mixerRouteBox.addItem("Master (Direct)", 1);
        auto mixChs = s.mixerChannels();
        auto* curDest = t->getOutput().getDestinationTrack();
        int mixSelId = 1;
        for (int i = 0; i < mixChs.size(); ++i) {
            if (mixChs[i] == t) continue;
            mixerRouteBox.addItem(mixChs[i]->getName(), i + 2);
            if (curDest == mixChs[i]) mixSelId = i + 2;
        }
        mixerRouteBox.setSelectedId(mixSelId, dontSendNotification);
        monitor.setToggleState(mon, dontSendNotification);

        buildPluginButtons(t->pluginList.getPlugins(), t->getVolumePlugin(), t->getLevelMeterPlugin());
    }
    syncQuickEffects();
    syncing = false;
    layoutBody();
    repaint();
    body.repaint();
}

void InspectorPanel::paint(Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(.5f);
    g.setColour(Palette::panel);
    g.fillRoundedRectangle(r, 7.0f);
    g.setColour(Palette::border);
    g.drawRoundedRectangle(r, 7.0f, 1.0f);
    g.drawHorizontalLine(32, 1.0f, r.getRight());

    g.setColour(Palette::accent);
    g.setFont(FontOptions(12.0f, Font::bold));
    g.drawText("Inspector", 10, 6, 70, 20, Justification::centredLeft);

    // Active object type pill
    const auto badgeText = kindLabel(activeKind);
    const Rectangle<float> pill(78.0f, 8.0f, 76.0f, 16.0f);
    g.setColour(Palette::accent.withAlpha(.18f));
    g.fillRoundedRectangle(pill, 4.0f);
    g.setColour(Palette::accent.withAlpha(.75f));
    g.setFont(FontOptions(9.5f, Font::bold));
    g.drawText(badgeText, pill.toNearestInt(), Justification::centred);
}

void InspectorPanel::paintBody(Graphics& g) {
    g.fillAll(Palette::panel);
    const int w = body.getWidth();
    if (contextCardHeight > 0) {
        g.setColour(Palette::recessed.withAlpha(.65f));
        g.fillRoundedRectangle(6.0f, 4.0f, (float)(w - 12), (float)contextCardHeight, 6.0f);
        g.setColour(Palette::border);
        g.drawRoundedRectangle(6.0f, 4.0f, (float)(w - 12), (float)contextCardHeight, 6.0f, 1.0f);
    }
    g.setColour(Palette::border);
    g.drawHorizontalLine(trackSectionY - 6, 8.0f, (float)(w - 8));
    g.setColour(Palette::ink.withAlpha(.55f));
    g.setFont(FontOptions(10.0f, Font::bold));
    g.drawText("TRACK / CHANNEL", 10, trackSectionY, 120, 16, Justification::centredLeft);
}

void InspectorPanel::layoutBody() {
    const int vw = jmax(180, bodyViewport.getWidth() - (bodyViewport.isVerticalScrollBarShown() ? 10 : 0));
    const int pad = 12;
    const int cw = jmax(120, vw - pad * 2);
    int y = 10;

    if (activeKind == InspectedKind::AudioClip) {
        objNameEditor.setBounds(pad, y, cw, 24); y += 28;
        objSummary.setBounds(pad, y, cw, 16); y += 20;
        waveformPreview.setBounds(pad, y, cw, 76); y += 82;

        clipStartLabel.setBounds(pad, y, 44, 22); clipStartSlider.setBounds(pad + 44, y, cw - 44, 22); y += 25;
        clipEndLabel.setBounds(pad, y, 44, 22); clipEndSlider.setBounds(pad + 44, y, cw - 44, 22); y += 27;

        clipLoopToggle.setBounds(pad, y, cw, 22); y += 25;
        if (clipLoopInSlider.isVisible()) {
            clipLoopInLabel.setBounds(pad, y, 44, 22); clipLoopInSlider.setBounds(pad + 44, y, cw - 44, 22); y += 25;
            clipLoopOutLabel.setBounds(pad, y, 44, 22); clipLoopOutSlider.setBounds(pad + 44, y, cw - 44, 22); y += 27;
        }
        if (clipTakeBox.isVisible()) {
            clipTakeLabel.setBounds(pad, y, 40, 22);
            clipTakeBox.setBounds(pad + 42, y, cw - 98, 22);
            unpackTakesBtn.setBounds(pad + cw - 52, y, 52, 22);
            y += 27;
        }

        stretchModeBox.setBounds(pad, y, cw - 34, 24);
        stretchResetBtn.setBounds(pad + cw - 30, y, 30, 24);
        y += 28;

        // Bar-fit quick stretch row: FIT [1B] [2B] [4B] [8B] [16B]
        fitBarsLabel.setBounds(pad, y, 26, 22);
        const int barAreaW = cw - 28;
        const int bw5 = (barAreaW - 12) / 5;
        int bx = pad + 28;
        fit1BarBtn.setBounds(bx, y, bw5, 22); bx += bw5 + 3;
        fit2BarBtn.setBounds(bx, y, bw5, 22); bx += bw5 + 3;
        fit4BarBtn.setBounds(bx, y, bw5, 22); bx += bw5 + 3;
        fit8BarBtn.setBounds(bx, y, bw5, 22); bx += bw5 + 3;
        fit16BarBtn.setBounds(bx, y, jmax(24, pad + cw - bx), 22);
        y += 26;

        // Half / Double speed row
        const int hw = (cw - 4) / 2;
        stretchHalfBtn.setBounds(pad, y, hw, 22);
        stretchDoubleBtn.setBounds(pad + hw + 4, y, cw - hw - 4, 22);
        y += 28;

        clipPitchLabel.setBounds(pad, y, 44, 22); clipPitchSlider.setBounds(pad + 44, y, cw - 44, 22); y += 25;
        clipGainLabel.setBounds(pad, y, 44, 22); clipGainSlider.setBounds(pad + 44, y, cw - 44, 22); y += 25;
        clipFadeInLabel.setBounds(pad, y, 48, 22); clipFadeInSlider.setBounds(pad + 48, y, cw - 48, 22); y += 25;
        clipFadeOutLabel.setBounds(pad, y, 48, 22); clipFadeOutSlider.setBounds(pad + 48, y, cw - 48, 22); y += 28;

        int tw = (cw - 8) / 3;
        objMuteBtn.setBounds(pad, y, tw, 24);
        objNormBtn.setBounds(pad + tw + 4, y, tw, 24);
        objRevBtn.setBounds(pad + (tw + 4) * 2, y, cw - (tw + 4) * 2, 24);
        y += 28;
        int bw = (cw - 8) / 3;
        objPrimaryBtn.setBounds(pad, y, bw + 14, 24);
        objSecondaryBtn.setBounds(pad + bw + 18, y, bw - 7, 24);
        objLoopBtn.setBounds(pad + bw * 2 + 15, y, cw - (bw * 2 + 15), 24);
        y += 30;
        contextCardHeight = y - 4;
    } else if (activeKind == InspectedKind::MidiClip) {
        objNameEditor.setBounds(pad, y, cw, 24); y += 28;
        objSummary.setBounds(pad, y, cw, 16); y += 20;
        int bw = (cw - 4) / 2;
        objPrimaryBtn.setBounds(pad, y, bw, 24);
        objSecondaryBtn.setBounds(pad + bw + 4, y, cw - bw - 4, 24);
        y += 28;
        objMuteBtn.setBounds(pad, y, bw, 24);
        objLoopBtn.setBounds(pad + bw + 4, y, cw - bw - 4, 24);
        y += 30;
        contextCardHeight = y - 4;
    } else if (activeKind == InspectedKind::AutomationClip) {
        objSummary.setBounds(pad, y, cw, 20); y += 24;
        int bw = (cw - 4) / 2;
        objStepBtn.setBounds(pad, y, bw, 24);
        objMuteBtn.setBounds(pad + bw + 4, y, cw - bw - 4, 24);
        y += 28;
        int b3 = (cw - 8) / 3;
        objPrimaryBtn.setBounds(pad, y, b3 + 10, 24);
        objSecondaryBtn.setBounds(pad + b3 + 14, y, b3 - 2, 24);
        objLoopBtn.setBounds(pad + b3 * 2 + 16, y, cw - (b3 * 2 + 16), 24);
        y += 30;
        contextCardHeight = y - 4;
    } else if (activeKind == InspectedKind::MultiSelection) {
        objSummary.setBounds(pad, y, cw, 20); y += 24;
        int b3 = (cw - 8) / 3;
        objDupBtn.setBounds(pad, y, b3, 24);
        objCopyBtn.setBounds(pad + b3 + 4, y, b3, 24);
        objLoopBtn.setBounds(pad + (b3 + 4) * 2, y, cw - (b3 + 4) * 2, 24);
        y += 28;
        int b2 = (cw - 8) / 3;
        int x = pad;
        if (objSecondaryBtn.isVisible()) { objSecondaryBtn.setBounds(x, y, b2 + 8, 24); x += b2 + 12; }
        if (objFadesBtn.isVisible()) { objFadesBtn.setBounds(x, y, b2 - 6, 24); x += b2 - 2; }
        objDeleteBtn.setBounds(x, y, jmax(48, pad + cw - x), 24);
        y += 30;
        contextCardHeight = y - 4;
    } else if (activeKind == InspectedKind::Lane) {
        objNameEditor.setBounds(pad, y, cw, 24); y += 28;
        int bw = (cw - 4) / 2;
        objMuteBtn.setBounds(pad, y, bw, 24);
        objSoloBtn.setBounds(pad + bw + 4, y, cw - bw - 4, 24);
        y += 30;
        contextCardHeight = y - 4;
    } else {
        contextCardHeight = 0;
    }

    y += 14;
    trackSectionY = y;
    trackTitle.setBounds(pad + 112, y - 2, jmax(40, cw - 112), 20);
    y += 22;

    sourceSelector.setBounds(pad, y, cw, 24); y += 28;
    mixerRouteLabel.setBounds(pad, y, 42, 24);
    mixerRouteBox.setBounds(pad + 44, y, cw - 44, 24);
    y += 28;
    trackName.setBounds(pad, y, cw, 24); y += 28;
    inputs.setBounds(pad, y, cw - 34, 24);
    trackTools.setBounds(pad + cw - 30, y, 30, 24);
    y += 28;
    catchMidi.setBounds(pad, y, cw, 24);
    y += 28;

    int bw4 = (cw - 12) / 4;
    arm.setBounds(pad, y, bw4, 24);
    monitor.setBounds(pad + bw4 + 4, y, bw4, 24);
    mute.setBounds(pad + (bw4 + 4) * 2, y, bw4, 24);
    solo.setBounds(pad + (bw4 + 4) * 3, y, cw - (bw4 + 4) * 3, 24);
    y += 30;

    gainLabel.setBounds(pad, y, 42, 22); gain.setBounds(pad + 42, y, cw - 42, 22); y += 26;
    panLabel.setBounds(pad, y, 42, 22); pan.setBounds(pad + 42, y, cw - 42, 22); y += 30;

    int fxW = (cw - 6) / 2;
    eqBtn.setBounds(pad, y, fxW, 24);
    compBtn.setBounds(pad + fxW + 6, y, cw - fxW - 6, 24);
    y += 28;
    delayBtn.setBounds(pad, y, fxW, 24);
    reverbBtn.setBounds(pad + fxW + 6, y, cw - fxW - 6, 24);
    y += 32;

    addPluginBtn.setBounds(pad, y, cw, 24); y += 30;
    for (int i = 0; i < pluginButtons.size(); ++i) {
        bypassButtons[i]->setBounds(pad, y, 24, 24);
        pluginButtons[i]->setBounds(pad + 28, y, jmax(40, cw - 58), 24);
        removeButtons[i]->setBounds(pad + cw - 26, y, 26, 24);
        y += 28;
    }

    body.setSize(vw, jmax(bodyViewport.getHeight(), y + 10));
}

void InspectorPanel::resized() {
    hideButton.setBounds(getWidth() - 26, 6, 20, 20);
    floatButton.setBounds(getWidth() - 52, 6, 24, 20);
    dockButton.setBounds(getWidth() - 94, 6, 40, 20);
    bodyViewport.setBounds(2, 34, jmax(100, getWidth() - 4), jmax(60, getHeight() - 38));
    layoutBody();
}

} // namespace minidaw
