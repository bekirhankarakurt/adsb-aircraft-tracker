function(check label rc out err)
  if(NOT rc EQUAL 0 OR NOT out MATCHES "THY4KL.*TKJ77.*PGT2312"
     OR NOT err MATCHES "60 messages: 45 valid, 15 corrected, 0 rejected, 0 skipped, 0 malformed")
    message(FATAL_ERROR "${label} run failed (rc=${rc}): ${out}${err}")
  endif()
endfunction()

execute_process(COMMAND ${SIM} -f beast --corrupt 4 -o ${WORK_DIR}/check.beast RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "adsb-sim failed (rc=${rc})")
endif()
execute_process(COMMAND ${TRACKER} ${WORK_DIR}/check.beast
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
check("file" "${rc}" "${out}" "${err}")
execute_process(COMMAND ${TRACKER} -f beast --live -
                INPUT_FILE ${WORK_DIR}/check.beast
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
check("stdin" "${rc}" "${out}" "${err}")
if(NOT out MATCHES "\\[2J")
  message(FATAL_ERROR "no live refresh: ${out}")
endif()
