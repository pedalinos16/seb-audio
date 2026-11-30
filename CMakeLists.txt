cmake_minimum_required(VERSION 3.22)

if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
  if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
  endif()
endif()

project(PEQ VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(PEQ_BUILD_TESTS "Build unit tests" ON)
option(PEQ_BUILD_PLUGIN "Build the plugin (needs GUI sources)" ON)
option(PEQ_BUILD_VST3 "Also build VST3" OFF)

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG        8.0.9
  GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# ---------------------------------------------------------------------------
# Pure C++ DSP core (no JUCE): shared by plugin, tests and CLI tools
# ---------------------------------------------------------------------------
add_library(peq_dsp STATIC
  Source/dsp/AnalogPrototype.cpp
  Source/dsp/SectionDesign.cpp
  Source/dsp/Halfband.cpp
  Source/dsp/EqBand.cpp
  Source/dsp/EqEngine.cpp
  Source/dsp/Dynamics.cpp
  Source/dsp/FFT.cpp
  Source/dsp/FirHalfband.cpp
  Source/dsp/KernelWorker.cpp
  Source/dsp/NaturalPhase.cpp
  Source/dsp/LinearPhase.cpp
  Source/dsp/Oversampler.cpp
  Source/dsp/Loudness.cpp)
target_include_directories(peq_dsp PUBLIC Source)
find_package(Threads REQUIRED)
target_link_libraries(peq_dsp PUBLIC Threads::Threads)
if(MSVC)
  target_compile_options(peq_dsp PRIVATE /W4)
else()
  target_compile_options(peq_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

# ---------------------------------------------------------------------------
# Plugin
# ---------------------------------------------------------------------------
if(PEQ_BUILD_PLUGIN)
set(PEQ_FORMATS Standalone)
if(APPLE)
  list(APPEND PEQ_FORMATS AU)
endif()
if(PEQ_BUILD_VST3)
  list(APPEND PEQ_FORMATS VST3)
endif()

juce_add_plugin(PEQ
  COMPANY_NAME "Seb Audio"
  PLUGIN_MANUFACTURER_CODE SbAu
  PLUGIN_CODE Peq1
  FORMATS ${PEQ_FORMATS}
  PRODUCT_NAME "SebAudio_PEQ"
  PLUGIN_NAME "PEQ"
  VERSION 2.0.0
  BUNDLE_ID "com.sebaudio.peq"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  AU_MAIN_TYPE kAudioUnitType_Effect
  VST3_CATEGORIES Fx EQ
  HARDENED_RUNTIME_ENABLED FALSE)

target_sources(PEQ PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp
  Source/Parameters.cpp
  Source/gui/EqCurveView.cpp
  Source/gui/SpectrumAnalyzer.cpp
  Source/gui/BandPanel.cpp
  Source/gui/PeqLookAndFeel.cpp)

target_compile_definitions(PEQ PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(PEQ
  PRIVATE peq_dsp juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()

# ---------------------------------------------------------------------------
# CLI tools
# ---------------------------------------------------------------------------
add_executable(peq_render tools/peq_render.cpp)
target_link_libraries(peq_render PRIVATE peq_dsp)

add_executable(peq_bench tools/peq_bench.cpp)
target_link_libraries(peq_bench PRIVATE peq_dsp)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(PEQ_BUILD_TESTS)
  FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
    GIT_SHALLOW    TRUE)
  FetchContent_MakeAvailable(Catch2)

  add_executable(peq_tests
    tests/AnalogMatchTests.cpp
    tests/ModulationTests.cpp
    tests/DynamicsTests.cpp
    tests/PhaseModeTests.cpp
    tests/SoloTests.cpp)
  target_link_libraries(peq_tests PRIVATE peq_dsp Catch2::Catch2WithMain)

  enable_testing()
  add_test(NAME dsp COMMAND peq_tests)
endif()

if(PEQ_BUILD_TESTS AND PEQ_BUILD_PLUGIN)
  # State save/restore needs the real AudioProcessor (JUCE)
  juce_add_console_app(peq_state_tests PRODUCT_NAME "peq_state_tests")
  target_sources(peq_state_tests PRIVATE
    tests/StateTests.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/gui/EqCurveView.cpp
    Source/gui/SpectrumAnalyzer.cpp
    Source/gui/BandPanel.cpp
    Source/gui/PeqLookAndFeel.cpp)
  target_compile_definitions(peq_state_tests PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 PEQ_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="PEQ" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
  target_link_libraries(peq_state_tests PRIVATE peq_dsp Catch2::Catch2
    juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

  add_test(NAME state COMMAND peq_state_tests)
endif()

# ---------------------------------------------------------------------------
# Additional plugins in this repository
# ---------------------------------------------------------------------------
add_subdirectory(Ess)
add_subdirectory(Calm)
add_subdirectory(Bands)
add_subdirectory(Ceiling)
add_subdirectory(Press)
add_subdirectory(Rider)
add_subdirectory(Compare)
add_subdirectory(Hours)
add_subdirectory(Fix)
