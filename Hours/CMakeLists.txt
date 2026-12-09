# Hours — project time tracking (no audio processing)
add_library(hours_core STATIC Source/dsp/TimeTracker.cpp)
target_include_directories(hours_core PUBLIC Source)
if(NOT MSVC)
  target_compile_options(hours_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(hours_tests tests/HoursTests.cpp)
  target_link_libraries(hours_tests PRIVATE hours_core Catch2::Catch2WithMain)
  add_test(NAME hours_core COMMAND hours_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(HOURS_GUI_SOURCES Source/HoursProcessor.cpp Source/HoursEditor.cpp Source/Activity.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Hours
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Hrs1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Hours"
    PLUGIN_NAME "Hours"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.hours"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Tools HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Hours PRIVATE ${HOURS_GUI_SOURCES})
  target_include_directories(Hours PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Hours PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Hours PRIVATE hours_core juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(hours_state_tests PRODUCT_NAME "hours_state_tests")
    target_sources(hours_state_tests PRIVATE tests/HoursStateTests.cpp ${HOURS_GUI_SOURCES})
    target_include_directories(hours_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(hours_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HOURS_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Hours" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(hours_state_tests PRIVATE hours_core Catch2::Catch2 juce::juce_audio_utils juce::juce_recommended_config_flags)
    add_test(NAME hours_state COMMAND hours_state_tests)
  endif()
endif()
