# Fix Crackle — dense crackle removal (cascade of short-event click passes)
add_library(fixcrackle_dsp STATIC Source/dsp/CrackleEngine.cpp)
target_include_directories(fixcrackle_dsp PUBLIC Source/dsp)
target_link_libraries(fixcrackle_dsp PUBLIC fixclick_dsp)
if(NOT MSVC)
  target_compile_options(fixcrackle_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixcrackle_tests tests/CrackleTests.cpp)
  target_link_libraries(fixcrackle_tests PRIVATE fixcrackle_dsp Catch2::Catch2WithMain)
  add_test(NAME fixcrackle_dsp COMMAND fixcrackle_tests)
  set_tests_properties(fixcrackle_dsp PROPERTIES RUN_SERIAL TRUE)   # measures CPU time: not next to other tests
endif()
if(PEQ_BUILD_PLUGIN)
  set(FIXCRACKLE_GUI_SOURCES Source/CrackleProcessor.cpp Source/CrackleEditor.cpp Source/CrackleParameters.cpp Source/gui/CrackleDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixCrackle
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxCr
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixCrackle"
    PLUGIN_NAME "Fix Crackle"
    DESCRIPTION "Crackle removal"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.fixcrackle"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixCrackle PRIVATE ${FIXCRACKLE_GUI_SOURCES})
  target_include_directories(FixCrackle PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixCrackle PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixCrackle PRIVATE fixcrackle_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixcrackle_state_tests PRODUCT_NAME "fixcrackle_state_tests")
    target_sources(fixcrackle_state_tests PRIVATE tests/CrackleStateTests.cpp ${FIXCRACKLE_GUI_SOURCES})
    target_include_directories(fixcrackle_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixcrackle_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXCRACKLE_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Crackle" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixcrackle_state_tests PRIVATE fixcrackle_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixcrackle_state COMMAND fixcrackle_state_tests)
  endif()
endif()
