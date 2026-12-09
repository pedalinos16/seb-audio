# Fix — the repair suite as one plug-in: the seven modules as stations of a chain (on / off, reorderable, own pages)
if(PEQ_BUILD_PLUGIN)
  set(FIXSUITE_MODULE_SOURCES)
  foreach(m Hum Plosive Breath Click Crackle Clip Noise)
    list(APPEND FIXSUITE_MODULE_SOURCES ../${m}/Source/${m}Processor.cpp ../${m}/Source/${m}Editor.cpp ../${m}/Source/${m}Parameters.cpp ../${m}/Source/gui/${m}Display.cpp)
  endforeach()
  set(FIXSUITE_SOURCES Source/SuiteProcessor.cpp Source/SuiteEditor.cpp ${FIXSUITE_MODULE_SOURCES} ${CMAKE_SOURCE_DIR}/Source/gui/PeqLookAndFeel.cpp)
  set(FIXSUITE_INCLUDES Source ../Hum/Source ../Plosive/Source ../Breath/Source ../Click/Source ../Crackle/Source ../Clip/Source ../Noise/Source ${CMAKE_SOURCE_DIR}/Source)
  set(FIXSUITE_DSP fixhum_dsp fixplosive_dsp fixbreath_dsp fixclick_dsp fixcrackle_dsp fixclip_dsp fixnoise_dsp)
  # the modules' own plug-in entry points are compiled out (same switches as their state tests)
  set(FIXSUITE_DEFS FIXHUM_STATE_TESTS=1 FIXPLOSIVE_STATE_TESTS=1 FIXBREATH_STATE_TESTS=1 FIXCLICK_STATE_TESTS=1 FIXCRACKLE_STATE_TESTS=1 FIXCLIP_STATE_TESTS=1 FIXNOISE_STATE_TESTS=1)
  juce_add_plugin(FixSuite
    COMPANY_NAME "Seb Audio"
    PLUGIN_MANUFACTURER_CODE SbAu
    PLUGIN_CODE FxSu
    FORMATS ${PEQ_FORMATS}
    PRODUCT_NAME "SebAudio_Fix"
    PLUGIN_NAME "Fix"
    DESCRIPTION "Audio repair suite"
    VERSION 2.2.0
    BUNDLE_ID "com.sebaudio.fix"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect VST3_CATEGORIES Fx Restoration HARDENED_RUNTIME_ENABLED FALSE)
  target_sources(FixSuite PRIVATE ${FIXSUITE_SOURCES})
  target_include_directories(FixSuite PRIVATE ${FIXSUITE_INCLUDES})
  target_compile_definitions(FixSuite PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0 PRIVATE ${FIXSUITE_DEFS})
  target_link_libraries(FixSuite PRIVATE ${FIXSUITE_DSP} juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(PEQ_BUILD_TESTS)
    juce_add_console_app(fixsuite_state_tests PRODUCT_NAME "fixsuite_state_tests")
    target_sources(fixsuite_state_tests PRIVATE tests/SuiteStateTests.cpp ${FIXSUITE_SOURCES})
    target_include_directories(fixsuite_state_tests PRIVATE ${FIXSUITE_INCLUDES})
    target_compile_definitions(fixsuite_state_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FIXSUITE_STATE_TESTS=1 ${FIXSUITE_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1
      JucePlugin_Name="Fix" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(fixsuite_state_tests PRIVATE ${FIXSUITE_DSP} Catch2::Catch2 juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    add_test(NAME fixsuite_state COMMAND fixsuite_state_tests)
  endif()
endif()
