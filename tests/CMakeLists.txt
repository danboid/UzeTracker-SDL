# The exported stream, played the way the kernel's song player does, must give
# the same samples as the WAV export.
add_executable(streamtest streamtest.cpp ../src/engine/UzeboxVoice.cpp)
if(NOT MSVC)
  target_compile_options(streamtest PRIVATE -fsigned-char)
endif()

file(GLOB songs ${PROJECT_SOURCE_DIR}/songs/*.uzt ${PROJECT_SOURCE_DIR}/songs/*.UZT)
list(REMOVE_DUPLICATES songs)
foreach(song ${songs})
  get_filename_component(n ${song} NAME_WE)
  add_test(NAME ${n} COMMAND ${CMAKE_COMMAND} -DTRACKER=$<TARGET_FILE:uzetracker>
    -DTESTER=$<TARGET_FILE:streamtest> -DSONG=${song} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${n}
    -DREF=${PROJECT_SOURCE_DIR}/songs/${n}.INC -P ${CMAKE_CURRENT_SOURCE_DIR}/run.cmake)
endforeach()
