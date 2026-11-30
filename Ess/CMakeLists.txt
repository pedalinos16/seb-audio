# Ess — de-esser (second plugin in this repository; reuses JUCE + build setup from the top-level project)

add_library(ess_dsp STATIC
  Source/dsp/EssEngine.cpp
  Source/dsp/SibilanceDetector.cpp
  Source/dsp/SpectralShaper.cpp)
target_include_directories(ess_dsp PUBLIC Source)
target_link_libraries(ess_dsp PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(ess_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

if(PEQ_BUILD_TESTS)
  add_executable(ess_tests
    tests/AllroundTests.cpp
    tests/SplitStereoTests.cpp
    tests/VocalTests.cpp)
  target_link_libraries(ess_tests PRIVATE ess_dsp Catch2::Catch2WithMain)
  add_test(NAME ess_dsp COMMAND ess_tests)
endif()

# ---------------------------------------------------------------------------
# Plugin
# ---------------------------------------------------------------------------
if(PEQ_BUILD_PLUGIN)
  juce_add_plugin(Ess
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Ess1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Ess"
    PLUGIN_NAME "Ess"
    VERSION 2.0.0
    BUNDLE_ID "com.sebaudio.ess"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Dynamics
    HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Ess PRIVATE
    Source/EssProcessor.cpp
    Source/EssParameters.cpp
    Source/EssEditor.cpp
    Source/gui/EssDisplay.cpp
    ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp
    ${CMAKE_SOURCE_DIR}/Source/gui/SpectrumAnalyzer.cpp)
  target_include_directories(Ess PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Ess PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Ess
    PRIVATE ess_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()

add_executable(ess_render tools/ess_render.cpp)
target_link_libraries(ess_render PRIVATE ess_dsp)
add_executable(ess_bench tools/ess_bench.cpp)
target_link_libraries(ess_bench PRIVATE ess_dsp)

if(PEQ_BUILD_TESTS AND PEQ_BUILD_PLUGIN)
  juce_add_console_app(ess_state_tests PRODUCT_NAME "ess_state_tests")
  target_sources(ess_state_tests PRIVATE
    tests/EssStateTests.cpp Source/EssProcessor.cpp Source/EssParameters.cpp Source/EssEditor.cpp Source/gui/EssDisplay.cpp
    ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp ${CMAKE_SOURCE_DIR}/Source/gui/SpectrumAnalyzer.cpp)
  target_include_directories(ess_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(ess_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ESS_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="Ess" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
  target_link_libraries(ess_state_tests PRIVATE ess_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
  add_test(NAME ess_state COMMAND ess_state_tests)
endif()
