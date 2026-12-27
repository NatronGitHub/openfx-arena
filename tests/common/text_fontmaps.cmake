# TextOFX's fontmaps used by several threads at once and across custom font changes
# (text_fontmaps.cpp, which says what it checks).
#
#   cmake -DTEXT_FONTMAPS=<text_fontmaps> -DPLUGIN_PATH=<dir with Arena.ofx.bundle> -DOCIO=<config.ocio>
#         -DWORK=<dir> -DCACHE=<dir> -P text_fontmaps.cmake
#
# WORK is wiped at each run; CACHE is not: fontconfig's cache, as in hostdemo.cmake.
cmake_minimum_required(VERSION 3.21...3.31) # as CMakeLists.txt
foreach(_v TEXT_FONTMAPS PLUGIN_PATH OCIO WORK CACHE)
  if(NOT DEFINED ${_v})
    message(FATAL_ERROR "text_fontmaps.cmake: ${_v} is not set")
  endif()
  get_filename_component(${_v} "${${_v}}" ABSOLUTE)
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/testenv.cmake") # native(), test_env(), check_error_logs()

test_env("${WORK}" "${PLUGIN_PATH}" "${OCIO}")
test_cache("${CACHE}")

native(_nlog "${WORK}/text_fontmaps.ofxTestLog.txt")
set(ENV{OFX_PLUGIN_LOGFILE} "${_nlog}")
execute_process(
  COMMAND "${TEXT_FONTMAPS}" --threads 4 --passes 50
  WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE _r OUTPUT_VARIABLE _out ERROR_VARIABLE _err
  TIMEOUT 600)
message("${_out}${_err}")
check_error_logs("${WORK}" _bad)
if(NOT "${_r}" STREQUAL "0" OR _bad)
  message(FATAL_ERROR "text_fontmaps: ${_r}")
endif()
