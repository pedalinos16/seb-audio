# Rider — automatic vocal level rider
add_library(rider_dsp STATIC Source/dsp/RiderEngine.cpp)
target_include_directories(rider_dsp PUBLIC Source)
target_link_libraries(rider_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(rider_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(rider_tests tests/RiderTests.cpp)
  target_link_libraries(rider_tests PRIVATE rider_dsp Catch2::Catch2WithMain)
  add_test(NAME rider_dsp COMMAND rider_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(RIDER_GUI_SOURCES Source/RiderProcessor.cpp Source/RiderParameters.cpp Source/RiderEditor.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Rider
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Rdr1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Rider"
    PLUGIN_NAME "Rider"
    VERSION 2.0.0
    BUNDLE_ID "com.sebaudio.rider"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Dynamics HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Rider PRIVATE ${RIDER_GUI_SOURCES})
  target_include_directories(Rider PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Rider PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Rider PRIVATE rider_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(rider_state_tests PRODUCT_NAME "rider_state_tests")
    target_sources(rider_state_tests PRIVATE tests/RiderStateTests.cpp ${RIDER_GUI_SOURCES})
    target_include_directories(rider_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(rider_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 RIDER_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Rider" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(rider_state_tests PRIVATE rider_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME rider_state COMMAND rider_state_tests)
  endif()
endif()
