# Fix Clip — declipping by constrained least-squares AR interpolation
add_library(fixclip_dsp STATIC Source/dsp/ClipEngine.cpp)
target_include_directories(fixclip_dsp PUBLIC Source/dsp)
target_link_libraries(fixclip_dsp PUBLIC fix_common)
if(NOT MSVC)
  target_compile_options(fixclip_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixclip_tests tests/ClipTests.cpp)
  target_link_libraries(fixclip_tests PRIVATE fixclip_dsp Catch2::Catch2WithMain)
  add_test(NAME fixclip_dsp COMMAND fixclip_tests)
  set_tests_properties(fixclip_dsp PROPERTIES RUN_SERIAL TRUE)   # measures CPU time: not next to other tests
endif()
if(PEQ_BUILD_PLUGIN)
  set(FIXCLIP_GUI_SOURCES Source/ClipProcessor.cpp Source/ClipEditor.cpp Source/ClipParameters.cpp Source/gui/ClipDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixClip
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxCl
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixClip"
    PLUGIN_NAME "Fix Clip"
    DESCRIPTION "Declipping"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.fixclip"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixClip PRIVATE ${FIXCLIP_GUI_SOURCES})
  target_include_directories(FixClip PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixClip PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixClip PRIVATE fixclip_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixclip_state_tests PRODUCT_NAME "fixclip_state_tests")
    target_sources(fixclip_state_tests PRIVATE tests/ClipStateTests.cpp ${FIXCLIP_GUI_SOURCES})
    target_include_directories(fixclip_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixclip_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXCLIP_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Clip" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixclip_state_tests PRIVATE fixclip_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixclip_state COMMAND fixclip_state_tests)
  endif()
endif()
