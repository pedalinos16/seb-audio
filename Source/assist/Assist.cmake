# PEQ Mixing Assist (docs/MIX_ASSIST.md). Kept in its own file so the top-level CMakeLists only needs one
# include line (other branches edit that file in parallel).
add_library(peq_assist STATIC ${CMAKE_CURRENT_LIST_DIR}/MixAssist.cpp ${CMAKE_CURRENT_LIST_DIR}/DynAssist.cpp)
target_link_libraries(peq_assist PUBLIC peq_dsp)

foreach(t PEQ peq_state_tests)
  if(TARGET ${t})
    target_sources(${t} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../gui/AssistPanel.cpp)
    target_link_libraries(${t} PRIVATE peq_assist)
  endif()
endforeach()

if(PEQ_BUILD_TESTS)
  add_executable(peq_assist_tests ${CMAKE_SOURCE_DIR}/tests/AssistTests.cpp)
  target_link_libraries(peq_assist_tests PRIVATE peq_assist Catch2::Catch2WithMain)
  add_test(NAME assist COMMAND peq_assist_tests)
endif()

# validation tool (tools/assist/eval_real.py)
add_executable(peq_assist_cli ${CMAKE_SOURCE_DIR}/tools/assist/peq_assist_cli.cpp)
target_link_libraries(peq_assist_cli PRIVATE peq_assist)

# Mixing Assist of the dynamics plug-ins (Press, Ceiling, Bands) and Calm: the panel is shared (Source/gui/DynAssistPanel.cpp).
# The plug-in targets are created after this file is included, so the hook runs deferred, at the end of the top-level directory.
function(peq_dyn_assist_hook)
  foreach(t Press press_state_tests Ceiling ceiling_state_tests Bands bands_state_tests Calm calm_state_tests)
    if(TARGET ${t})
      target_sources(${t} PRIVATE ${CMAKE_SOURCE_DIR}/Source/gui/DynAssistPanel.cpp)
      target_link_libraries(${t} PRIVATE peq_assist)
    endif()
  endforeach()
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL peq_dyn_assist_hook)
