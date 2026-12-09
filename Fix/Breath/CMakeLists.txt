# Fix Breath — lowers breaths (reuses the voicing / sibilance detector of Ess)
add_library(fixbreath_dsp STATIC Source/dsp/BreathEngine.cpp)
target_include_directories(fixbreath_dsp PUBLIC Source/dsp)
target_link_libraries(fixbreath_dsp PUBLIC fix_common ess_dsp)
if(NOT MSVC)
  target_compile_options(fixbreath_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixbreath_tests tests/BreathTests.cpp)
  target_link_libraries(fixbreath_tests PRIVATE fixbreath_dsp Catch2::Catch2WithMain)
  add_test(NAME fixbreath_dsp COMMAND fixbreath_tests)
  set_tests_properties(fixbreath_dsp PROPERTIES RUN_SERIAL TRUE)   # measures CPU time: not next to other tests
endif()
if(PEQ_BUILD_PLUGIN)
  set(FIXBREATH_GUI_SOURCES Source/BreathProcessor.cpp Source/BreathEditor.cpp Source/BreathParameters.cpp Source/gui/BreathDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixBreath
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxBr
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixBreath"
    PLUGIN_NAME "Fix Breath"
    DESCRIPTION "Breath control"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.fixbreath"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixBreath PRIVATE ${FIXBREATH_GUI_SOURCES})
  target_include_directories(FixBreath PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixBreath PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixBreath PRIVATE fixbreath_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixbreath_state_tests PRODUCT_NAME "fixbreath_state_tests")
    target_sources(fixbreath_state_tests PRIVATE tests/BreathStateTests.cpp ${FIXBREATH_GUI_SOURCES})
    target_include_directories(fixbreath_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixbreath_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXBREATH_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Breath" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixbreath_state_tests PRIVATE fixbreath_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixbreath_state COMMAND fixbreath_state_tests)
  endif()
endif()
