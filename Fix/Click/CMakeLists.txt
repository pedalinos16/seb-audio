# Fix Click — click and mouth-click removal (AR detection, LSAR interpolation)
add_library(fixclick_dsp STATIC Source/dsp/ClickEngine.cpp)
target_include_directories(fixclick_dsp PUBLIC Source/dsp)
target_link_libraries(fixclick_dsp PUBLIC fix_common)
if(NOT MSVC)
  target_compile_options(fixclick_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixclick_tests tests/ClickTests.cpp)
  target_link_libraries(fixclick_tests PRIVATE fixclick_dsp Catch2::Catch2WithMain)
  add_test(NAME fixclick_dsp COMMAND fixclick_tests)
endif()
if(PEQ_BUILD_PLUGIN)
  set(FIXCLICK_GUI_SOURCES Source/ClickProcessor.cpp Source/ClickEditor.cpp Source/ClickParameters.cpp Source/gui/ClickDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixClick
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxCk
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixClick"
    PLUGIN_NAME "Fix Click"
    DESCRIPTION "Click and mouth-click removal"
    VERSION 2.1.0
    BUNDLE_ID "com.sebaudio.fixclick"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixClick PRIVATE ${FIXCLICK_GUI_SOURCES})
  target_include_directories(FixClick PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixClick PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixClick PRIVATE fixclick_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixclick_state_tests PRODUCT_NAME "fixclick_state_tests")
    target_sources(fixclick_state_tests PRIVATE tests/ClickStateTests.cpp ${FIXCLICK_GUI_SOURCES})
    target_include_directories(fixclick_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixclick_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXCLICK_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Click" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixclick_state_tests PRIVATE fixclick_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixclick_state COMMAND fixclick_state_tests)
  endif()
endif()
