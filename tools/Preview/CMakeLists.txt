# Preview app: runs Visualhzr with a synthetic programme signal and can save screenshots.
#   VisualhzrPreview [--shot file.png] [--after seconds] [--view 0-5] [--viewB 0-5] [--split]
#               [--theme "Name"] [--size WxH] [--key t|g|h] [--minibar] [--phase] [--hot]
juce_add_gui_app(VisualhzrPreview PRODUCT_NAME "Visualhzr Preview")

set(VHZ_SRC ${CMAKE_SOURCE_DIR}/plugins/Visualhzr/Source)
target_sources(VisualhzrPreview PRIVATE
    Main.cpp
    ${VHZ_SRC}/PluginProcessor.cpp
    ${VHZ_SRC}/dsp/MeterEngine.cpp
    ${VHZ_SRC}/dsp/VisualAnalyzer.cpp
    ${VHZ_SRC}/dsp/TempoKey.cpp
    ${VHZ_SRC}/dsp/TempoKeyAnalyzer.cpp
    ${VHZ_SRC}/ui/PluginEditor.cpp
    ${VHZ_SRC}/ui/Views.cpp
    ${VHZ_SRC}/ui/ClassicViews.cpp
    ${VHZ_SRC}/ui/GhostMode.cpp
    ${VHZ_SRC}/ui/MeterBlocks.cpp
    ${VHZ_SRC}/ui/Panels.cpp
    ${VHZ_SRC}/ui/MiniBar.cpp
    ${VHZ_SRC}/ui/Workspace.cpp
    ${VHZ_SRC}/ui/RecordControl.cpp
    ${VHZ_SRC}/ui/WindowGroup.cpp
    ${VHZ_SRC}/ui/Liquid.cpp
    ${VHZ_SRC}/audio/ClipRecorder.cpp
    ${VHZ_SRC}/audio/SystemAudioCapture_stub.cpp
    ${VHZ_SRC}/ui/$<IF:$<PLATFORM_ID:Windows>,GhostMode_win.cpp,GhostMode_other.cpp>)
if(MSVC)
    # names in a crash's list of calls (it drags real windows about on the build machine)
    target_compile_options(VisualhzrPreview PRIVATE /Zi)
    target_link_options(VisualhzrPreview PRIVATE /DEBUG /OPT:REF /OPT:ICF /MAP)
endif()
target_include_directories(VisualhzrPreview PRIVATE ${VHZ_SRC})
target_compile_definitions(VisualhzrPreview PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_XINPUT=0 JUCE_MODAL_LOOPS_PERMITTED=0
    JucePlugin_Name="Visualhzr" JUCE_APPLICATION_NAME_STRING="Visualhzr Preview" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
    VHZ_VERSION_STRING="${PROJECT_VERSION}" VHZ_BUILD_ID="${SUITE_BUILD_ID}")
target_link_libraries(VisualhzrPreview PRIVATE
    suite_core suite_assets juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
