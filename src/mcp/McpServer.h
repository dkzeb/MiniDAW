#pragma once

#include "engine/Session.h"

#include <JuceHeader.h>
#include <functional>
#include <iostream>
#include <memory>
#include <string>

namespace minidaw {

/**
 * Built-in Model Context Protocol (MCP 2024-11-05) JSON-RPC 2.0 Server for MiniDAW.
 *
 * Threading & RT safety:
 *  - handleRequest() MUST be invoked on the JUCE MessageManager thread (or single-threaded
 *    in headless --mcp mode). It never allocates or locks on the real-time audio thread.
 *  - McpTcpBridge runs socket I/O on a background thread bound strictly to 127.0.0.1 and
 *    marshals every tool call onto the MessageManager via MessageManager::callAsync.
 */
class McpServer {
public:
    explicit McpServer(Session& session, std::function<void()> onStateChanged = {});

    std::string handleRequest(const std::string& rawJson);
    int runStdio(std::istream& in = std::cin, std::ostream& out = std::cout);

    // Thin stdio <-> localhost TCP proxy so stdio MCP hosts can control a live MiniDAW GUI.
    static int runStdioProxy(int port, std::istream& in = std::cin, std::ostream& out = std::cout);

private:
    juce::var buildToolsList() const;
    juce::var dispatchTool(const juce::String& name, const juce::var& args, bool& isError);

    juce::var toolGetProjectState() const;
    juce::var toolNewProject();
    juce::var toolOpenProject(const juce::var& args, bool& isError);
    juce::var toolSaveProject(const juce::var& args, bool& isError);
    juce::var toolTransportControl(const juce::var& args, bool& isError);
    juce::var toolSetTempo(const juce::var& args, bool& isError);
    juce::var toolAddTrack(const juce::var& args, bool& isError);
    juce::var toolDeleteTrack(const juce::var& args, bool& isError);
    juce::var toolSetTrackMixer(const juce::var& args, bool& isError);
    juce::var toolSetMasterMixer(const juce::var& args, bool& isError);
    juce::var toolSetTimeSignature(const juce::var& args, bool& isError);
    juce::var toolRouteSend(const juce::var& args, bool& isError);
    juce::var toolAddMidiClip(const juce::var& args, bool& isError);
    juce::var toolGetMidiNotes(const juce::var& args, bool& isError);
    juce::var toolAddMidiNotes(const juce::var& args, bool& isError);
    juce::var toolClearMidiNotes(const juce::var& args, bool& isError);
    juce::var toolQuantizeMidiClip(const juce::var& args, bool& isError);
    juce::var toolAddMidiCC(const juce::var& args, bool& isError);
    juce::var toolEditClip(const juce::var& args, bool& isError);
    juce::var toolStretchClip(const juce::var& args, bool& isError);
    juce::var toolDeleteClip(const juce::var& args, bool& isError);
    juce::var toolListPlugins(const juce::var& args, bool& isError);
    juce::var toolAddPlugin(const juce::var& args, bool& isError);
    juce::var toolDeletePlugin(const juce::var& args, bool& isError);
    juce::var toolSetPluginParameter(const juce::var& args, bool& isError);
    juce::var toolAddAutomationPoints(const juce::var& args, bool& isError);
    juce::var toolClearAutomation(const juce::var& args, bool& isError);
    juce::var toolAddMixerChannel(const juce::var& args, bool& isError);
    juce::var toolAssignToMixerChannel(const juce::var& args, bool& isError);
    juce::var toolLoadPreset(const juce::var& args, bool& isError);
    juce::var toolConfigureRecording(const juce::var& args, bool& isError);
    juce::var toolImportAudio(const juce::var& args, bool& isError);
    juce::var toolRenderMix(const juce::var& args, bool& isError);
    juce::var toolRenderStems(const juce::var& args, bool& isError);
    juce::var toolUndoRedo(bool redo);

    te::AudioTrack* trackAt(int index) const;
    te::PluginList* pluginListFor(const juce::var& args, bool& isMasterOut) const;
    void notifyChanged();

    Session& session_;
    std::function<void()> onStateChanged_;
};

/**
 * Localhost-only (127.0.0.1) TCP JSON-RPC bridge for controlling a live MiniDAW GUI session.
 */
class McpTcpBridge : private juce::Thread {
public:
    McpTcpBridge(Session& session, int port, std::function<void()> onStateChanged = {});
    ~McpTcpBridge() override;

    bool start();
    void stop();
    int port() const noexcept { return port_; }
    bool isRunning() const noexcept { return running_.load(); }

private:
    void run() override;
    void handleClient(std::unique_ptr<juce::StreamingSocket> client);

    McpServer server_;
    int port_ = 7849;
    std::unique_ptr<juce::StreamingSocket> listener_;
    std::atomic<bool> running_{false};
};

} // namespace minidaw
