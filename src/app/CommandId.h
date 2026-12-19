#pragma once

namespace minidaw {

// Typed command identifiers replacing magic numbers in menu dispatch.
enum CommandId : int {
    // Action table commands (1-based menu IDs map to ActionIndex + 1)
    cmdNewProject = 1,
    cmdOpenProject,
    cmdSaveProject,
    cmdSaveProjectAs,
    cmdImportMedia,
    cmdAddAudioTrack,
    cmdAddInstrumentTrack,
    cmdNewMidiClip,
    cmdSplitClip,
    cmdDeleteClip,
    cmdUndo,
    cmdRedo,
    cmdExportWav,
    cmdAudioSettings,
    cmdScanPlugins,
    cmdInsertPlugin,
    cmdLoopSelection,
    cmdFreezeThaw,
    cmdExportMidi,
    cmdZoomIn,
    cmdZoomOut,
    cmdCreateSendBus,
    cmdAutomationMenu,
    cmdClipFades,
    cmdRefreshIO,
    cmdOutputRouting,
    cmdDeleteTrack,
    cmdHistory,
    cmdAddLane,
    cmdAutomationClip,
    cmdDuplicateClip,
    cmdCopyClip,
    cmdPasteClip,
    cmdSelectAllClips,
    cmdInstrumentRack,
    cmdMixerBus,

    // View / window commands
    cmdShowMixer = 1001,
    cmdOpenPiano = 1002,
    cmdFocusArrangement = 1003,
    cmdToggleFullscreen = 1004,
    cmdToggleMonoInputs = 1005,
    cmdOpenChannelRack = 1006,

    // Clip / lane / automation commands
    cmdOpenAutomation = 1100,
    cmdRouteSource = 1101,
    cmdRenameLane = 1102,
    cmdRetargetAutomation = 1103,

    // Docking commands
    cmdToggleBrowser = 1201,
    cmdDockBrowser = 1202,
    cmdFloatBrowser = 1203,
    cmdFloatInspector = 1204,
    cmdDockInspector = 1205,
    cmdToggleInspector = 1206,
    cmdSwitchInspectorSide = 1207,

    // Clip effects / tools / help / export
    cmdNormaliseClip = 1301,
    cmdMidiNoteTools = 1302,
    cmdUserGuide = 1303,
    cmdResetStretch = 1304,
    cmdReverseClip = 1305,
    cmdOpenWaveEditor = 1306,
    cmdExportStems = 1307,
    cmdCheckUpdates = 1308,
    cmdVersionInfo = 1309,
    cmdAllClipsStretchDefault = 1310,
    cmdAllClipsStretchDisable = 1311,
    cmdAllClipsResetStretch = 1312,
    cmdBounceSelection = 1313,
    cmdCountInOff = 1314,
    cmdCountIn1Bar = 1315,
    cmdCountIn2Bar = 1316,
    cmdTogglePunch = 1317,
    cmdToggleMidiLearn = 1318,
    cmdMidiMappings = 1319,

    // Time-stretch mode range [1400, 1420) for selection, [1420, 1440) for all clips
    cmdTimeStretchBase = 1400,
    cmdTimeStretchEnd = 1420,
    cmdAllClipsStretchBase = 1420,
    cmdAllClipsStretchEnd = 1440
};

} // namespace minidaw
