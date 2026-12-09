# Fix Plosive — removes plosive pops (low-frequency bursts) with lookahead
add_library(fixplosive_dsp STATIC Source/dsp/PlosiveEngine.cpp)
target_include_directories(fixplosive_dsp PUBLIC Source/dsp)
target_link_libraries(fixplosive_dsp PUBLIC fix_common)
if(NOT MSVC)
  target_compile_options(fixplosive_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixplosive_tests tests/PlosiveTests.cpp)
  target_link_libraries(fixplosive_tests PRIVATE fixplosive_dsp Catch2::Catch2WithMain)
  add_test(NAME fixplosive_dsp COMMAND fixplosive_tests)
  set_tests_properties(fixplosive_dsp PROPERTIES RUN_SERIAL TRUE)   # measures CPU time: not next to other tests
endif()
if(PEQ_BUILD_PLUGIN)
  set(FIXPLOSIVE_GUI_SOURCES Source/PlosiveProcessor.cpp Source/PlosiveEditor.cpp Source/PlosiveParameters.cpp Source/gui/PlosiveDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixPlosive
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxPl
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixPlosive"
    PLUGIN_NAME "Fix Plosive"
    DESCRIPTION "Plosive pop removal"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.fixplosive"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixPlosive PRIVATE ${FIXPLOSIVE_GUI_SOURCES})
  target_include_directories(FixPlosive PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixPlosive PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixPlosive PRIVATE fixplosive_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixplosive_state_tests PRODUCT_NAME "fixplosive_state_tests")
    target_sources(fixplosive_state_tests PRIVATE tests/PlosiveStateTests.cpp ${FIXPLOSIVE_GUI_SOURCES})
    target_include_directories(fixplosive_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixplosive_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXPLOSIVE_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Plosive" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixplosive_state_tests PRIVATE fixplosive_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixplosive_state COMMAND fixplosive_state_tests)
  endif()
endif()
