#include "mcp/McpServer.h"

#include <algorithm>
#include <cmath>

namespace minidaw {

using namespace juce;

namespace {

var makeObj(std::initializer_list<std::pair<Identifier, var>> props) {
    auto* obj = new DynamicObject();
    for (const auto& kv : props)
        obj->setProperty(kv.first, kv.second);
    return var(obj);
}

var makeSchema(std::initializer_list<std::pair<Identifier, var>> props,
               std::initializer_list<const char*> required = {}) {
    auto* propsObj = new DynamicObject();
    for (const auto& kv : props)
        propsObj->setProperty(kv.first, kv.second);

    Array<var> reqArr;
    for (const char* r : required)
        reqArr.add(String(r));

    auto* schema = new DynamicObject();
    schema->setProperty("type", "object");
    schema->setProperty("properties", var(propsObj));
    if (!reqArr.isEmpty())
        schema->setProperty("required", var(reqArr));
    return var(schema);
}

var propType(const char* type, const char* desc = nullptr) {
    auto* o = new DynamicObject();
    o->setProperty("type", String(type));
    if (desc != nullptr)
        o->setProperty("description", String(desc));
    return var(o);
}

var makeToolDef(const char* name, const char* description, var inputSchema) {
    return makeObj({
        {"name", String(name)},
        {"description", String(description)},
        {"inputSchema", inputSchema}
    });
}

String toCompactJson(const var& v) {
    return JSON::toString(v, true);
}

} // namespace

//==============================================================================
// McpServer
//==============================================================================
McpServer::McpServer(Session& session, std::function<void()> onStateChanged)
    : session_(session)
    , onStateChanged_(std::move(onStateChanged)) {}

void McpServer::notifyChanged() {
    if (onStateChanged_)
        onStateChanged_();
}

te::AudioTrack* McpServer::trackAt(int index) const {
    if (!session_.edit)
        return nullptr;
    auto tracks = te::getAudioTracks(*session_.edit);
    if (index < 0 || index >= tracks.size())
        return nullptr;
    return tracks[index];
}

te::PluginList* McpServer::pluginListFor(const var& args, bool& isMasterOut) const {
    isMasterOut = false;
    if (!session_.edit)
        return nullptr;
    const bool masterFlag = static_cast<bool>(args.getProperty("master", false));
    const int idx = args.hasProperty("track_index") ? static_cast<int>(args.getProperty("track_index", -1)) : -1;
    if (masterFlag || idx < 0) {
        isMasterOut = true;
        return &session_.edit->getMasterPluginList();
    }
    if (auto* t = trackAt(idx))
        return &t->pluginList;
    return nullptr;
}

int McpServer::runStdio(std::istream& in, std::ostream& out) {
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        const std::string reply = handleRequest(line);
        if (!reply.empty()) {
            out << reply << "\n";
            out.flush();
        }
    }
    return 0;
}

int McpServer::runStdioProxy(int port, std::istream& in, std::ostream& out) {
    StreamingSocket sock;
    if (!sock.connect("127.0.0.1", port, 3000)) {
        std::cerr << "MiniDAW MCP proxy: could not connect to 127.0.0.1:" << port << "\n";
        return 1;
    }

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        const std::string payload = line + "\n";
        if (sock.write(payload.data(), static_cast<int>(payload.size())) < 0)
            break;

        // Notifications don't return a reply
        auto parsed = JSON::parse(String(line));
        if (auto* obj = parsed.getDynamicObject()) {
            const String method = obj->getProperty("method").toString();
            if (method.startsWith("notifications/"))
                continue;
        }

        // Read newline-delimited response
        std::string resp;
        char ch = 0;
        while (sock.waitUntilReady(true, 15000) == 1) {
            const int n = sock.read(&ch, 1, false);
            if (n <= 0)
                return 0;
            if (ch == '\n')
                break;
            resp.push_back(ch);
        }
        if (!resp.empty()) {
            out << resp << "\n";
            out.flush();
        }
    }
    return 0;
}

std::string McpServer::handleRequest(const std::string& rawJson) {
    var parsed;
    const auto parseRes = JSON::parse(String::fromUTF8(rawJson.data(), static_cast<int>(rawJson.size())), parsed);
    if (parseRes.failed() || !parsed.isObject()) {
        return toCompactJson(makeObj({
            {"jsonrpc", "2.0"},
            {"id", var()},
            {"error", makeObj({{"code", -32700}, {"message", "Parse error: " + parseRes.getErrorMessage()}})}
        })).toStdString();
    }

    auto* req = parsed.getDynamicObject();
    const var id = req->hasProperty("id") ? req->getProperty("id") : var();
    const String method = req->getProperty("method").toString();

    if (method.startsWith("notifications/"))
        return {};

    auto makeOk = [&](var result) {
        return toCompactJson(makeObj({
            {"jsonrpc", "2.0"},
            {"id", id},
            {"result", result}
        })).toStdString();
    };

    auto makeErr = [&](int code, const String& msg) {
        return toCompactJson(makeObj({
            {"jsonrpc", "2.0"},
            {"id", id},
            {"error", makeObj({{"code", code}, {"message", msg}})}
        })).toStdString();
    };

    if (method == "initialize") {
        return makeOk(makeObj({
            {"protocolVersion", "2024-11-05"},
            {"capabilities", makeObj({{"tools", makeObj({})}})},
            {"serverInfo", makeObj({{"name", "minidaw"}, {"version", String(MINIDAW_VERSION)}})}
        }));
    }

    if (method == "ping")
        return makeOk(makeObj({}));

    if (method == "tools/list")
        return makeOk(buildToolsList());

    if (method == "tools/call") {
        const var params = req->getProperty("params");
        const String toolName = params.getProperty("name", "").toString();
        const var args = params.getProperty("arguments", makeObj({}));

        bool isError = false;
        const var toolPayload = dispatchTool(toolName, args, isError);

        Array<var> content;
        content.add(makeObj({
            {"type", "text"},
            {"text", toolPayload.isString() ? toolPayload.toString() : toCompactJson(toolPayload)}
        }));

        return makeOk(makeObj({
            {"content", var(content)},
            {"isError", isError}
        }));
    }

    return makeErr(-32601, "Method not found: " + method);
}

