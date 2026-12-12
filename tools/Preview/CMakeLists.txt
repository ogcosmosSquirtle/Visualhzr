# Preview app: runs Luma with a synthetic programme signal and can save screenshots.
#   LumaPreview [--shot file.png] [--after seconds] [--view 0-5] [--viewB 0-5] [--split]
#               [--theme "Name"] [--size WxH] [--key t|g|h] [--minibar] [--phase] [--hot]
juce_add_gui_app(LumaPreview PRODUCT_NAME "Luma Preview")

set(LUMA_SRC ${CMAKE_SOURCE_DIR}/plugins/Luma/Source)
target_sources(LumaPreview PRIVATE
    Main.cpp
    ${LUMA_SRC}/PluginProcessor.cpp
    ${LUMA_SRC}/dsp/MeterEngine.cpp
    ${LUMA_SRC}/dsp/VisualAnalyzer.cpp
    ${LUMA_SRC}/ui/PluginEditor.cpp
    ${LUMA_SRC}/ui/Views.cpp
    ${LUMA_SRC}/ui/MeterBlocks.cpp
    ${LUMA_SRC}/ui/Panels.cpp
    ${LUMA_SRC}/ui/MiniBar.cpp)
target_include_directories(LumaPreview PRIVATE ${LUMA_SRC})
target_compile_definitions(LumaPreview PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_XINPUT=0 JUCE_MODAL_LOOPS_PERMITTED=0
    JucePlugin_Name="Luma" JUCE_APPLICATION_NAME_STRING="Luma Preview" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
    LUMA_VERSION_STRING="${PROJECT_VERSION}" LUMA_BUILD_ID="${SUITE_BUILD_ID}")
target_link_libraries(LumaPreview PRIVATE
    suite_core suite_assets juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
