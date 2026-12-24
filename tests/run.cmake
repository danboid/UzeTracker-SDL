function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE r OUTPUT_VARIABLE o ERROR_VARIABLE o)
  message("${o}")
  if(NOT r EQUAL 0)
    message(FATAL_ERROR "failed (${r}): ${ARGN}")
  endif()
endfunction()

run(${TRACKER} --no-midi --mixer inline ${SONG} --save ${OUT}.uzt --export-inc ${OUT}.inc --wav-rate 0 --export-wav ${OUT}.wav)
# saving a loaded song changes nothing
run(${CMAKE_COMMAND} -E compare_files ${SONG} ${OUT}.uzt)
set(ref)
if(EXISTS ${REF})
  set(ref ${REF})   # exported by UzeTracker on the console
endif()
run(${TESTER} ${OUT}.uzt ${OUT}.inc ${OUT}.wav ${ref})
