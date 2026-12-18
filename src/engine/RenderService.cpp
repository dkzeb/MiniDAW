#include "engine/RenderService.h"
#include "engine/Session.h"
#include "core/TimeUtils.h"

namespace minidaw {

using namespace juce;

RenderService::~RenderService() {
    *alive = false;
    cancel();
}

void RenderService::cancel() {
    activeHandle.reset();
    rendering = false;
}

void RenderService::renderMix(Session& session, const File& dest, bool midi, CompletionCallback onComplete) {
    if (!session.edit) return;
    session.edit->getTransport().stop(false, false);
    if (session.playlist) session.playlist->compileAutomation();

    te::Renderer::Parameters p(*session.edit);
    p.tracksToDo = te::toBitSet(te::getAllTracks(*session.edit));
    p.destFile = dest;
    p.audioFormat = &wavFormat;
    p.bitDepth = 24;
    p.sampleRateForAudio = 48000;
    p.time = { tp(0), tp(session.projectLength() + (midi ? 0 : 2)) };
    p.createMidiFile = midi;
    p.useMasterPlugins = true;
    p.canRenderInMono = false;

    rendering = true;
    auto token = alive;
    activeHandle = te::EditRenderer::render(p, [this, token, cb = std::move(onComplete)](auto result) {
        const bool ok = result.has_value();
        auto message = ok ? "Exported: " + result->getFullPathName() : "Export failed: " + String(result.error());
        MessageManager::callAsync([this, token, ok, message, cb] {
            if (!*token) return;
            rendering = false;
            activeHandle.reset();
            if (cb) cb(ok, message);
        });
    });
}

void RenderService::renderStems(Session& session, const File& folder, CompletionCallback onComplete) {
    if (!session.edit) return;
    Array<te::Track*> tracks;
    for (auto* t : te::getAudioTracks(*session.edit))
        if (!t->getClips().isEmpty()) tracks.add(t);

    if (tracks.isEmpty()) {
        if (onComplete) onComplete(false, "No non-empty tracks to export");
        return;
    }

    session.edit->getTransport().stop(false, false);
    if (session.playlist) session.playlist->compileAutomation();
    rendering = true;
    renderNextStem(session, folder, std::move(tracks), 0, std::move(onComplete));
}

void RenderService::bounceRange(Session& session, te::TimeRange range, const Array<te::Track*>& tracks,
                                const File& dest, CompletionCallback onComplete) {
    if (!session.edit || tracks.isEmpty() || range.getLength().inSeconds() <= 0.01) {
        if (onComplete) onComplete(false, "Nothing selected to bounce");
        return;
    }
    session.edit->getTransport().stop(false, false);
    if (session.playlist) session.playlist->compileAutomation();

    te::Renderer::Parameters p(*session.edit);
    p.tracksToDo = te::toBitSet(tracks);
    p.destFile = dest;
    p.audioFormat = &wavFormat;
    p.bitDepth = 24;
    p.sampleRateForAudio = 48000;
    p.time = range;
    p.createMidiFile = false;
    p.useMasterPlugins = false;
    p.canRenderInMono = false;

    rendering = true;
    auto token = alive;
    activeHandle = te::EditRenderer::render(p, [this, token, cb = std::move(onComplete)](auto result) {
        const bool ok = result.has_value();
        auto message = ok ? result->getFullPathName() : "Bounce failed: " + String(result.error());
        MessageManager::callAsync([this, token, ok, message, cb] {
            if (!*token) return;
            rendering = false;
            activeHandle.reset();
            if (cb) cb(ok, message);
        });
    });
}

void RenderService::renderNextStem(Session& session, File folder, Array<te::Track*> tracks, int index, CompletionCallback onComplete) {
    if (!isPositiveAndBelow(index, tracks.size())) {
        rendering = false;
        activeHandle.reset();
        if (onComplete)
            onComplete(true, "Exported " + String(tracks.size()) + " stems to " + folder.getFullPathName());
        return;
    }

    auto* track = tracks[index];
    auto stemName = File::createLegalFileName(String(index + 1).paddedLeft('0', 2) + " - " + track->getName());

    te::Renderer::Parameters p(*session.edit);
    p.tracksToDo = te::toBitSet(Array<te::Track*>{ track });
    p.destFile = folder.getNonexistentChildFile(stemName, ".wav");
    p.audioFormat = &wavFormat;
    p.bitDepth = 24;
    p.sampleRateForAudio = 48000;
    p.time = { tp(0), tp(session.projectLength() + 2) };
    p.createMidiFile = false;
    p.useMasterPlugins = false;
    p.canRenderInMono = false;

    auto token = alive;
    activeHandle = te::EditRenderer::render(p, [this, &session, token, folder, tracks, index, cb = std::move(onComplete)](auto result) mutable {
        MessageManager::callAsync([this, &session, token, folder, tracks, index, result, cb = std::move(cb)]() mutable {
            if (!*token) return;
            if (!result) {
                rendering = false;
                activeHandle.reset();
                if (cb) cb(false, "Stem export failed: " + String(result.error()));
                return;
            }
            renderNextStem(session, folder, tracks, index + 1, std::move(cb));
        });
    });
}

} // namespace minidaw
