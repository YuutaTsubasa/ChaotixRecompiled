# Issue #194: rumble only reads the machine. Runs chaotix_headless twice with
# the same ARGS, once with rumble on (--rumble-log --rumble strong, which also
# notes every sound request and where it came from) and once with it off, and
# compares the whole machine's fingerprint every 50 frames.
#   cmake -DHEADLESS=... -DROM=... -DARGS="..." -P rumble_on_off_same.cmake
foreach(_how on off)
    if(_how STREQUAL "on")
        set(_extra --rumble-log --rumble strong)
    else()
        set(_extra)
    endif()
    execute_process(COMMAND "${HEADLESS}" --rom "${ROM}" ${ARGS} ${_extra} --state-hash-every 50
                    OUTPUT_VARIABLE _out RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "rumble ${_how}: chaotix_headless failed (${_rc})")
    endif()
    string(REGEX MATCHALL "statehash [0-9]+ [0-9a-f]+" _hashes_${_how} "${_out}")
    string(REGEX MATCHALL "rumble [0-9]+ [a-z]+" _felt_${_how} "${_out}")
endforeach()
list(LENGTH _hashes_on _n)
if(_n LESS 10)
    message(FATAL_ERROR "only ${_n} hashes")
endif()
if(NOT _hashes_on STREQUAL _hashes_off)
    message(FATAL_ERROR "rumble on and off differ")
endif()
list(LENGTH _felt_on _felt)
if(_felt EQUAL 0)
    message(FATAL_ERROR "rumble on felt nothing: the run does not test it")
endif()
message("same: ${_n} hashes, ${_felt} events felt with rumble on")
