# Calm — dynamic resonance suppressor (third plugin; reuses JUCE/build setup, PEQ DSP + GUI code)

add_library(calm_dsp STATIC Source/dsp/CalmEngine.cpp)
target_include_directories(calm_dsp PUBLIC Source)
target_link_libraries(calm_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(calm_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()

if(PEQ_BUILD_TESTS)
  add_executable(calm_tests tests/CalmTests.cpp)
  target_link_libraries(calm_tests PRIVATE calm_dsp Catch2::Catch2WithMain)
  add_test(NAME calm_dsp COMMAND calm_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(CALM_GUI_SOURCES Source/CalmProcessor.cpp Source/CalmParameters.cpp Source/CalmEditor.cpp Source/gui/CalmGraph.cpp
      ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Calm
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Clm1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Calm"
    PLUGIN_NAME "Calm"
    VERSION 2.0.0
    BUNDLE_ID "com.sebaudio.calm"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx EQ HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Calm PRIVATE ${CALM_GUI_SOURCES})
  target_include_directories(Calm PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Calm PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Calm PRIVATE calm_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

  if(PEQ_BUILD_TESTS)
    juce_add_console_app(calm_state_tests PRODUCT_NAME "calm_state_tests")
    target_sources(calm_state_tests PRIVATE tests/CalmStateTests.cpp ${CALM_GUI_SOURCES})
    target_include_directories(calm_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(calm_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 CALM_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Calm" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(calm_state_tests PRIVATE calm_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME calm_state COMMAND calm_state_tests)
  endif()
endif()
add_executable(calm_bench tools/calm_bench.cpp)
target_link_libraries(calm_bench PRIVATE calm_dsp)
