# Compare — reference-track comparison
add_library(compare_dsp STATIC Source/dsp/Track.cpp Source/dsp/CompareEngine.cpp Source/dsp/Analysis.cpp Source/dsp/SendRing.cpp)
target_include_directories(compare_dsp PUBLIC Source)
target_link_libraries(compare_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(compare_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(compare_tests tests/CompareTests.cpp)
  target_link_libraries(compare_tests PRIVATE compare_dsp Catch2::Catch2WithMain)
  add_test(NAME compare_dsp COMMAND compare_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(COMPARE_GUI_SOURCES Source/CompareProcessor.cpp Source/CompareEditor.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Compare
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Cmp1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Compare"
    PLUGIN_NAME "Compare"
    VERSION 2.0.0
    BUNDLE_ID "com.sebaudio.compare"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Analyzer HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Compare PRIVATE ${COMPARE_GUI_SOURCES})
  target_include_directories(Compare PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Compare PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Compare PRIVATE compare_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(compare_state_tests PRODUCT_NAME "compare_state_tests")
    target_sources(compare_state_tests PRIVATE tests/CompareStateTests.cpp ${COMPARE_GUI_SOURCES})
    target_include_directories(compare_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(compare_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 COMPARE_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Compare" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(compare_state_tests PRIVATE compare_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME compare_state COMMAND compare_state_tests)
  endif()
endif()

if(PEQ_BUILD_PLUGIN)
  juce_add_plugin(CompareSend
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE CmpS
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_CompareSend"
    PLUGIN_NAME "CompareSend"
    VERSION 2.0.0
    BUNDLE_ID "com.sebaudio.comparesend"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Analyzer HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(CompareSend PRIVATE Source/CompareSend.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  target_include_directories(CompareSend PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(CompareSend PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(CompareSend PRIVATE compare_dsp juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()
