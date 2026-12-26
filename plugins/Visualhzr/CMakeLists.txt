# =============================================================================
#  VISUALHZR — real-time audio visualiser / meter
# =============================================================================
set(VHZ_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND VHZ_FORMATS AU)
endif()
if(UNIX AND NOT APPLE)
    list(APPEND VHZ_FORMATS LV2)          # Ardour, Mixbus, Carla, Qtractor ...
endif()
if(SUITE_AAX_SDK_PATH)
    list(APPEND VHZ_FORMATS AAX)          # Pro Tools (needs PACE signing to ship)
endif()

# (macOS puts an icon of any other shape than its own into a grey box)
set(VHZ_ICON icon_1024.png)
if(APPLE)
    set(VHZ_ICON icon_mac_1024.png)
endif()
juce_add_plugin(Visualhzr
    PRODUCT_NAME              "Visualhzr"
    VERSION                   ${PROJECT_VERSION}
    COMPANY_NAME              "${SUITE_COMPANY_NAME}"
    COMPANY_WEBSITE           "${SUITE_COMPANY_URL}"
    COMPANY_COPYRIGHT         "Copyright (c) 2026 ${SUITE_COMPANY_NAME}"
    BUNDLE_ID                 "${SUITE_BUNDLE_PREFIX}.visualhzr"
    PLUGIN_MANUFACTURER_CODE  ${SUITE_MANUFACTURER}
    PLUGIN_CODE               Vhz1
    DESCRIPTION               "Real-time audio visualiser and loudness meter"
    ICON_BIG                  "${CMAKE_SOURCE_DIR}/resources/icon/${VHZ_ICON}"
    ICON_SMALL                "${CMAKE_SOURCE_DIR}/resources/icon/icon_256.png"
    FORMATS                   ${VHZ_FORMATS}
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES           Fx Analyzer
    AU_MAIN_TYPE              kAudioUnitType_Effect
    AAX_CATEGORY              SoundField
    LV2URI                    "urn:visualhzr:visualhzr"
    # macOS asks the user before an app may hear the microphone or the system's sound: without these
    # texts in Info.plist the request is refused silently (the microphone gave pure silence)
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Visualhzr shows what your audio input hears. It never plays it back, and records only when you press REC."
    PLIST_TO_MERGE [=[<plist><dict><key>NSAudioCaptureUsageDescription</key><string>Visualhzr shows what this Mac is playing (System audio). It never plays it back, and records only when you press REC.</string></dict></plist>]=]
    COPY_PLUGIN_AFTER_BUILD   ${SUITE_COPY_AFTER_BUILD})

target_sources(Visualhzr PRIVATE
    Source/PluginProcessor.cpp
    Source/StandaloneApp.cpp
    Source/dsp/MeterEngine.cpp
    Source/dsp/VisualAnalyzer.cpp
    Source/dsp/TempoKey.cpp
    Source/dsp/TempoKeyAnalyzer.cpp
    Source/ui/PluginEditor.cpp
    Source/ui/Views.cpp
    Source/ui/ClassicViews.cpp
    Source/ui/GhostMode.cpp
    Source/ui/MeterBlocks.cpp
    Source/ui/Panels.cpp
    Source/ui/MiniBar.cpp
    Source/ui/Workspace.cpp
    Source/ui/RecordControl.cpp
    Source/ui/WindowGroup.cpp
    Source/ui/Liquid.cpp
    Source/audio/ClipRecorder.cpp)

# "what you hear" capture: WASAPI loopback on Windows, a Core Audio process tap on macOS (14.2+), stub on Linux
if(WIN32)
    target_sources(Visualhzr PRIVATE Source/audio/SystemAudioCapture_win.cpp Source/ui/GhostMode_win.cpp)
elseif(APPLE)
    target_sources(Visualhzr PRIVATE Source/audio/SystemAudioCapture_mac.mm Source/audio/MicPermission_mac.mm
                                     Source/ui/GhostMode_other.cpp)
    set_source_files_properties(Source/audio/SystemAudioCapture_mac.mm Source/audio/MicPermission_mac.mm
                                PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(Visualhzr PRIVATE "-framework CoreAudio" "-framework Foundation" "-framework AVFoundation")
else()
    target_sources(Visualhzr PRIVATE Source/audio/SystemAudioCapture_stub.cpp Source/ui/GhostMode_other.cpp)
endif()

target_include_directories(Visualhzr PRIVATE Source)

target_compile_definitions(Visualhzr PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_XINPUT=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1   # Source/StandaloneApp.cpp: logo first, audio device afterwards
    JUCE_DIRECTSOUND=0                        # Windows: WASAPI only (scanning DirectSound too slowed the start)
    VHZ_VERSION_STRING="${PROJECT_VERSION}"
    VHZ_BUILD_ID="${SUITE_BUILD_ID}")

target_link_libraries(Visualhzr
    PRIVATE
        suite_core
        suite_assets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(SUITE_LTO)
    target_link_libraries(Visualhzr PUBLIC juce::juce_recommended_lto_flags)
endif()
