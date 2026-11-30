# Fix Hum — tracked 50/60 Hz hum removal
add_library(fixhum_dsp STATIC Source/dsp/HumEngine.cpp)
target_include_directories(fixhum_dsp PUBLIC Source/dsp)
target_link_libraries(fixhum_dsp PUBLIC fix_common)
if(NOT MSVC)
  target_compile_options(fixhum_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixhum_tests tests/HumTests.cpp)
  target_link_libraries(fixhum_tests PRIVATE fixhum_dsp Catch2::Catch2WithMain)
  add_test(NAME fixhum_dsp COMMAND fixhum_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(FIXHUM_GUI_SOURCES Source/HumProcessor.cpp Source/HumEditor.cpp Source/HumParameters.cpp Source/gui/HumDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixHum
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxHm
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixHum"
    PLUGIN_NAME "Fix Hum"
    DESCRIPTION "Tracked 50/60 Hz hum removal"
    VERSION 2.1.0
    BUNDLE_ID "com.sebaudio.fixhum"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixHum PRIVATE ${FIXHUM_GUI_SOURCES})
  target_include_directories(FixHum PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixHum PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixHum PRIVATE fixhum_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixhum_state_tests PRODUCT_NAME "fixhum_state_tests")
    target_sources(fixhum_state_tests PRIVATE tests/HumStateTests.cpp ${FIXHUM_GUI_SOURCES})
    target_include_directories(fixhum_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixhum_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXHUM_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Hum" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixhum_state_tests PRIVATE fixhum_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixhum_state COMMAND fixhum_state_tests)
  endif()
endif()
