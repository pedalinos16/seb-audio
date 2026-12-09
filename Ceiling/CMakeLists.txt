# Ceiling — mastering limiter (reuses PEQ's DSP library: oversampler, true peak, loudness)
add_library(ceiling_dsp STATIC Source/dsp/CeilingEngine.cpp)
target_include_directories(ceiling_dsp PUBLIC Source)
target_link_libraries(ceiling_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(ceiling_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(ceiling_tests tests/CeilingTests.cpp)
  target_link_libraries(ceiling_tests PRIVATE ceiling_dsp Catch2::Catch2WithMain)
  add_test(NAME ceiling_dsp COMMAND ceiling_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(CEILING_GUI_SOURCES Source/CeilingProcessor.cpp Source/CeilingParameters.cpp Source/CeilingEditor.cpp Source/gui/CeilingDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Ceiling
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Cei1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Ceiling"
    PLUGIN_NAME "Ceiling"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.ceiling"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Dynamics HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Ceiling PRIVATE ${CEILING_GUI_SOURCES})
  target_include_directories(Ceiling PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Ceiling PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Ceiling PRIVATE ceiling_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(ceiling_state_tests PRODUCT_NAME "ceiling_state_tests")
    target_sources(ceiling_state_tests PRIVATE tests/CeilingStateTests.cpp ${CEILING_GUI_SOURCES})
    target_include_directories(ceiling_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(ceiling_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 CEILING_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Ceiling" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(ceiling_state_tests PRIVATE ceiling_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME ceiling_state COMMAND ceiling_state_tests)
  endif()
endif()
add_executable(ceiling_bench tools/ceiling_bench.cpp)
target_link_libraries(ceiling_bench PRIVATE ceiling_dsp)
add_executable(ceiling_render tools/ceiling_render.cpp)
target_link_libraries(ceiling_render PRIVATE ceiling_dsp)