var McpServer::buildToolsList() const {
    Array<var> tools;
    tools.add(makeToolDef("get_project_state",
        "Inspect the current MiniDAW project: tempo, transport, tracks, clips, mixer levels, and plugins.",
        makeSchema({})));
    tools.add(makeToolDef("new_project",
        "Create a fresh empty MiniDAW project.",
        makeSchema({})));
    tools.add(makeToolDef("open_project",
        "Open an existing .tracktionedit project file.",
        makeSchema({{"path", propType("string", "Absolute path to .tracktionedit file")}}, {"path"})));
    tools.add(makeToolDef("save_project",
        "Save the current project (optionally to a new .tracktionedit path).",
        makeSchema({{"path", propType("string", "Optional destination path")}})));
    tools.add(makeToolDef("transport_control",
        "Control DAW transport: play, stop, record, seek, or configure loop range.",
        makeSchema({
            {"action", propType("string", "play | stop | record | seek | loop")},
            {"position_seconds", propType("number", "Playhead position in seconds (for seek)")},
            {"loop_enabled", propType("boolean", "Enable/disable looping")},
            {"loop_start_seconds", propType("number", "Loop start in seconds")},
            {"loop_end_seconds", propType("number", "Loop end in seconds")}
        }, {"action"})));
    tools.add(makeToolDef("set_tempo",
        "Set the project tempo in BPM (20..300).",
        makeSchema({{"bpm", propType("number", "Tempo in beats per minute")}}, {"bpm"})));
    tools.add(makeToolDef("set_time_signature",
        "Set time signature (e.g. '4/4', '3/4', '6/8') at a beat position.",
        makeSchema({
            {"signature", propType("string", "Time signature like 4/4, 3/4, 6/8")},
            {"beat", propType("number", "Beat position (default 0)")}
        }, {"signature"})));
    tools.add(makeToolDef("add_track",
        "Add a new MIDI track, audio track, bus track, or send channel.",
        makeSchema({
            {"kind", propType("string", "midi | audio | bus | send")},
            {"name", propType("string", "Optional track name")}
        }, {"kind"})));
    tools.add(makeToolDef("delete_track",
        "Delete an audio/MIDI track by index.",
        makeSchema({{"track_index", propType("integer")}}, {"track_index"})));
    tools.add(makeToolDef("set_track_mixer",
        "Adjust track name, volume (dB), pan (-1..1), mute, or solo.",
        makeSchema({
            {"track_index", propType("integer", "0-based audio track index")},
            {"name", propType("string")},
            {"volume_db", propType("number", "-60..+6 dB")},
            {"pan", propType("number", "-1.0 (L) .. +1.0 (R)")},
            {"mute", propType("boolean")},
            {"solo", propType("boolean")}
        }, {"track_index"})));
    tools.add(makeToolDef("set_master_mixer",
        "Adjust master bus volume (dB) and pan (-1..1).",
        makeSchema({
            {"volume_db", propType("number", "-60..+6 dB")},
            {"pan", propType("number", "-1.0..+1.0")}
        })));
    tools.add(makeToolDef("route_send",
        "Route a source track to a send channel with gain in dB.",
        makeSchema({
            {"source_track_index", propType("integer")},
            {"send_track_index", propType("integer")},
            {"gain_db", propType("number", "Send level in dB (default -12)")}
        }, {"source_track_index", "send_track_index"})));
    tools.add(makeToolDef("add_midi_clip",
        "Create a MIDI clip on a track at the given beat position and length.",
        makeSchema({
            {"track_index", propType("integer")},
            {"start_beats", propType("number", "Start position in beats (default 0)")},
            {"length_beats", propType("number", "Clip length in beats (default 4)")},
            {"name", propType("string")}
        }, {"track_index"})));
    tools.add(makeToolDef("get_midi_notes",
        "Read all MIDI notes in a MIDI clip.",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")}
        }, {"track_index", "clip_index"})));
    tools.add(makeToolDef("add_midi_notes",
        "Add MIDI notes to a MIDI clip (pitch 0..127, start_beats relative to clip, length_beats, velocity 1..127).",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer", "0-based clip index on track")},
            {"notes", propType("array", "Array of {pitch, start_beats, length_beats, velocity}")}
        }, {"track_index", "clip_index", "notes"})));
    tools.add(makeToolDef("clear_midi_notes",
        "Remove all MIDI notes from a MIDI clip.",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")}
        }, {"track_index", "clip_index"})));
    tools.add(makeToolDef("quantize_midi_clip",
        "Quantize MIDI notes in a clip to a beat grid with optional strength (0..1) and swing (0..1).",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")},
            {"grid_beats", propType("number", "Grid step in beats, e.g. 0.25 for 1/16, 0.5 for 1/8")},
            {"strength", propType("number", "0.0..1.0 (default 1.0)")},
            {"swing", propType("number", "0.0..1.0 (default 0.0)")}
        }, {"track_index", "clip_index"})));
    tools.add(makeToolDef("add_midi_cc",
        "Add MIDI CC automation events (e.g. CC1 Mod Wheel, CC74 Filter) to a MIDI clip.",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")},
            {"controller", propType("integer", "CC number 0..127")},
            {"events", propType("array", "Array of {beat, value (0..127)}")}
        }, {"track_index", "clip_index", "controller", "events"})));
    tools.add(makeToolDef("edit_clip",
        "Move, trim, gain-adjust, mute, split, or duplicate an audio or MIDI clip.",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")},
            {"start_seconds", propType("number")},
            {"length_seconds", propType("number")},
            {"gain_db", propType("number", "Audio clip gain in dB")},
            {"mute", propType("boolean")},
            {"split_at_seconds", propType("number", "Split clip at project time in seconds")},
            {"duplicate", propType("boolean", "Duplicate clip immediately after original")}
        }, {"track_index", "clip_index"})));
    tools.add(makeToolDef("stretch_clip",
        "Time-stretch an audio clip: fit to bars, scale length, toggle auto-tempo, or reset stretch.",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")},
            {"fit_bars", propType("number", "Fit clip duration to exact bar count")},
            {"scale", propType("number", "Multiply clip length by factor (e.g. 0.5 or 2.0)")},
            {"auto_tempo", propType("boolean", "Enable/disable tempo-synced stretching")},
            {"reset", propType("boolean", "Reset stretch to original speed")}
        }, {"track_index", "clip_index"})));
    tools.add(makeToolDef("delete_clip",
        "Delete a clip from a track.",
        makeSchema({
            {"track_index", propType("integer")},
            {"clip_index", propType("integer")}
        }, {"track_index", "clip_index"})));
    tools.add(makeToolDef("list_plugins",
        "List plugins and automatable parameters on a track or Master bus (omit track_index or set master=true for Master), and optionally list known VST3/LV2 plugins.",
        makeSchema({
            {"track_index", propType("integer", "0-based track index, or -1 for Master")},
            {"master", propType("boolean", "Inspect Master bus plugins")},
            {"include_available", propType("boolean", "Include scanned VST3/LV2 plugins")}
        })));
    tools.add(makeToolDef("add_plugin",
        "Insert a built-in Tracktion plugin or scanned VST3/LV2 plugin (e.g. 'Strauss FREON') on a track or Master bus.",
        makeSchema({
            {"track_index", propType("integer", "0-based track index, or -1 for Master")},
            {"master", propType("boolean", "Insert onto Master bus")},
            {"type", propType("string", "Built-in plugin type or external plugin name")}
        }, {"type"})));
    tools.add(makeToolDef("delete_plugin",
        "Remove a plugin from a track or Master bus by plugin_index.",
        makeSchema({
            {"track_index", propType("integer", "0-based track index, or -1 for Master")},
            {"master", propType("boolean")},
            {"plugin_index", propType("integer")}
        }, {"plugin_index"})));
    tools.add(makeToolDef("set_plugin_parameter",
        "Set a plugin parameter by name or index (normalized 0..1) or toggle plugin bypass on a track or Master bus.",
        makeSchema({
            {"track_index", propType("integer", "0-based track index, or -1 for Master")},
            {"master", propType("boolean")},
            {"plugin_index", propType("integer")},
            {"param_name", propType("string")},
            {"param_index", propType("integer")},
            {"value", propType("number", "Normalized 0.0..1.0")},
            {"bypass", propType("boolean")}
        }, {"plugin_index"})));
    tools.add(makeToolDef("add_automation_points",
        "Write automation curve points to a plugin parameter on a track or Master bus.",
        makeSchema({
            {"track_index", propType("integer", "0-based track index, or -1 for Master")},
            {"master", propType("boolean")},
            {"plugin_index", propType("integer")},
            {"param_name", propType("string")},
            {"param_index", propType("integer")},
            {"points", propType("array", "Array of {time_seconds, value (0..1), curve (-1..1 optional)}")}
        }, {"plugin_index", "points"})));
    tools.add(makeToolDef("clear_automation",
        "Clear automation curve points on a plugin parameter.",
        makeSchema({
            {"track_index", propType("integer", "0-based track index, or -1 for Master")},
            {"master", propType("boolean")},
            {"plugin_index", propType("integer")},
            {"param_name", propType("string")},
            {"param_index", propType("integer")}
        }, {"plugin_index"})));
    tools.add(makeToolDef("add_mixer_channel",
        "Add an FL-style mixer channel with optional dock ('left'|'center'|'right') and group name.",
        makeSchema({
            {"name", propType("string")},
            {"dock", propType("string", "left | center | right")},
            {"group", propType("string")}
        })));
    tools.add(makeToolDef("assign_to_mixer_channel",
        "Route a source track to a mixer channel (or pass mixer_track_index=-1 for Master).",
        makeSchema({
            {"source_track_index", propType("integer")},
            {"mixer_track_index", propType("integer")}
        }, {"source_track_index", "mixer_track_index"})));
    tools.add(makeToolDef("load_preset",
        "Load a local .trkpreset / Tracktion XML preset file onto the selected track.",
        makeSchema({
            {"track_index", propType("integer")},
            {"path", propType("string", "Absolute path to preset file")}
        }, {"path"})));
    tools.add(makeToolDef("configure_recording",
        "Configure count-in bars (0|1|2), punch in/out, mono inputs, and per-track Catch MIDI.",
        makeSchema({
            {"count_in_bars", propType("integer", "0, 1, or 2 bars")},
            {"punch_in_out", propType("boolean")},
            {"mono_inputs", propType("boolean")},
            {"catch_midi_track_index", propType("integer")},
            {"catch_midi_enabled", propType("boolean")}
        })));
    tools.add(makeToolDef("import_audio",
        "Import an audio file (WAV/FLAC/OGG/MP3) onto a track.",
        makeSchema({
            {"track_index", propType("integer")},
            {"path", propType("string", "Absolute path to audio file")}
        }, {"track_index", "path"})));
    tools.add(makeToolDef("render_mix",
        "Render the current project mix to a WAV (or MIDI) file.",
        makeSchema({
            {"output_path", propType("string", "Absolute destination file path")},
            {"midi", propType("boolean", "Export MIDI instead of WAV (default false)")}
        }, {"output_path"})));
    tools.add(makeToolDef("render_stems",
        "Render every track in the project as an individual WAV stem in output_dir.",
        makeSchema({{"output_dir", propType("string", "Destination folder for stem WAV files")}}, {"output_dir"})));
    tools.add(makeToolDef("undo", "Undo the last project edit.", makeSchema({})));
    tools.add(makeToolDef("redo", "Redo the last undone project edit.", makeSchema({})));

    return makeObj({{"tools", var(tools)}});
}

