# Fix — audio repair suite (classical DSP). Shared code + one plug-in per module.
add_library(fix_common STATIC Common/LinearPhaseFir.cpp)
target_include_directories(fix_common PUBLIC Common)
target_link_libraries(fix_common PUBLIC peq_dsp)

add_subdirectory(Hum)
add_subdirectory(Plosive)
add_subdirectory(Breath)
add_subdirectory(Click)
add_subdirectory(Crackle)
add_subdirectory(Clip)
add_subdirectory(Noise)
add_subdirectory(Suite)   # the collection plug-in "Fix" (all modules as stations of one chain)

# offline command line runner for evaluation (tools/evaluate.py) and listening examples
add_executable(fix-cli cli/fix_cli.cpp)
target_include_directories(fix-cli PRIVATE cli)
target_link_libraries(fix-cli PRIVATE fixhum_dsp fixplosive_dsp fixbreath_dsp fixclick_dsp fixcrackle_dsp fixclip_dsp fixnoise_dsp)
