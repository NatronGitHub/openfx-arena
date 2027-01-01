# When ReadSVG and Text show the handles of their transform (transform_overlay.cpp, which says what it checks).
#
#   cmake -DTRANSFORM_OVERLAY=<transform_overlay> -DMODE=natron|group -DSVG=<file.svg>
#         -DPLUGIN_PATH=<dir with Arena.ofx.bundle> -DOCIO=<config.ocio> -DWORK=<dir> -DCACHE=<dir>
#         -P transform_overlay.cmake
#
# WORK is wiped at each run; CACHE is not: fontconfig's cache, as in hostdemo.cmake.
cmake_minimum_required(VERSION 3.21...3.31) # as CMakeLists.txt
foreach(_v TRANSFORM_OVERLAY MODE SVG PLUGIN_PATH OCIO WORK CACHE)
  if(NOT DEFINED ${_v})
    message(FATAL_ERROR "transform_overlay.cmake: ${_v} is not set")
  endif()
endforeach()
foreach(_v TRANSFORM_OVERLAY SVG PLUGIN_PATH OCIO WORK CACHE)
  get_filename_component(${_v} "${${_v}}" ABSOLUTE)
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/testenv.cmake") # native(), test_env(), check_error_logs()

test_env("${WORK}" "${PLUGIN_PATH}" "${OCIO}")
test_cache("${CACHE}")

native(_nlog "${WORK}/transform_overlay.ofxTestLog.txt")
set(ENV{OFX_PLUGIN_LOGFILE} "${_nlog}")
native(_nsvg "${SVG}")
execute_process(
  COMMAND "${TRANSFORM_OVERLAY}" ${MODE} "${_nsvg}"
  WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE _r OUTPUT_VARIABLE _out ERROR_VARIABLE _err
  TIMEOUT 300)
message("${_out}${_err}")
check_error_logs("${WORK}" _bad)
if(NOT "${_r}" STREQUAL "0" OR _bad)
  message(FATAL_ERROR "transform_overlay ${MODE}: ${_r}")
endif()
