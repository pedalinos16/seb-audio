# Press — compressor (reuses PEQ's DSP: EqBand for the side-chain EQ, oversampler, loudness)
add_library(press_dsp STATIC Source/dsp/PressEngine.cpp)
target_include_directories(press_dsp PUBLIC Source)
target_link_libraries(press_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(press_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(press_tests tests/PressTests.cpp)
  target_link_libraries(press_tests PRIVATE press_dsp Catch2::Catch2WithMain)
  add_test(NAME press_dsp COMMAND press_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(PRESS_GUI_SOURCES Source/PressProcessor.cpp Source/PressParameters.cpp Source/PressEditor.cpp Source/gui/PressViews.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Press
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Prs1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Press"
    PLUGIN_NAME "Press"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.press"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Dynamics HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Press PRIVATE ${PRESS_GUI_SOURCES})
  target_include_directories(Press PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Press PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Press PRIVATE press_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(press_state_tests PRODUCT_NAME "press_state_tests")
    target_sources(press_state_tests PRIVATE tests/PressStateTests.cpp ${PRESS_GUI_SOURCES})
    target_include_directories(press_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(press_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 PRESS_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Press" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(press_state_tests PRIVATE press_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME press_state COMMAND press_state_tests)
  endif()
endif()
add_executable(press_bench tools/press_bench.cpp)
target_link_libraries(press_bench PRIVATE press_dsp)
add_executable(press_render tools/press_render.cpp)
target_link_libraries(press_render PRIVATE press_dsp)
