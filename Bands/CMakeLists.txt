# Bands — multiband dynamics (reuses PEQ's analog-matched filters and build setup)
add_library(bands_dsp STATIC Source/dsp/BandsEngine.cpp Source/dsp/LinPhaseBank.cpp Source/dsp/BandsOversampling.cpp)
target_include_directories(bands_dsp PUBLIC Source)
target_link_libraries(bands_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(bands_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()
if(PEQ_BUILD_TESTS)
  add_executable(bands_tests tests/BandsTests.cpp)
  target_link_libraries(bands_tests PRIVATE bands_dsp Catch2::Catch2WithMain)
  add_test(NAME bands_dsp COMMAND bands_tests)
endif()

if(PEQ_BUILD_PLUGIN)
  set(BANDS_GUI_SOURCES Source/BandsProcessor.cpp Source/BandsParameters.cpp Source/BandsEditor.cpp Source/gui/BandsGraph.cpp
      ${CMAKE_SOURCE_DIR}/Source/gui/SpectrumAnalyzer.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Bands
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Bnd1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Bands"
    PLUGIN_NAME "Bands"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.bands"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Dynamics HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Bands PRIVATE ${BANDS_GUI_SOURCES})
  target_include_directories(Bands PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Bands PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Bands PRIVATE bands_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(bands_state_tests PRODUCT_NAME "bands_state_tests")
    target_sources(bands_state_tests PRIVATE tests/BandsStateTests.cpp ${BANDS_GUI_SOURCES})
    target_include_directories(bands_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(bands_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 BANDS_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Bands" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(bands_state_tests PRIVATE bands_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME bands_state COMMAND bands_state_tests)
  endif()
endif()
add_executable(bands_bench tools/bands_bench.cpp)
target_link_libraries(bands_bench PRIVATE bands_dsp)