var McpServer::dispatchTool(const String& name, const var& args, bool& isError) {
    if (name == "get_project_state")    return toolGetProjectState();
    if (name == "new_project")          return toolNewProject();
    if (name == "open_project")         return toolOpenProject(args, isError);
    if (name == "save_project")         return toolSaveProject(args, isError);
    if (name == "transport_control")    return toolTransportControl(args, isError);
    if (name == "set_tempo")            return toolSetTempo(args, isError);
    if (name == "set_time_signature")   return toolSetTimeSignature(args, isError);
    if (name == "add_track")            return toolAddTrack(args, isError);
    if (name == "delete_track")         return toolDeleteTrack(args, isError);
    if (name == "set_track_mixer")      return toolSetTrackMixer(args, isError);
    if (name == "set_master_mixer")     return toolSetMasterMixer(args, isError);
    if (name == "route_send")           return toolRouteSend(args, isError);
    if (name == "add_midi_clip")        return toolAddMidiClip(args, isError);
    if (name == "get_midi_notes")       return toolGetMidiNotes(args, isError);
    if (name == "add_midi_notes")       return toolAddMidiNotes(args, isError);
    if (name == "clear_midi_notes")       return toolClearMidiNotes(args, isError);
    if (name == "quantize_midi_clip")     return toolQuantizeMidiClip(args, isError);
    if (name == "add_midi_cc")            return toolAddMidiCC(args, isError);
    if (name == "edit_clip")              return toolEditClip(args, isError);
    if (name == "stretch_clip")           return toolStretchClip(args, isError);
    if (name == "delete_clip")            return toolDeleteClip(args, isError);
    if (name == "list_plugins")           return toolListPlugins(args, isError);
    if (name == "add_plugin")             return toolAddPlugin(args, isError);
    if (name == "delete_plugin")          return toolDeletePlugin(args, isError);
    if (name == "set_plugin_parameter")   return toolSetPluginParameter(args, isError);
    if (name == "add_automation_points")  return toolAddAutomationPoints(args, isError);
    if (name == "clear_automation")       return toolClearAutomation(args, isError);
    if (name == "add_mixer_channel")      return toolAddMixerChannel(args, isError);
    if (name == "assign_to_mixer_channel")return toolAssignToMixerChannel(args, isError);
    if (name == "load_preset")            return toolLoadPreset(args, isError);
    if (name == "configure_recording")    return toolConfigureRecording(args, isError);
    if (name == "import_audio")           return toolImportAudio(args, isError);
    if (name == "render_mix")             return toolRenderMix(args, isError);
    if (name == "render_stems")           return toolRenderStems(args, isError);
    if (name == "undo")                 return toolUndoRedo(false);
    if (name == "redo")                 return toolUndoRedo(true);

    isError = true;
    return String("Unknown tool: " + name);
}

