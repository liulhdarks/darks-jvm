# Test driver: runs a command and checks its exit code and output.
#
# Required: PROG, EXPECT_RC.
# Optional: ARGS (list), EXPECT_TEXT (CMake regex).

if(NOT DEFINED PROG)
    message(FATAL_ERROR "check.cmake: PROG is not set")
endif()

# A multi-entry class path is spelled with '|' in the -DARGS list, because a
# literal ';' would be parsed as CMake's list separator and split the
# argument.  Substitute the platform separator here; on Windows the ';' must
# remain inside one argument, so it is escaped as "\;".
if(DEFINED ARGS AND ARGS MATCHES "\\|")
    if(WIN32)
        string(REPLACE "|" "\\;" ARGS "${ARGS}")
    else()
        string(REPLACE "|" ":" ARGS "${ARGS}")
    endif()
endif()

# Optional: a file that must NOT exist before the run and must exist after it
# (used to observe native JNI_OnUnload side effects).
if(DEFINED REMOVE_FILE AND EXISTS "${REMOVE_FILE}")
    file(REMOVE "${REMOVE_FILE}")
endif()

# Optional list of KEY=VALUE environment overrides; the test binary is run
# through "cmake -E env" so the harness stays portable.
set(_command "${PROG}")
if(DEFINED ENV_VARS)
    set(_command "${CMAKE_COMMAND}" -E env ${ENV_VARS} "${PROG}")
endif()

if(DEFINED TIMEOUT)
    execute_process(
        COMMAND ${_command} ${ARGS}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        TIMEOUT ${TIMEOUT}
    )
else()
    execute_process(
        COMMAND ${_command} ${ARGS}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
    )
endif()

set(all_output "${out}${err}")

if(NOT "${rc}" STREQUAL "${EXPECT_RC}")
    message(FATAL_ERROR
        "check.cmake: expected exit code ${EXPECT_RC}, got ${rc}\n"
        "command: ${PROG} ${ARGS}\n"
        "output:\n${all_output}")
endif()

if(DEFINED EXPECT_TEXT)
    if(NOT all_output MATCHES "${EXPECT_TEXT}")
        message(FATAL_ERROR
            "check.cmake: output did not match '${EXPECT_TEXT}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()

if(DEFINED EXPECT_FILE AND NOT EXISTS "${EXPECT_FILE}")
    message(FATAL_ERROR
        "check.cmake: expected file '${EXPECT_FILE}' was not created\n"
        "command: ${PROG} ${ARGS}\n"
        "output:\n${all_output}")
endif()

# Optional anti-pattern: the output must NOT match this regex.
if(DEFINED EXPECT_NO_TEXT)
    if(all_output MATCHES "${EXPECT_NO_TEXT}")
        message(FATAL_ERROR
            "check.cmake: output unexpectedly matched '${EXPECT_NO_TEXT}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()

if(DEFINED EXPECT_TEXT2)
    if(NOT all_output MATCHES "${EXPECT_TEXT2}")
        message(FATAL_ERROR
            "check.cmake: output did not match '${EXPECT_TEXT2}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()

if(DEFINED EXPECT_TEXT3)
    if(NOT all_output MATCHES "${EXPECT_TEXT3}")
        message(FATAL_ERROR
            "check.cmake: output did not match '${EXPECT_TEXT3}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()

if(DEFINED EXPECT_TEXT4)
    if(NOT all_output MATCHES "${EXPECT_TEXT4}")
        message(FATAL_ERROR
            "check.cmake: output did not match '${EXPECT_TEXT4}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()

if(DEFINED EXPECT_TEXT5)
    if(NOT all_output MATCHES "${EXPECT_TEXT5}")
        message(FATAL_ERROR
            "check.cmake: output did not match '${EXPECT_TEXT5}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()

if(DEFINED EXPECT_TEXT6)
    if(NOT all_output MATCHES "${EXPECT_TEXT6}")
        message(FATAL_ERROR
            "check.cmake: output did not match '${EXPECT_TEXT6}'\n"
            "command: ${PROG} ${ARGS}\n"
            "output:\n${all_output}")
    endif()
endif()
