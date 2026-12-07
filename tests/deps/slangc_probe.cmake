foreach(target spirv metal)
  execute_process(COMMAND "${SLANGC}" "${SRC}" -entry main -stage compute -target ${target}
                          -o "${OUT}/probe.${target}" RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0 OR NOT EXISTS "${OUT}/probe.${target}")
    message(FATAL_ERROR "slangc -target ${target} failed (${rc})")
  endif()
endforeach()