var McpServer::toolGetProjectState() const {
    if (!session_.edit)
        return makeObj({{"error", "No active edit"}});

    auto& edit = *session_.edit;
    auto& transport = edit.getTransport();
    const double bpm = edit.tempoSequence.getBpmAt(te::TimePosition::fromSeconds(0.0));

    Array<var> trackArr;
    auto tracks = te::getAudioTracks(edit);
    for (int i = 0; i < tracks.size(); ++i) {
        auto* t = tracks[i];
        float volDb = 0.0f;
        float pan = 0.0f;
        if (auto* vp = t->getVolumePlugin()) {
            volDb = vp->getVolumeDb();
            pan = vp->getPan();
        }

        Array<var> clipsArr;
        for (int c = 0; c < t->getClips().size(); ++c) {
            auto* clip = t->getClips()[c];
            clipsArr.add(makeObj({
                {"index", c},
                {"name", clip->getName()},
                {"type", dynamic_cast<te::MidiClip*>(clip) ? "midi" : "audio"},
                {"startSeconds", clip->getPosition().getStart().inSeconds()},
                {"lengthSeconds", clip->getPosition().getLength().inSeconds()}
            }));
        }

        Array<var> plugsArr;
        auto plugs = t->pluginList.getPlugins();
        for (int p = 0; p < plugs.size(); ++p) {
            plugsArr.add(makeObj({
                {"index", p},
                {"name", plugs[p]->getName()},
                {"type", plugs[p]->getPluginType()},
                {"enabled", plugs[p]->isEnabled()}
            }));
        }

        trackArr.add(makeObj({
            {"index", i},
            {"name", t->getName()},
            {"mute", t->isMuted(false)},
            {"solo", t->isSolo(false)},
            {"volumeDb", volDb},
            {"pan", pan},
            {"isMixerChannel", Session::isMixerChannel(t)},
            {"isSendChannel", Session::isSendChannel(t)},
            {"clips", var(clipsArr)},
            {"plugins", var(plugsArr)}
        }));
    }

    return makeObj({
        {"file", session_.file.getFullPathName()},
        {"bpm", bpm},
        {"projectLengthSeconds", session_.projectLength()},
        {"selectedTrack", session_.selectedTrack},
        {"transport", makeObj({
            {"playing", transport.isPlaying()},
            {"recording", transport.isRecording()},
            {"positionSeconds", transport.getPosition().inSeconds()},
            {"looping", transport.looping.get()},
            {"loopStartSeconds", transport.loopPoint1.get().inSeconds()},
            {"loopEndSeconds", transport.loopPoint2.get().inSeconds()}
        })},
        {"tracks", var(trackArr)}
    });
}

var McpServer::toolNewProject() {
    auto tmpFile = File::getSpecialLocation(File::tempDirectory)
        .getNonexistentChildFile("MiniDAW-Untitled", ".tracktionedit");
    auto next = te::createEmptyEdit(session_.engine, tmpFile);
    session_.replaceEdit(std::move(next));
    session_.file = File();
    session_.selectedTrack = 0;
    notifyChanged();
    return makeObj({{"ok", true}, {"message", "Created new empty project"}});
}

var McpServer::toolOpenProject(const var& args, bool& isError) {
    const File f(args.getProperty("path", "").toString());
    if (!f.existsAsFile()) {
        isError = true;
        return String("Project file not found: " + f.getFullPathName());
    }
    if (!session_.open(f)) {
        isError = true;
        return String("Failed to open project: " + f.getFullPathName());
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"file", session_.file.getFullPathName()}});
}

var McpServer::toolSaveProject(const var& args, bool& isError) {
    const String p = args.getProperty("path", "").toString();
    const bool ok = p.isNotEmpty() ? session_.saveAs(File(p)) : session_.save();
    if (!ok) {
        isError = true;
        return String("Failed to save project (provide 'path' for untitled projects).");
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"file", session_.file.getFullPathName()}});
}

var McpServer::toolTransportControl(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    auto& transport = session_.edit->getTransport();
    const String action = args.getProperty("action", "").toString().toLowerCase();

    if (action == "play") {
        transport.play(false);
    } else if (action == "stop") {
        transport.stop(false, false);
    } else if (action == "record") {
        transport.record(false);
    } else if (action == "seek") {
        const double pos = std::max(0.0, static_cast<double>(args.getProperty("position_seconds", 0.0)));
        transport.setPosition(te::TimePosition::fromSeconds(pos));
    } else if (action == "loop") {
        if (args.hasProperty("loop_enabled"))
            transport.looping = static_cast<bool>(args.getProperty("loop_enabled", false));
        if (args.hasProperty("loop_start_seconds") && args.hasProperty("loop_end_seconds")) {
            const double s = std::max(0.0, static_cast<double>(args.getProperty("loop_start_seconds", 0.0)));
            const double e = std::max(s + 0.1, static_cast<double>(args.getProperty("loop_end_seconds", s + 4.0)));
            transport.setLoopRange({te::TimePosition::fromSeconds(s), te::TimePosition::fromSeconds(e)});
        }
    } else {
        isError = true;
        return String("Invalid transport action: " + action);
    }

    notifyChanged();
    return makeObj({
        {"ok", true},
        {"playing", transport.isPlaying()},
        {"recording", transport.isRecording()},
        {"positionSeconds", transport.getPosition().inSeconds()},
        {"looping", transport.looping.get()}
    });
}

var McpServer::toolSetTempo(const var& args, bool& isError) {
    const double bpm = static_cast<double>(args.getProperty("bpm", 0.0));
    if (bpm < 20.0 || bpm > 300.0) {
        isError = true;
        return String("BPM must be between 20 and 300.");
    }
    session_.setBpm(bpm);
    notifyChanged();
    return makeObj({{"ok", true}, {"bpm", bpm}});
}

var McpServer::toolSetTimeSignature(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    const String sig = args.getProperty("signature", "4/4").toString();
    const double beat = std::max(0.0, static_cast<double>(args.getProperty("beat", 0.0)));
    session_.setMeterAt(te::BeatPosition::fromBeats(beat), sig);
    notifyChanged();
    return makeObj({{"ok", true}, {"signature", sig}, {"beat", beat}});
}

var McpServer::toolAddTrack(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    const String kind = args.getProperty("kind", "midi").toString().toLowerCase();
    const String name = args.getProperty("name", "").toString();

    if (kind == "bus") {
        session_.addBus();
    } else if (kind == "send") {
        auto* s = session_.addSendChannel(name);
        if (!s) { isError = true; return String("Failed to create send channel."); }
        auto tracks = te::getAudioTracks(*session_.edit);
        const int idx = tracks.indexOf(s);
        notifyChanged();
        return makeObj({{"ok", true}, {"trackIndex", idx}, {"name", s->getName()}});
    } else if (kind == "midi" || kind == "audio") {
        session_.addTrack(kind == "midi");
    } else {
        isError = true;
        return String("Invalid track kind (expected midi, audio, bus, or send): " + kind);
    }

    auto tracks = te::getAudioTracks(*session_.edit);
    const int idx = std::clamp(session_.selectedTrack, 0, std::max(0, tracks.size() - 1));
    if (auto* t = trackAt(idx)) {
        if (name.isNotEmpty())
            t->setName(name);
    }
    notifyChanged();
    return makeObj({
        {"ok", true},
        {"trackIndex", idx},
        {"name", trackAt(idx) ? trackAt(idx)->getName() : String()}
    });
}

var McpServer::toolDeleteTrack(const var& args, bool& isError) {
    const int idx = static_cast<int>(args.getProperty("track_index", -1));
    auto* t = trackAt(idx);
    if (!t || !session_.edit) { isError = true; return String("Invalid track_index"); }
    const String name = t->getName();
    session_.edit->deleteTrack(t);
    notifyChanged();
    return makeObj({{"ok", true}, {"deletedTrack", name}});
}

var McpServer::toolSetMasterMixer(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    auto vp = session_.edit->getMasterVolumePlugin();
    if (!vp) { isError = true; return String("No master volume plugin found."); }
    if (args.hasProperty("volume_db"))
        vp->setVolumeDb(jlimit(-60.0f, 6.0f, static_cast<float>(args.getProperty("volume_db", 0.0))));
    if (args.hasProperty("pan"))
        vp->setPan(jlimit(-1.0f, 1.0f, static_cast<float>(args.getProperty("pan", 0.0))));
    notifyChanged();
    return makeObj({{"ok", true}, {"volumeDb", vp->getVolumeDb()}, {"pan", vp->getPan()}});
}

