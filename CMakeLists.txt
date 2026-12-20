cmake_minimum_required(VERSION 3.22)
project(MiniDAW VERSION 0.7.5 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(TE_ADD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/tracktion_engine EXCLUDE_FROM_ALL)
juce_add_gui_app(MiniDAW PRODUCT_NAME "MiniDAW" COMPANY_NAME "MiniDAW" NEEDS_CURL FALSE NEEDS_WEB_BROWSER FALSE)
juce_generate_juce_header(MiniDAW)
target_sources(MiniDAW PRIVATE
    src/core/MusicTheory.cpp
    src/platform/PowerInhibitor.cpp
    src/platform/PluginScanner.cpp
    src/platform/Updater.cpp
    src/controllers/NiDisplayProtocol.cpp
    src/controllers/KompleteKontrolS49.cpp
    src/engine/EngineBehaviours.cpp
    src/engine/PlaylistModel.cpp
    src/engine/PresetManager.cpp
    src/engine/RenderService.cpp
    src/engine/Session.cpp
    src/ui/theme/Theme.cpp
    src/ui/theme/Widgets.cpp
    src/ui/editors/PluginEditorWindow.cpp
    src/ui/editors/AutomationEditor.cpp
    src/ui/editors/MidiControllerLane.cpp
    src/ui/editors/PianoRoll.cpp
    src/ui/editors/PianoEditor.cpp
    src/ui/panels/Mixer.cpp
    src/ui/panels/HistoryPanel.cpp
    src/ui/panels/MidiMappingsPanel.cpp
    src/ui/panels/SourceRack.cpp
    src/ui/panels/TransportDisplay.cpp
    src/ui/panels/BrowserPanel.cpp
    src/ui/panels/InspectorPanel.cpp
    src/ui/panels/WindowManager.cpp
    src/app/Workstation.cpp
    src/app/Main.cpp
    src/mcp/McpServer.cpp
    src/testing/SelfTestRunner.cpp)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(MINIDAW_FACTORY_DIR "${CMAKE_CURRENT_BINARY_DIR}/factory-sounds")
add_custom_command(OUTPUT "${MINIDAW_FACTORY_DIR}/generated.stamp"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate-factory-sounds.py" "${MINIDAW_FACTORY_DIR}"
    COMMAND "${CMAKE_COMMAND}" -E touch "${MINIDAW_FACTORY_DIR}/generated.stamp"
    DEPENDS scripts/generate-factory-sounds.py VERBATIM)
add_custom_target(MiniDAWFactorySounds ALL DEPENDS "${MINIDAW_FACTORY_DIR}/generated.stamp")
add_dependencies(MiniDAW MiniDAWFactorySounds)
target_include_directories(MiniDAW PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/signalsmith-stretch/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/signalsmith-linear/include")
target_compile_definitions(MiniDAW PRIVATE
    MINIDAW_VERSION="${PROJECT_VERSION}"
    MINIDAW_BUILD_SOUNDS="${MINIDAW_FACTORY_DIR}"
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
    TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
    TRACKTION_AIR_WINDOWS=0)
target_link_libraries(MiniDAW PRIVATE tracktion::tracktion_engine tracktion::tracktion_graph tracktion::tracktion_core juce::juce_audio_utils)

if(UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(RUBBERBAND REQUIRED IMPORTED_TARGET rubberband)
    set(MINIDAW_RUBBERBAND_INCLUDE "/usr/include/rubberband")
    if(RUBBERBAND_INCLUDE_DIRS)
        list(GET RUBBERBAND_INCLUDE_DIRS 0 _rb_inc)
        if(EXISTS "${_rb_inc}/rubberband/RubberBandStretcher.h")
            set(MINIDAW_RUBBERBAND_INCLUDE "${_rb_inc}/rubberband")
        elseif(EXISTS "${_rb_inc}/RubberBandStretcher.h")
            set(MINIDAW_RUBBERBAND_INCLUDE "${_rb_inc}")
        endif()
    endif()
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/stretch-include/rubberband")
    file(CREATE_LINK "${MINIDAW_RUBBERBAND_INCLUDE}" "${CMAKE_CURRENT_BINARY_DIR}/stretch-include/rubberband/rubberband" SYMBOLIC)
    target_include_directories(MiniDAW PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/stretch-include")
    target_compile_definitions(MiniDAW PRIVATE TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND=1)
    target_link_libraries(MiniDAW PRIVATE PkgConfig::RUBBERBAND atomic)
    pkg_check_modules(LIBUSB IMPORTED_TARGET libusb-1.0)
    if(LIBUSB_FOUND)
        target_compile_definitions(MiniDAW PRIVATE MINIDAW_HAS_LIBUSB=1)
        target_link_libraries(MiniDAW PRIVATE PkgConfig::LIBUSB)
    endif()
endif()

if(MSVC)
    target_compile_options(MiniDAW PRIVATE /utf-8 /bigobj)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    target_compile_options(MiniDAW PRIVATE -march=x86-64 -mtune=generic)
    set(MINIDAW_STARTUP_DIR "" CACHE PATH "Optional directory with generic x86-64 glibc startup objects")
    if(MINIDAW_STARTUP_DIR)
        if(NOT EXISTS "${MINIDAW_STARTUP_DIR}/Scrt1.o")
            message(FATAL_ERROR "MINIDAW_STARTUP_DIR must contain a baseline glibc Scrt1.o")
        endif()
        target_link_options(MiniDAW PRIVATE "-B${MINIDAW_STARTUP_DIR}/")
    endif()
endif()
install(TARGETS MiniDAW RUNTIME DESTINATION bin)
install(DIRECTORY "${MINIDAW_FACTORY_DIR}/" DESTINATION share/minidaw/Sounds PATTERN "*.stamp" EXCLUDE)
if(UNIX AND NOT APPLE)
    install(FILES packaging/minidaw.desktop DESTINATION share/applications)
    install(FILES packaging/minidaw.svg DESTINATION share/icons/hicolor/scalable/apps)
    install(FILES packaging/60-minidaw-ni.rules DESTINATION lib/udev/rules.d)

    # JACK is implemented only in this JUCE translation unit; its public API/ABI
    # does not depend on JUCE_JACK. Keep backend-only flags local to that unit.
    set_source_files_properties(
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tracktion_engine/modules/juce/modules/juce_audio_devices/juce_audio_devices.cpp"
        PROPERTIES COMPILE_DEFINITIONS "JUCE_JACK=1;JUCE_JACK_CLIENT_NAME=\"MiniDAW\"")
endif()
