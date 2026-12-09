# Fix Noise — spectral noise reduction (MCRA estimate capped by minimum statistics or learned profile, OM-LSA)
add_library(fixnoise_dsp STATIC Source/dsp/NoiseEngine.cpp)
target_include_directories(fixnoise_dsp PUBLIC Source/dsp)
target_link_libraries(fixnoise_dsp PUBLIC fix_common)
if(NOT MSVC)
  target_compile_options(fixnoise_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(fixnoise_tests tests/NoiseTests.cpp)
  target_link_libraries(fixnoise_tests PRIVATE fixnoise_dsp Catch2::Catch2WithMain)
  add_test(NAME fixnoise_dsp COMMAND fixnoise_tests)
  set_tests_properties(fixnoise_dsp PROPERTIES RUN_SERIAL TRUE)   # measures CPU time: not next to other tests
endif()
if(PEQ_BUILD_PLUGIN)
  set(FIXNOISE_GUI_SOURCES Source/NoiseProcessor.cpp Source/NoiseEditor.cpp Source/NoiseParameters.cpp Source/gui/NoiseDisplay.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(FixNoise
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxNs
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_FixNoise"
    PLUGIN_NAME "Fix Noise"
    DESCRIPTION "Noise reduction"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.fixnoise"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixNoise PRIVATE ${FIXNOISE_GUI_SOURCES})
  target_include_directories(FixNoise PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(FixNoise PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FixNoise PRIVATE fixnoise_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixnoise_state_tests PRODUCT_NAME "fixnoise_state_tests")
    target_sources(fixnoise_state_tests PRIVATE tests/NoiseStateTests.cpp ${FIXNOISE_GUI_SOURCES})
    target_include_directories(fixnoise_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(fixnoise_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXNOISE_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix Noise" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixnoise_state_tests PRIVATE fixnoise_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixnoise_state COMMAND fixnoise_state_tests)
  endif()
endif()