var McpServer::toolRouteSend(const var& args, bool& isError) {
    auto* src = trackAt(static_cast<int>(args.getProperty("source_track_index", -1)));
    auto* dst = trackAt(static_cast<int>(args.getProperty("send_track_index", -1)));
    if (!src || !dst) { isError = true; return String("Invalid source_track_index or send_track_index."); }
    const float gainDb = jlimit(-60.0f, 6.0f, static_cast<float>(args.getProperty("gain_db", -12.0)));
    if (!session_.routeSend(*src, *dst, gainDb)) {
        isError = true;
        return String("Failed to route send.");
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"source", src->getName()}, {"send", dst->getName()}, {"gainDb", gainDb}});
}

var McpServer::toolSetTrackMixer(const var& args, bool& isError) {
    const int idx = static_cast<int>(args.getProperty("track_index", -1));
    auto* t = trackAt(idx);
    if (!t) {
        isError = true;
        return String("Invalid track_index: " + String(idx));
    }

    if (args.hasProperty("name"))
        t->setName(args.getProperty("name", "").toString());
    if (args.hasProperty("mute"))
        t->setMute(static_cast<bool>(args.getProperty("mute", false)));
    if (args.hasProperty("solo"))
        t->setSolo(static_cast<bool>(args.getProperty("solo", false)));
    if (auto* vp = t->getVolumePlugin()) {
        if (args.hasProperty("volume_db")) {
            const float db = jlimit(-60.0f, 6.0f, static_cast<float>(args.getProperty("volume_db", 0.0)));
            vp->setVolumeDb(db);
        }
        if (args.hasProperty("pan")) {
            const float pan = jlimit(-1.0f, 1.0f, static_cast<float>(args.getProperty("pan", 0.0)));
            vp->setPan(pan);
        }
    }

    notifyChanged();
    return makeObj({
        {"ok", true},
        {"trackIndex", idx},
        {"name", t->getName()},
        {"mute", t->isMuted(false)},
        {"solo", t->isSolo(false)},
        {"volumeDb", t->getVolumePlugin() ? t->getVolumePlugin()->getVolumeDb() : 0.0f},
        {"pan", t->getVolumePlugin() ? t->getVolumePlugin()->getPan() : 0.0f}
    });
}

var McpServer::toolAddMidiClip(const var& args, bool& isError) {
    const int idx = static_cast<int>(args.getProperty("track_index", -1));
    auto* t = trackAt(idx);
    if (!t || !session_.edit) {
        isError = true;
        return String("Invalid track_index: " + String(idx));
    }

    const double startBeats = std::max(0.0, static_cast<double>(args.getProperty("start_beats", 0.0)));
    const double lenBeats = std::max(0.25, static_cast<double>(args.getProperty("length_beats", 4.0)));
    const String name = args.getProperty("name", "MIDI Clip").toString();

    const auto startPos = session_.edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeats));
    const auto endPos = session_.edit->tempoSequence.toTime(te::BeatPosition::fromBeats(startBeats + lenBeats));

    auto clip = t->insertMIDIClip(name, {startPos, endPos}, nullptr);
    if (!clip) {
        isError = true;
        return String("Failed to create MIDI clip.");
    }

    const int clipIdx = t->getClips().indexOf(clip.get());
    session_.selectedTrack = idx;
    session_.selectedClip = clip;
    notifyChanged();
    return makeObj({
        {"ok", true},
        {"trackIndex", idx},
        {"clipIndex", clipIdx},
        {"name", clip->getName()}
    });
}

var McpServer::toolAddMidiNotes(const var& args, bool& isError) {
    const int trackIdx = static_cast<int>(args.getProperty("track_index", -1));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    auto* t = trackAt(trackIdx);
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true;
        return String("Invalid track_index or clip_index.");
    }

    auto* midiClip = dynamic_cast<te::MidiClip*>(t->getClips()[clipIdx]);
    if (!midiClip) {
        isError = true;
        return String("Selected clip is not a MIDI clip.");
    }

    const var notesVar = args.getProperty("notes", var());
    if (!notesVar.isArray()) {
        isError = true;
        return String("'notes' must be an array.");
    }

    auto& seq = midiClip->getSequence();
    int added = 0;
    for (const auto& n : *notesVar.getArray()) {
        const int pitch = jlimit(0, 127, static_cast<int>(n.getProperty("pitch", 60)));
        const double startB = std::max(0.0, static_cast<double>(n.getProperty("start_beats", 0.0)));
        const double lenB = std::max(0.0625, static_cast<double>(n.getProperty("length_beats", 1.0)));
        const int vel = jlimit(1, 127, static_cast<int>(n.getProperty("velocity", 100)));
        seq.addNote(pitch, te::BeatPosition::fromBeats(startB), te::BeatDuration::fromBeats(lenB), vel, 0, nullptr);
        ++added;
    }

    notifyChanged();
    return makeObj({{"ok", true}, {"notesAdded", added}, {"totalNotes", seq.getNumNotes()}});
}

var McpServer::toolGetMidiNotes(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* midiClip = dynamic_cast<te::MidiClip*>(t->getClips()[clipIdx]);
    if (!midiClip) { isError = true; return String("Selected clip is not a MIDI clip."); }

    Array<var> notesArr;
    for (auto* n : midiClip->getSequence().getNotes()) {
        notesArr.add(makeObj({
            {"pitch", n->getNoteNumber()},
            {"startBeats", n->getStartBeat().inBeats()},
            {"lengthBeats", n->getLengthBeats().inBeats()},
            {"velocity", n->getVelocity()}
        }));
    }
    return makeObj({{"notes", var(notesArr)}, {"count", notesArr.size()}});
}

var McpServer::toolClearMidiNotes(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* midiClip = dynamic_cast<te::MidiClip*>(t->getClips()[clipIdx]);
    if (!midiClip) { isError = true; return String("Selected clip is not a MIDI clip."); }
    midiClip->getSequence().clear(nullptr);
    notifyChanged();
    return makeObj({{"ok", true}, {"totalNotes", 0}});
}

var McpServer::toolQuantizeMidiClip(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* midiClip = dynamic_cast<te::MidiClip*>(t->getClips()[clipIdx]);
    if (!midiClip) { isError = true; return String("Selected clip is not a MIDI clip."); }

    const double grid = std::max(0.0625, static_cast<double>(args.getProperty("grid_beats", 0.25)));
    const double strength = jlimit(0.0, 1.0, static_cast<double>(args.getProperty("strength", 1.0)));
    const double swing = jlimit(0.0, 1.0, static_cast<double>(args.getProperty("swing", 0.0)));

    auto& seq = midiClip->getSequence();
    int moved = 0;
    for (auto* n : seq.getNotes()) {
        const double b = n->getStartBeat().inBeats();
        const double stepIdx = std::round(b / grid);
        double snapped = stepIdx * grid;
        if ((static_cast<int>(std::llround(stepIdx)) & 1) != 0)
            snapped += grid * 0.33 * swing;
        const double nextB = b + (snapped - b) * strength;
        n->setStartAndLength(te::BeatPosition::fromBeats(std::max(0.0, nextB)), n->getLengthBeats(), nullptr);
        ++moved;
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"notesQuantized", moved}, {"gridBeats", grid}});
}

