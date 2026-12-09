# Align — vocal alignment (guide -> dubs). aligncore (pure C++ DSP) is shared by align-cli, the app and the ARA plug-in.
add_library(aligncore STATIC
  core/Features.cpp core/Vad.cpp core/Dtw.cpp core/WarpMap.cpp core/Stretcher.cpp core/Aligner.cpp core/WavIO.cpp core/Pitch.cpp core/PitchLevel.cpp core/Psola.cpp)
target_include_directories(aligncore PUBLIC core)
target_link_libraries(aligncore PUBLIC peq_dsp)
if(NOT MSVC)
  target_compile_options(aligncore PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-sign-conversion)
endif()

add_executable(align-cli cli/align_cli.cpp)
target_link_libraries(align-cli PRIVATE aligncore)

if(PEQ_BUILD_TESTS)
  add_executable(align_tests tests/AlignTests.cpp tests/FormatTests.cpp tests/PitchTests.cpp)
  target_link_libraries(align_tests PRIVATE aligncore Catch2::Catch2WithMain)
  add_test(NAME align_dsp COMMAND align_tests)
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Align app (phase B): JUCE standalone application around AlignProcessor. The same processor becomes the ARA plug-in
# in phase D. Manufacturer: Seb Audio (SbAu) like all current plug-ins (user decision 2026-12-01; the spec's older
# "Pedalino"/Pdln is the outdated v1 line).
if(PEQ_BUILD_PLUGIN)
  # ARA SDK (Apache 2.0, ARA_API + ARA_Library) for the ARA 2 plug-in (phase D)
  option(ALIGN_BUILD_ARA "Build Align as ARA 2 plug-in (AU on macOS, VST3 elsewhere for testing)" ON)
  if(ALIGN_BUILD_ARA AND NOT TARGET juce_ara_sdk)
    FetchContent_Declare(ara_sdk
      GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
      GIT_TAG        releases/2.2.0
      GIT_SHALLOW    TRUE
      GIT_SUBMODULES ARA_API ARA_Library)
    FetchContent_MakeAvailable(ara_sdk)
    juce_set_ara_sdk_path(${ara_sdk_SOURCE_DIR})
  endif()
  # ARA requires a non-empty information URL; placeholder until the public project URL exists
  set(ALIGN_WEBSITE "https://sebaudio.invalid/align" CACHE STRING "Manufacturer / information URL shown by ARA hosts")
  set(ALIGN_FORMATS Standalone)
  if(ALIGN_BUILD_ARA)
    if(APPLE)
      list(APPEND ALIGN_FORMATS AU)
    else()
      list(APPEND ALIGN_FORMATS VST3)   # test build: ARA hosts on Linux load VST3 (tools/align/ara_testhost.sh)
    endif()
  endif()
  set(ALIGN_GUI_SOURCES Source/AlignProcessor.cpp Source/AlignParameters.cpp Source/AlignSession.cpp Source/AlignEditor.cpp
      Source/gui/AlignView.cpp Source/ara/AlignARA.cpp ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  juce_add_plugin(Align
    COMPANY_NAME "Seb Audio"
    COMPANY_WEBSITE "${ALIGN_WEBSITE}"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE Aln1
    FORMATS ${ALIGN_FORMATS}
    IS_ARA_EFFECT ${ALIGN_BUILD_ARA}
    ARA_TRANSFORMATION_FLAGS kARAPlaybackTransformationNoChanges
    VST3_CATEGORIES Fx
    PRODUCT_NAME "SebAudio_Align"
    PLUGIN_NAME "Align"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.align"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(Align PRIVATE ${ALIGN_GUI_SOURCES})
  target_include_directories(Align PRIVATE Source ${CMAKE_SOURCE_DIR}/Source)
  target_compile_definitions(Align PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_FLAC=1)
  target_link_libraries(Align PRIVATE aligncore juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(align_app_tests PRODUCT_NAME "align_app_tests")
    target_sources(align_app_tests PRIVATE tests/AppTests.cpp ${ALIGN_GUI_SOURCES})
    target_include_directories(align_app_tests PRIVATE Source ${CMAKE_SOURCE_DIR}/Source tests)
    target_compile_definitions(align_app_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_FLAC=1
      JucePlugin_Name="Align" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0
      JucePlugin_Enable_ARA=$<BOOL:${ALIGN_BUILD_ARA}>
      JucePlugin_Manufacturer="Seb Audio" JucePlugin_ManufacturerWebsite="${ALIGN_WEBSITE}" JucePlugin_VersionString="0.1.0"
      JucePlugin_ARAFactoryID="com.sebaudio.align.arafactory.test" JucePlugin_ARADocumentArchiveID="com.sebaudio.align.aradocumentarchive.1"
      JucePlugin_ARACompatibleArchiveIDs="" JucePlugin_ARAContentTypes=0 JucePlugin_ARATransformationFlags=0)
    if(ALIGN_BUILD_ARA)
      # console apps do not get JUCE's ARA library translation unit automatically
      target_sources(align_app_tests PRIVATE tests/AraLibraryForTests.cpp)
      target_link_libraries(align_app_tests PRIVATE juce_ara_sdk)
    endif()
    target_link_libraries(align_app_tests PRIVATE aligncore Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME align_app COMMAND align_app_tests)
  endif()
endif()
