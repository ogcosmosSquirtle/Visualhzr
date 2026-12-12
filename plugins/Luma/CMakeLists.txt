# =============================================================================
#  LUMA — real-time audio visualiser / meter
# =============================================================================
set(LUMA_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND LUMA_FORMATS AU)
endif()
if(UNIX AND NOT APPLE)
    list(APPEND LUMA_FORMATS LV2)          # Ardour, Mixbus, Carla, Qtractor ...
endif()
if(SUITE_AAX_SDK_PATH)
    list(APPEND LUMA_FORMATS AAX)          # Pro Tools (needs PACE signing to ship)
endif()

juce_add_plugin(Luma
    PRODUCT_NAME              "Luma"
    VERSION                   ${PROJECT_VERSION}
    COMPANY_NAME              "${SUITE_COMPANY_NAME}"
    COMPANY_WEBSITE           "${SUITE_COMPANY_URL}"
    BUNDLE_ID                 "${SUITE_BUNDLE_PREFIX}.luma"
    PLUGIN_MANUFACTURER_CODE  ${SUITE_MANUFACTURER}
    PLUGIN_CODE               Lum1
    DESCRIPTION               "Real-time audio visualiser and loudness meter"
    FORMATS                   ${LUMA_FORMATS}
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES           Fx Analyzer
    AU_MAIN_TYPE              kAudioUnitType_Effect
    AAX_CATEGORY              SoundField
    LV2URI                    "urn:lumaaudio:luma"
    COPY_PLUGIN_AFTER_BUILD   ${SUITE_COPY_AFTER_BUILD})

target_sources(Luma PRIVATE
    Source/PluginProcessor.cpp
    Source/dsp/MeterEngine.cpp
    Source/dsp/VisualAnalyzer.cpp
    Source/ui/PluginEditor.cpp
    Source/ui/Views.cpp
    Source/ui/MeterBlocks.cpp
    Source/ui/Panels.cpp
    Source/ui/MiniBar.cpp)

target_include_directories(Luma PRIVATE Source)

target_compile_definitions(Luma PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_XINPUT=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    LUMA_VERSION_STRING="${PROJECT_VERSION}"
    LUMA_BUILD_ID="${SUITE_BUILD_ID}")

target_link_libraries(Luma
    PRIVATE
        suite_core
        suite_assets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(SUITE_LTO)
    target_link_libraries(Luma PUBLIC juce::juce_recommended_lto_flags)
endif()