var McpServer::toolAddMidiCC(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* midiClip = dynamic_cast<te::MidiClip*>(t->getClips()[clipIdx]);
    if (!midiClip) { isError = true; return String("Selected clip is not a MIDI clip."); }

    const int cc = jlimit(0, 127, static_cast<int>(args.getProperty("controller", 1)));
    const var events = args.getProperty("events", var());
    if (!events.isArray()) { isError = true; return String("'events' must be an array."); }

    auto& seq = midiClip->getSequence();
    int added = 0;
    for (const auto& ev : *events.getArray()) {
        const double beat = std::max(0.0, static_cast<double>(ev.getProperty("beat", 0.0)));
        const int val = jlimit(0, 127, static_cast<int>(ev.getProperty("value", 64)));
        seq.addControllerEvent(te::BeatPosition::fromBeats(beat), cc, val << 7, nullptr);
        ++added;
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"controller", cc}, {"eventsAdded", added}});
}

var McpServer::toolEditClip(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* clip = t->getClips()[clipIdx];

    if (args.hasProperty("start_seconds")) {
        const double s = std::max(0.0, static_cast<double>(args.getProperty("start_seconds", 0.0)));
        clip->setStart(te::TimePosition::fromSeconds(s), false, true);
    }
    if (args.hasProperty("length_seconds")) {
        const double len = std::max(0.05, static_cast<double>(args.getProperty("length_seconds", 1.0)));
        clip->setLength(te::TimeDuration::fromSeconds(len), true);
    }
    if (args.hasProperty("mute"))
        clip->setMuted(static_cast<bool>(args.getProperty("mute", false)));
    if (args.hasProperty("gain_db")) {
        if (auto* ac = dynamic_cast<te::AudioClipBase*>(clip))
            ac->setGainDB(jlimit(-48.0f, 24.0f, static_cast<float>(args.getProperty("gain_db", 0.0))));
    }
    if (args.hasProperty("split_at_seconds")) {
        const double at = static_cast<double>(args.getProperty("split_at_seconds", 0.0));
        t->splitClip(*clip, te::TimePosition::fromSeconds(at));
    }
    if (static_cast<bool>(args.getProperty("duplicate", false))) {
        auto copyState = clip->state.createCopy();
        const auto nextStart = clip->getPosition().getEnd();
        copyState.setProperty(te::IDs::start, nextStart.inSeconds(), nullptr);
        t->state.addChild(copyState, -1, nullptr);
    }

    notifyChanged();
    return makeObj({
        {"ok", true},
        {"clipName", clip->getName()},
        {"startSeconds", clip->getPosition().getStart().inSeconds()},
        {"lengthSeconds", clip->getPosition().getLength().inSeconds()},
        {"muted", clip->isMuted()}
    });
}

var McpServer::toolStretchClip(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* ac = dynamic_cast<te::AudioClipBase*>(t->getClips()[clipIdx]);
    if (!ac) { isError = true; return String("Selected clip is not an audio clip."); }

    if (static_cast<bool>(args.getProperty("reset", false))) {
        session_.resetClipStretch(*ac);
    } else {
        if (args.hasProperty("auto_tempo")) {
            const bool en = static_cast<bool>(args.getProperty("auto_tempo", true));
            session_.setClipStretchMode(*ac, en ? te::TimeStretcher::defaultMode : te::TimeStretcher::disabled, en);
        }
        if (args.hasProperty("fit_bars"))
            session_.fitClipToBars(*ac, std::max(0.25, static_cast<double>(args.getProperty("fit_bars", 4.0))), false);
        if (args.hasProperty("scale"))
            session_.scaleClipStretch(*ac, jlimit(0.125, 8.0, static_cast<double>(args.getProperty("scale", 1.0))));
    }

    notifyChanged();
    return makeObj({
        {"ok", true},
        {"lengthSeconds", ac->getPosition().getLength().inSeconds()},
        {"autoTempo", ac->getAutoTempo()}
    });
}

var McpServer::toolDeleteClip(const var& args, bool& isError) {
    auto* t = trackAt(static_cast<int>(args.getProperty("track_index", -1)));
    const int clipIdx = static_cast<int>(args.getProperty("clip_index", -1));
    if (!t || clipIdx < 0 || clipIdx >= t->getClips().size()) {
        isError = true; return String("Invalid track_index or clip_index.");
    }
    auto* clip = t->getClips()[clipIdx];
    const String cname = clip->getName();
    clip->removeFromParent();
    notifyChanged();
    return makeObj({{"ok", true}, {"deletedClip", cname}});
}

var McpServer::toolListPlugins(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }

    Array<var> activePlugins;
    bool isMaster = false;
    if (auto* pl = pluginListFor(args, isMaster)) {
        auto plugs = pl->getPlugins();
        for (int p = 0; p < plugs.size(); ++p) {
            Array<var> paramsArr;
            auto params = plugs[p]->getAutomatableParameters();
            for (int k = 0; k < params.size(); ++k) {
                paramsArr.add(makeObj({
                    {"index", k},
                    {"name", params[k]->getParameterName()},
                    {"value", params[k]->getCurrentNormalisedValue()}
                }));
            }
            activePlugins.add(makeObj({
                {"index", p},
                {"name", plugs[p]->getName()},
                {"type", plugs[p]->getPluginType()},
                {"enabled", plugs[p]->isEnabled()},
                {"parameters", var(paramsArr)}
            }));
        }
    } else if (args.hasProperty("track_index")) {
        isError = true;
        return String("Invalid track_index");
    }

    auto* res = new DynamicObject();
    res->setProperty("target", isMaster ? String("master") : String("track"));
    res->setProperty("plugins", var(activePlugins));

    if (static_cast<bool>(args.getProperty("include_available", false))) {
        Array<var> avail;
        for (const auto& desc : session_.engine.getPluginManager().knownPluginList.getTypes()) {
            avail.add(makeObj({
                {"name", desc.name},
                {"format", desc.pluginFormatName},
                {"manufacturer", desc.manufacturerName},
                {"isInstrument", desc.isInstrument}
            }));
        }
        res->setProperty("availableExternalPlugins", var(avail));
    }

    return var(res);
}

var McpServer::toolAddPlugin(const var& args, bool& isError) {
    const String type = args.getProperty("type", "").toString();
    bool isMaster = false;
    auto* pl = pluginListFor(args, isMaster);
    if (!pl || type.isEmpty()) {
        isError = true;
        return String("Invalid target track/master or empty plugin type.");
    }

    session_.masterSelected = isMaster;
    if (!isMaster)
        session_.selectedTrack = static_cast<int>(args.getProperty("track_index", 0));

    PluginDescription matchedDesc;
    bool foundExternal = false;
    for (const auto& desc : session_.engine.getPluginManager().knownPluginList.getTypes()) {
        if (desc.name.equalsIgnoreCase(type)) {
            matchedDesc = desc;
            foundExternal = true;
            break;
        }
    }

    const int beforeCount = pl->getPlugins().size();
    if (foundExternal)
        session_.addPlugin(te::ExternalPlugin::xmlTypeName, matchedDesc);
    else
        session_.addPlugin(type);

    const int afterCount = pl->getPlugins().size();
    if (afterCount <= beforeCount) {
        isError = true;
        return String("Could not insert plugin '" + type + "' onto " + (isMaster ? "Master" : "track") + ".");
    }

    notifyChanged();
    return makeObj({
        {"ok", true},
        {"target", isMaster ? String("master") : String("track")},
        {"pluginCount", afterCount},
        {"type", foundExternal ? matchedDesc.name : type}
    });
}

