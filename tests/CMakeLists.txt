# Measurement accuracy tests (EBU Tech 3341 style) + CPU benchmark of the audio-thread engine.
juce_add_console_app(VisualhzrTests PRODUCT_NAME "VisualhzrTests")
target_sources(VisualhzrTests PRIVATE EngineTests.cpp ${CMAKE_SOURCE_DIR}/plugins/Visualhzr/Source/dsp/MeterEngine.cpp
    ${CMAKE_SOURCE_DIR}/plugins/Visualhzr/Source/dsp/TempoKey.cpp)
target_include_directories(VisualhzrTests PRIVATE ${CMAKE_SOURCE_DIR}/plugins/Visualhzr/Source)
target_compile_definitions(VisualhzrTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_XINPUT=0)
target_link_libraries(VisualhzrTests PRIVATE suite_core suite_assets juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if(WIN32)
    # the order of the pinned windows on the screen, with real windows (no JUCE)
    add_executable(TopMostTest win/TopMostTest.cpp)
    target_compile_definitions(TopMostTest PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(TopMostTest PRIVATE user32 gdi32 dwmapi)
endif()
