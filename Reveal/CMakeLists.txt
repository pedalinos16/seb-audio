# Reveal — psychoacoustic masking analyzer / unmasking processor (reuses the JUCE/CMake setup and peq_dsp)

# maskcore: auditory model (no JUCE), shared by plug-in, tests and tools/validate_model.py
add_library(maskcore STATIC
  Source/maskcore/Auditory.cpp
  Source/maskcore/MaskEngine.cpp
  Source/maskcore/AnalysisWorker.cpp
  Source/maskcore/SharedBus.cpp
  Source/maskcore/SessionAnalysis.cpp)
target_include_directories(maskcore PUBLIC Source)
target_link_libraries(maskcore PUBLIC peq_dsp)
if(UNIX AND NOT APPLE)
  target_link_libraries(maskcore PUBLIC rt)   # shm_open on older glibc
endif()
if(NOT MSVC)
  target_compile_options(maskcore PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()

# unmasking processor DSP (no JUCE): maskcore + PEQ's dynamic band filters
add_library(reveal_dsp STATIC Source/dsp/UnmaskEngine.cpp)
target_include_directories(reveal_dsp PUBLIC Source)
target_link_libraries(reveal_dsp PUBLIC maskcore peq_dsp)
if(NOT MSVC)
  target_compile_options(reveal_dsp PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()

# C interface for the Python validation (ctypes)
add_library(maskcore_c SHARED Source/maskcore/maskcore_c.cpp)
target_link_libraries(maskcore_c PRIVATE maskcore)

if(PEQ_BUILD_TESTS)
  add_executable(reveal_tests tests/MaskcoreTests.cpp tests/WorkerTests.cpp tests/UnmaskTests.cpp tests/BusTests.cpp tests/SessionTests.cpp tests/ListeningTests.cpp)
  target_link_libraries(reveal_tests PRIVATE reveal_dsp Catch2::Catch2WithMain)
  add_test(NAME reveal_maskcore COMMAND reveal_tests)
  add_executable(reveal_corpus_eval tests/CorpusEval.cpp)   # offline check on real stems (not a test)
  target_link_libraries(reveal_corpus_eval PRIVATE reveal_dsp)
endif()

# ---------------------------------------------------------------------------
# Plug-in: same manufacturer and naming as the other plug-ins of the bundle
# ---------------------------------------------------------------------------
set(REVEAL_COMPANY "Seb Audio")
set(REVEAL_MANUFACTURER_CODE SbAu)
if(PEQ_BUILD_PLUGIN)
  set(REVEAL_GUI_SOURCES Source/RevealProcessor.cpp Source/RevealParameters.cpp Source/RevealEditor.cpp
      Source/gui/RevealGraph.cpp Source/gui/SessionViews.cpp Source/gui/CalibrationPanel.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Reveal
    COMPANY_NAME "${REVEAL_COMPANY}"
    PLUGIN_MANUFACTURER_CODE ${REVEAL_MANUFACTURER_CODE}
    PLUGIN_CODE Rvl1
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Reveal"
    PLUGIN_NAME "Reveal"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.reveal"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Analyzer HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Reveal PRIVATE ${REVEAL_GUI_SOURCES})
  target_include_directories(Reveal PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Reveal PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Reveal PRIVATE reveal_dsp juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

  if(PEQ_BUILD_TESTS)
    juce_add_console_app(reveal_state_tests PRODUCT_NAME "reveal_state_tests")
    target_sources(reveal_state_tests PRIVATE tests/RevealStateTests.cpp ${REVEAL_GUI_SOURCES})
    target_include_directories(reveal_state_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(reveal_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 REVEAL_STATE_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Reveal" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(reveal_state_tests PRIVATE reveal_dsp Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME reveal_state COMMAND reveal_state_tests)
  endif()
endif()