var McpServer::toolDeletePlugin(const var& args, bool& isError) {
    bool isMaster = false;
    auto* pl = pluginListFor(args, isMaster);
    const int plugIdx = static_cast<int>(args.getProperty("plugin_index", -1));
    if (!pl) { isError = true; return String("Invalid target track/master"); }
    auto plugs = pl->getPlugins();
    if (plugIdx < 0 || plugIdx >= plugs.size()) { isError = true; return String("Invalid plugin_index"); }
    auto plug = plugs[plugIdx];
    const String pname = plug->getName();
    plug->deleteFromParent();
    notifyChanged();
    return makeObj({{"ok", true}, {"deletedPlugin", pname}});
}

var McpServer::toolSetPluginParameter(const var& args, bool& isError) {
    bool isMaster = false;
    auto* pl = pluginListFor(args, isMaster);
    const int plugIdx = static_cast<int>(args.getProperty("plugin_index", -1));
    if (!pl) { isError = true; return String("Invalid target track/master"); }

    auto plugs = pl->getPlugins();
    if (plugIdx < 0 || plugIdx >= plugs.size()) {
        isError = true;
        return String("Invalid plugin_index");
    }
    auto plug = plugs[plugIdx];

    if (args.hasProperty("bypass"))
        plug->setEnabled(!static_cast<bool>(args.getProperty("bypass", false)));

    if (args.hasProperty("value")) {
        const float normVal = jlimit(0.0f, 1.0f, static_cast<float>(args.getProperty("value", 0.0)));
        te::AutomatableParameter::Ptr target;
        auto params = plug->getAutomatableParameters();

        if (args.hasProperty("param_index")) {
            const int pIdx = static_cast<int>(args.getProperty("param_index", -1));
            if (pIdx >= 0 && pIdx < params.size())
                target = params[pIdx];
        } else if (args.hasProperty("param_name")) {
            const String pname = args.getProperty("param_name", "").toString();
            for (auto p : params) {
                if (p->getParameterName().equalsIgnoreCase(pname)) {
                    target = p;
                    break;
                }
            }
        }

        if (!target) {
            isError = true;
            return String("Parameter not found on plugin '" + plug->getName() + "'.");
        }
        target->setNormalisedParameter(normVal, sendNotificationSync);
    }

    notifyChanged();
    return makeObj({
        {"ok", true},
        {"plugin", plug->getName()},
        {"enabled", plug->isEnabled()}
    });
}

var McpServer::toolAddAutomationPoints(const var& args, bool& isError) {
    bool isMaster = false;
    auto* pl = pluginListFor(args, isMaster);
    const int plugIdx = static_cast<int>(args.getProperty("plugin_index", -1));
    if (!pl) { isError = true; return String("Invalid target track/master"); }
    auto plugs = pl->getPlugins();
    if (plugIdx < 0 || plugIdx >= plugs.size()) { isError = true; return String("Invalid plugin_index"); }

    auto params = plugs[plugIdx]->getAutomatableParameters();
    te::AutomatableParameter::Ptr target;
    if (args.hasProperty("param_index")) {
        const int pIdx = static_cast<int>(args.getProperty("param_index", -1));
        if (pIdx >= 0 && pIdx < params.size()) target = params[pIdx];
    } else if (args.hasProperty("param_name")) {
        const String pname = args.getProperty("param_name", "").toString();
        for (auto p : params)
            if (p->getParameterName().equalsIgnoreCase(pname)) { target = p; break; }
    }
    if (!target) { isError = true; return String("Parameter not found for automation."); }

    const var pts = args.getProperty("points", var());
    if (!pts.isArray()) { isError = true; return String("'points' must be an array."); }

    auto& curve = target->getCurve();
    int added = 0;
    for (const auto& pt : *pts.getArray()) {
        const double tSec = std::max(0.0, static_cast<double>(pt.getProperty("time_seconds", 0.0)));
        const float normVal = jlimit(0.0f, 1.0f, static_cast<float>(pt.getProperty("value", 0.5)));
        const float c = jlimit(-1.0f, 1.0f, static_cast<float>(pt.getProperty("curve", 0.0)));
        const float phys = target->valueRange.convertFrom0to1(normVal);
        curve.addPoint(te::TimePosition::fromSeconds(tSec), phys, c, nullptr);
        ++added;
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"parameter", target->getParameterName()}, {"pointsAdded", added}, {"totalPoints", curve.getNumPoints()}});
}

var McpServer::toolClearAutomation(const var& args, bool& isError) {
    bool isMaster = false;
    auto* pl = pluginListFor(args, isMaster);
    const int plugIdx = static_cast<int>(args.getProperty("plugin_index", -1));
    if (!pl) { isError = true; return String("Invalid target track/master"); }
    auto plugs = pl->getPlugins();
    if (plugIdx < 0 || plugIdx >= plugs.size()) { isError = true; return String("Invalid plugin_index"); }

    auto params = plugs[plugIdx]->getAutomatableParameters();
    te::AutomatableParameter::Ptr target;
    if (args.hasProperty("param_index")) {
        const int pIdx = static_cast<int>(args.getProperty("param_index", -1));
        if (pIdx >= 0 && pIdx < params.size()) target = params[pIdx];
    } else if (args.hasProperty("param_name")) {
        const String pname = args.getProperty("param_name", "").toString();
        for (auto p : params)
            if (p->getParameterName().equalsIgnoreCase(pname)) { target = p; break; }
    }
    if (!target) { isError = true; return String("Parameter not found."); }
    target->getCurve().clear(nullptr);
    notifyChanged();
    return makeObj({{"ok", true}, {"parameter", target->getParameterName()}, {"totalPoints", 0}});
}

var McpServer::toolAddMixerChannel(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    const String name = args.getProperty("name", "").toString();
    const String dock = args.getProperty("dock", "center").toString();
    auto* ch = session_.addMixerChannel(name, dock);
    if (!ch) { isError = true; return String("Failed to create mixer channel."); }
    if (args.hasProperty("group"))
        Session::setMixerGroup(*ch, args.getProperty("group", "").toString());
    auto tracks = te::getAudioTracks(*session_.edit);
    notifyChanged();
    return makeObj({{"ok", true}, {"trackIndex", tracks.indexOf(ch)}, {"name", ch->getName()}, {"dock", Session::mixerDock(*ch)}});
}

var McpServer::toolAssignToMixerChannel(const var& args, bool& isError) {
    auto* src = trackAt(static_cast<int>(args.getProperty("source_track_index", -1)));
    const int mixerIdx = static_cast<int>(args.getProperty("mixer_track_index", -1));
    if (!src) { isError = true; return String("Invalid source_track_index."); }
    auto* dst = (mixerIdx >= 0) ? trackAt(mixerIdx) : nullptr;
    session_.assignToMixerChannel(*src, dst);
    notifyChanged();
    return makeObj({{"ok", true}, {"source", src->getName()}, {"destination", dst ? dst->getName() : String("Master")}});
}

