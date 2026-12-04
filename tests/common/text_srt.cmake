# TextOFX's Subtitle File: the keys that it sets on the Text param, printed by text_srt
# (text_srt.cpp; hostDemo's string params have no keys). The cases are in CASES.
#
#   cmake -DTEXT_SRT=<text_srt> -DPLUGIN_PATH=<dir with Arena.ofx.bundle> -DOCIO=<config.ocio>
#         -DWORK=<dir> -DCACHE=<dir> -DCASES=<files> -P text_srt.cmake
#
# WORK is wiped at each run; CACHE is not: fontconfig's cache, as in hostdemo.cmake.
cmake_minimum_required(VERSION 3.21...3.31) # as CMakeLists.txt
foreach(_v TEXT_SRT PLUGIN_PATH OCIO WORK CACHE CASES)
  if(NOT DEFINED ${_v})
    message(FATAL_ERROR "text_srt.cmake: ${_v} is not set")
  endif()
endforeach()
foreach(_v TEXT_SRT PLUGIN_PATH OCIO WORK CACHE)
  get_filename_component(${_v} "${${_v}}" ABSOLUTE)
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/testenv.cmake") # native(), test_env(), check_error_logs()

test_env("${WORK}" "${PLUGIN_PATH}" "${OCIO}")
test_cache("${CACHE}")

set(_failed 0)
# check_keys(<name> <major> <srt file> <fps> <key>...): Text <major> at <fps> loads <srt file>
# (a CMake path), and its Text param must have exactly these keys, each "<frame> <text>"
function(check_keys _name _major _srt _fps)
  native(_nsrt "${_srt}")
  native(_nlog "${WORK}/${_name}.ofxTestLog.txt")
  set(ENV{OFX_PLUGIN_LOGFILE} "${_nlog}")
  execute_process(
    COMMAND "${TEXT_SRT}" ${_major} "${_nsrt}" ${_fps}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE _r OUTPUT_VARIABLE _out ERROR_VARIABLE _err
    TIMEOUT 300)
  string(REPLACE "\r" "" _out "${_out}")
  # the "key <frame> <text>" lines, without the plug-in's other output
  string(REGEX MATCHALL "(^|\n)key [^\n]*" _lines "${_out}")
  set(_keys "")
  foreach(_l IN LISTS _lines)
    string(REGEX REPLACE "^\n?key " "" _l "${_l}")
    list(APPEND _keys "${_l}")
  endforeach()
  if(NOT "${_r}" STREQUAL "0")
    message("FAIL ${_name}: text_srt ${_major} ${_srt} ${_fps}: ${_r}\n${_out}${_err}")
    math(EXPR _failed "${_failed} + 1")
  elseif(NOT "${_keys}" STREQUAL "${ARGN}")
    message("FAIL ${_name}: keys \"${_keys}\", expected \"${ARGN}\"")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   ${_name}: ${_keys}")
  endif()
  set(_failed ${_failed} PARENT_SCOPE)
endfunction()

foreach(_c IN LISTS CASES)
  get_filename_component(_c "${_c}" ABSOLUTE)
  include("${_c}")
endforeach()

# the ERROR lines of a debug build's property validation
check_error_logs("${WORK}" _bad)
list(LENGTH _bad _nbad)
math(EXPR _failed "${_failed} + ${_nbad}")
if(_failed GREATER 0)
  message(FATAL_ERROR "text_srt: ${_failed} failed")
endif()
