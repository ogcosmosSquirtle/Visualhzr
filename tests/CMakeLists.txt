# Measurement accuracy tests (EBU Tech 3341 style) + CPU benchmark of the audio-thread engine.
juce_add_console_app(LumaTests PRODUCT_NAME "LumaTests")
target_sources(LumaTests PRIVATE EngineTests.cpp ${CMAKE_SOURCE_DIR}/plugins/Luma/Source/dsp/MeterEngine.cpp)
target_include_directories(LumaTests PRIVATE ${CMAKE_SOURCE_DIR}/plugins/Luma/Source)
target_compile_definitions(LumaTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_XINPUT=0)
target_link_libraries(LumaTests PRIVATE suite_core suite_assets juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