var McpServer::toolLoadPreset(const var& args, bool& isError) {
    const File f(args.getProperty("path", "").toString());
    if (!f.existsAsFile()) { isError = true; return String("Preset file not found: " + f.getFullPathName()); }
    if (args.hasProperty("track_index"))
        session_.selectedTrack = static_cast<int>(args.getProperty("track_index", 0));
    if (!session_.loadLocalPreset(f)) { isError = true; return String("Failed to load preset: " + f.getFullPathName()); }
    notifyChanged();
    return makeObj({{"ok", true}, {"preset", f.getFileName()}});
}

var McpServer::toolConfigureRecording(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    if (args.hasProperty("count_in_bars")) {
        const int bars = static_cast<int>(args.getProperty("count_in_bars", 0));
        auto mode = te::Edit::CountIn::none;
        if (bars == 1) mode = te::Edit::CountIn::oneBar;
        else if (bars >= 2) mode = te::Edit::CountIn::twoBar;
        session_.setCountInMode(mode);
    }
    if (args.hasProperty("punch_in_out"))
        session_.setPunchInOut(static_cast<bool>(args.getProperty("punch_in_out", false)));
    if (args.hasProperty("mono_inputs"))
        session_.setMonoAudioInputs(static_cast<bool>(args.getProperty("mono_inputs", true)));
    if (args.hasProperty("catch_midi_track_index")) {
        auto* t = trackAt(static_cast<int>(args.getProperty("catch_midi_track_index", -1)));
        if (!t) { isError = true; return String("Invalid catch_midi_track_index."); }
        session_.setCatchMidi(*t, static_cast<bool>(args.getProperty("catch_midi_enabled", true)));
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"punchInOut", session_.punchInOut()}, {"monoInputs", session_.monoAudioInputs()}});
}

var McpServer::toolRenderStems(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    const File dir(args.getProperty("output_dir", "").toString());
    if (dir == File()) { isError = true; return String("Missing output_dir."); }
    dir.createDirectory();

    const double len = std::max(1.0, session_.projectLength());
    const te::TimeRange range{te::TimePosition::fromSeconds(0.0), te::TimePosition::fromSeconds(len)};
    auto tracks = te::getAudioTracks(*session_.edit);
    Array<var> renderedFiles;

    for (int i = 0; i < tracks.size(); ++i) {
        auto* t = tracks[i];
        if (t->getClips().isEmpty())
            continue;
        const String safeName = File::createLegalFileName(String(i + 1).paddedLeft('0', 2) + "_" + t->getName()) + ".wav";
        const File dest = dir.getChildFile(safeName);
        Array<te::Track*> single;
        single.add(t);
        const bool ok = te::Renderer::renderToFile("MiniDAW MCP Stem", dest, *session_.edit, range,
                                                   te::toBitSet(single), true, true, {}, false);
        if (ok && dest.existsAsFile())
            renderedFiles.add(dest.getFullPathName());
    }
    return makeObj({{"ok", true}, {"stemsRendered", renderedFiles.size()}, {"files", var(renderedFiles)}});
}

var McpServer::toolImportAudio(const var& args, bool& isError) {
    const int idx = static_cast<int>(args.getProperty("track_index", -1));
    const File f(args.getProperty("path", "").toString());
    if (!trackAt(idx) || !f.existsAsFile()) {
        isError = true;
        return String("Invalid track_index or audio file not found.");
    }
    session_.selectedTrack = idx;
    if (!session_.importFile(f)) {
        isError = true;
        return String("Failed to import audio file: " + f.getFullPathName());
    }
    notifyChanged();
    return makeObj({{"ok", true}, {"trackIndex", idx}, {"file", f.getFullPathName()}});
}

var McpServer::toolRenderMix(const var& args, bool& isError) {
    if (!session_.edit) { isError = true; return String("No active edit"); }
    const File dest(args.getProperty("output_path", "").toString());
    if (dest == File()) {
        isError = true;
        return String("Missing output_path.");
    }
    const bool midi = static_cast<bool>(args.getProperty("midi", false));
    dest.getParentDirectory().createDirectory();

    const double len = std::max(1.0, session_.projectLength());
    const te::TimeRange range{te::TimePosition::fromSeconds(0.0), te::TimePosition::fromSeconds(len)};
    const bool ok = te::Renderer::renderToFile("MiniDAW MCP Render", dest, *session_.edit, range,
                                               te::toBitSet(te::getAllTracks(*session_.edit)),
                                               true, true, {}, midi);
    if (!ok || !dest.existsAsFile()) {
        isError = true;
        return String("Render failed for: " + dest.getFullPathName());
    }

    return makeObj({
        {"ok", true},
        {"outputPath", dest.getFullPathName()},
        {"bytes", static_cast<int64>(dest.getSize())},
        {"durationSeconds", len}
    });
}

var McpServer::toolUndoRedo(bool redo) {
    session_.undo(redo);
    notifyChanged();
    return makeObj({{"ok", true}, {"action", redo ? "redo" : "undo"}});
}

//==============================================================================
// McpTcpBridge (127.0.0.1 only, marshals to JUCE MessageManager)
//==============================================================================
McpTcpBridge::McpTcpBridge(Session& session, int port, std::function<void()> onStateChanged)
    : Thread("MiniDAW-MCP-Bridge")
    , server_(session, std::move(onStateChanged))
    , port_(port) {}

McpTcpBridge::~McpTcpBridge() {
    stop();
}

bool McpTcpBridge::start() {
    listener_ = std::make_unique<StreamingSocket>();
    if (!listener_->createListener(port_, "127.0.0.1")) {
        listener_.reset();
        return false;
    }
    running_.store(true);
    startThread();
    return true;
}

void McpTcpBridge::stop() {
    running_.store(false);
    signalThreadShouldExit();
    if (listener_)
        listener_->close();
    stopThread(2000);
    listener_.reset();
}

void McpTcpBridge::run() {
    while (!threadShouldExit() && running_.load()) {
        if (!listener_)
            break;
        if (listener_->waitUntilReady(true, 250) == 1) {
            if (auto* rawClient = listener_->waitForNextConnection())
                handleClient(std::unique_ptr<StreamingSocket>(rawClient));
        }
    }
}

void McpTcpBridge::handleClient(std::unique_ptr<StreamingSocket> client) {
    std::string line;
    char ch = 0;
    while (!threadShouldExit() && running_.load() && client && client->isConnected()) {
        const int ready = client->waitUntilReady(true, 250);
        if (ready < 0)
            break;
        if (ready == 0)
            continue;

        const int n = client->read(&ch, 1, false);
        if (n <= 0)
            break;
        if (ch == '\r')
            continue;
        if (ch != '\n') {
            line.push_back(ch);
            continue;
        }
        if (line.empty())
            continue;

        std::string reqCopy = std::move(line);
        line.clear();

        // Marshal onto JUCE MessageManager thread so UI & Session mutations are thread-safe
        std::string reply;
        WaitableEvent done;
        MessageManager::callAsync([this, &reqCopy, &reply, &done] {
            reply = server_.handleRequest(reqCopy);
            done.signal();
        });
        done.wait(15000);

        if (!reply.empty()) {
            reply.push_back('\n');
            if (client->write(reply.data(), static_cast<int>(reply.size())) < 0)
                break;
        }
    }
}

} // namespace minidaw
