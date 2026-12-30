# Render plug-ins with openfx's hostDemo and check what they drew, where a successful render
# (tests/common/hostdemo.cmake) doesn't show the bug: from hostDemo's --report (the output size,
# crc32, the mean of each component, and the clip preferences) and the alpha of the output image
# (a PFM), or from its --describe. The cases, each with its issue, are in
# tests/regression/hostdemo/checks.cmake (regression_render_checks) and
# tests/functional/nonascii/cases.cmake (nonascii_paths), given in CASES.
#
#   cmake -DHOSTDEMO=<hostDemo> -DPLUGIN_PATH=<dir with Arena.ofx.bundle> -DOCIO=<config.ocio>
#         -DWORK=<dir> -DSAMPLES=<dir> [-DCACHE=<dir>] [-DREADPDF=ON] [-DAUDIO=ON] [-DRICHTEXT=ON]
#         [-DMAGICK_VERSION=7.1.2-33] [-DMAGICK_SEED=OFF] [-DLCMS2_VERSION=2.17] [-DSVG_VERSION=2.63.5] [-DCASES=<files>]
#         -P render_checks.cmake
#
# SAMPLES is the directory of the sample files, for the cases that read one.
# READPDF: the bundle has ReadPDF (not with OFX_LICENSE=COMMERCIAL). AUDIO: the bundle has
# AudioCurve. RICHTEXT: the bundle has RichText. MAGICK_VERSION: ImageMagick 7's version with its
# patch level, if known. MAGICK_SEED=OFF: the bundle can't seed ImageMagick's random numbers
# (NOMAGICKSEED, with IM=68 or LEGACYIM).
# LCMS2_VERSION: the version of lcms that ReadPSD uses, if known.
# SVG_VERSION: the version of librsvg that ReadSVG uses, if known.
# WORK is wiped at each run; CACHE (default: WORK-cache) is not: fontconfig's cache, as in
# hostdemo.cmake.
cmake_minimum_required(VERSION 3.21...3.31) # as CMakeLists.txt (string(JSON) needs 3.19)
foreach(_v HOSTDEMO PLUGIN_PATH OCIO WORK SAMPLES)
  if(NOT DEFINED ${_v})
    message(FATAL_ERROR "render_checks.cmake: ${_v} is not set")
  endif()
  get_filename_component(${_v} "${${_v}}" ABSOLUTE)
endforeach()
if(NOT DEFINED CACHE)
  # not set(CACHE ...), which is set()'s cache-entry signature and fails without a type
  string(CONCAT CACHE "${WORK}-cache")
endif()
get_filename_component(CACHE "${CACHE}" ABSOLUTE)
if(NOT DEFINED READPDF)
  set(READPDF ON)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/testenv.cmake") # native(), test_env(), check_error_logs()

test_env("${WORK}" "${PLUGIN_PATH}" "${OCIO}")
unset(ENV{OFX_HOSTDEMO_KEEP_LOADED})
test_cache("${CACHE}")

set(_failed 0)
# render(<name> <identifier> <major> <context> [hostDemo arguments...]): renders t=0 (or the
# frame of a --frames argument, which overrides it; the first view) to <WORK>/<name>, and sets _w, _h, _crc, _mean (the list of the mean of each component),
# _alpha (the alpha PFM) and _json (the report); _w is empty if the render failed. A macro parses
# its arguments again: they must have no backslash (pass CMake paths, not native() ones)
macro(render _name _id _major _ctx)
  set(_prefix "${WORK}/${_name}")
  native(_nprefix "${_prefix}")
  # each run its own debug log, so that an ERROR line points at the run that wrote it
  set(ENV{OFX_PLUGIN_LOGFILE} "${_nprefix}.ofxTestLog.txt")
  execute_process(
    COMMAND "${HOSTDEMO}" --quiet --no-std-paths --no-cache -p ${_id} -m ${_major} -c ${_ctx}
            --frames 0 -o "${_nprefix}" --format pfm --report "${_nprefix}.json" ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE _r OUTPUT_VARIABLE _log ERROR_VARIABLE _log
    TIMEOUT 300)
  set(_w "")
  if(NOT "${_r}" STREQUAL "0")
    message("FAIL ${_name}: ${_id} v${_major} ${ARGN}: ${_r}\n${_log}")
    math(EXPR _failed "${_failed} + 1")
  else()
    file(READ "${_prefix}.json" _json)
    string(JSON _w GET "${_json}" renders 0 output w)
    string(JSON _h GET "${_json}" renders 0 output h)
    string(JSON _crc GET "${_json}" renders 0 output crc32)
    set(_mean "")
    foreach(_c RANGE 3)
      string(JSON _m GET "${_json}" renders 0 output mean ${_c})
      list(APPEND _mean "${_m}")
    endforeach()
    # an RGBA output: <prefix>.pfm (RGB) and <prefix>.alpha.pfm
    string(JSON _alpha GET "${_json}" renders 0 output files 1)
  endif()
endmacro()

# render_report(<name> <identifier> <major> <context> [hostDemo arguments...]): renders as render()
# does, for a render that may fail, and judges nothing: sets _r (hostDemo's exit status), _json (the
# report, which hostDemo writes even if the render failed, or "" if there is none) and _pmsg (the
# persistent message that the run ended with, or ""). Its debug log has its own name: a failed render
# logs "ERROR : Caught ..." (Support's mainEntry), which check_error_logs() would count; the other
# ERROR lines are reported here (a FAIL).
macro(render_report _name _id _major _ctx)
  set(_prefix "${WORK}/${_name}")
  native(_nprefix "${_prefix}")
  set(ENV{OFX_PLUGIN_LOGFILE} "${_nprefix}.report.log")
  execute_process(
    COMMAND "${HOSTDEMO}" --quiet --no-std-paths --no-cache -p ${_id} -m ${_major} -c ${_ctx}
            --frames 0 -o "${_nprefix}" --format pfm --report "${_nprefix}.json" ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE _r OUTPUT_VARIABLE _log ERROR_VARIABLE _log
    TIMEOUT 300)
  set(_json "")
  set(_pmsg "")
  if(EXISTS "${_prefix}.json")
    file(READ "${_prefix}.json" _json)
    string(JSON _nmsg ERROR_VARIABLE _jerr LENGTH "${_json}" messages)
    if(_jerr STREQUAL "NOTFOUND" AND _nmsg GREATER 0)
      math(EXPR _imax "${_nmsg} - 1")
      foreach(_i RANGE ${_imax})
        string(JSON _k GET "${_json}" messages ${_i} kind)
        if(_k STREQUAL "persistentMessage")
          string(JSON _pmsg GET "${_json}" messages ${_i} text)
        elseif(_k STREQUAL "clearPersistentMessage")
          set(_pmsg "")
        endif()
      endforeach()
    endif()
  endif()
  set(_errors "")
  if(EXISTS "${_prefix}.report.log")
    file(STRINGS "${_prefix}.report.log" _errors REGEX "ERROR : ")
    list(FILTER _errors EXCLUDE REGEX "ERROR : Caught ")
  endif()
  if(_errors)
    list(JOIN _errors "\n" _errors)
    message("FAIL ${_name}: ERROR lines in ${_prefix}.report.log:\n${_errors}")
    math(EXPR _failed "${_failed} + 1")
  endif()
endmacro()

# render_fails(<name> <regex>): the last render_report() failed cleanly (an exit status other than 0,
# not a crash), and ended with a persistent message that matches regex; prints ok or FAIL
macro(render_fails _name _regex)
  if(NOT "${_r}" MATCHES "^[0-9]+$")
    message("FAIL ${_name}: crashed or timed out (${_r})\n${_log}")
    math(EXPR _failed "${_failed} + 1")
  elseif("${_r}" STREQUAL "0")
    message("FAIL ${_name}: the render succeeded, expected an error \"${_regex}\"")
    math(EXPR _failed "${_failed} + 1")
  elseif(NOT _pmsg MATCHES "${_regex}")
    message("FAIL ${_name}: the render failed (${_r}) with the message \"${_pmsg}\", expected \"${_regex}\"\n${_log}")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   ${_name}: fails with \"${_pmsg}\"")
  endif()
endmacro()

# describe(<name> <identifier> <major>): describes the plug-in with hostDemo --describe (no
# instance, no render) to <WORK>/<name>.json, and sets _json to that JSON, or to "" if it failed
macro(describe _name _id _major)
  native(_nprefix "${WORK}/${_name}")
  set(ENV{OFX_PLUGIN_LOGFILE} "${_nprefix}.ofxTestLog.txt")
  execute_process(
    COMMAND "${HOSTDEMO}" --quiet --no-std-paths --no-cache -p ${_id} -m ${_major} --describe "${_nprefix}.json"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE _r OUTPUT_VARIABLE _log ERROR_VARIABLE _log
    TIMEOUT 300)
  set(_json "")
  if(NOT "${_r}" STREQUAL "0")
    message("FAIL ${_name}: ${_id} v${_major} --describe: ${_r}\n${_log}")
    math(EXPR _failed "${_failed} + 1")
  else()
    file(READ "${WORK}/${_name}.json" _json)
  endif()
endmacro()

# choice_options(<params> <param> <out>): <out>, the options of the choice param <param> of
# <params> (the params array of a --describe), one list item each, or NOTFOUND if <params> has no
# <param>. Each option on its own: string(JSON) gives an array back with \u escapes.
function(choice_options _params _param _out)
  set(_options NOTFOUND)
  string(JSON _np LENGTH "${_params}")
  math(EXPR _np "${_np} - 1")
  foreach(_i RANGE ${_np})
    string(JSON _pname GET "${_params}" ${_i} name)
    if(_pname STREQUAL _param)
      set(_options "")
      string(JSON _no LENGTH "${_params}" ${_i} choiceOptions)
      math(EXPR _no "${_no} - 1")
      foreach(_k RANGE ${_no})
        string(JSON _option GET "${_params}" ${_i} choiceOptions ${_k})
        list(APPEND _options "${_option}")
      endforeach()
    endif()
  endforeach()
  set(${_out} "${_options}" PARENT_SCOPE)
endfunction()

# read_alpha(<name>): _hex, the alpha of the last render() as hex digits (8 per pixel, row by row,
# bottom to top), or empty if it is not a _w x _h alpha PFM (a FAIL)
macro(read_alpha _name)
  set(_hex "")
  # a "Pf" PFM: the header, then w*h little-endian floats, row by row
  set(_header "Pf\n${_w} ${_h}\n-1.0\n")
  string(LENGTH "${_header}" _hl)
  file(READ "${_alpha}" _head LIMIT ${_hl})
  file(READ "${_alpha}" _hex HEX OFFSET ${_hl})
  string(LENGTH "${_hex}" _n)
  math(EXPR _expected "${_w} * ${_h} * 8")
  if(NOT _head STREQUAL _header OR NOT _n EQUAL _expected OR _n EQUAL 0)
    message("FAIL ${_name}: ${_alpha} is not a ${_w}x${_h} alpha PFM")
    math(EXPR _failed "${_failed} + 1")
    set(_hex "")
  endif()
endmacro()

# border_is_clear(<name>): the alpha of the last render() is 0 on the first and last rows and
# columns of its output image, i.e. everything it drew is inside the image
macro(border_is_clear _name)
  if(NOT _w STREQUAL "")
    read_alpha(${_name})
    if(NOT _hex STREQUAL "")
      # the first and last rows, then the first and last pixels of each row (0. is 4 zero bytes)
      math(EXPR _row "${_w} * 8") # hex digits per row
      math(EXPR _o "${_n} - ${_row}")
      string(SUBSTRING "${_hex}" 0 ${_row} _edges)
      string(SUBSTRING "${_hex}" ${_o} ${_row} _piece)
      string(APPEND _edges "${_piece}")
      math(EXPR _ylast "${_h} - 1")
      foreach(_y RANGE ${_ylast})
        math(EXPR _o "${_y} * ${_row}")
        string(SUBSTRING "${_hex}" ${_o} 8 _piece)
        string(APPEND _edges "${_piece}")
        math(EXPR _o "${_o} + ${_row} - 8")
        string(SUBSTRING "${_hex}" ${_o} 8 _piece)
        string(APPEND _edges "${_piece}")
      endforeach()
      if(NOT _edges MATCHES "^0*$")
        message("FAIL ${_name}: alpha on the border of the ${_w}x${_h} image: the drawing is cut")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   ${_name}: ${_w}x${_h}, the border is clear")
      endif()
    endif()
  endif()
endmacro()

# alpha_is_opaque(<name>): the alpha of the last render() is 1 everywhere (1. is 0000803f), i.e.
# it left no pixel transparent
macro(alpha_is_opaque _name)
  if(NOT _w STREQUAL "")
    read_alpha(${_name})
    if(NOT _hex STREQUAL "")
      if(NOT _hex MATCHES "^(0000803f)*$")
        message("FAIL ${_name}: the ${_w}x${_h} image is not opaque everywhere")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   ${_name}: ${_w}x${_h}, opaque")
      endif()
    endif()
  endif()
endmacro()

# output_is_premultiplied(<name>): the last render() labels its output premultiplied
macro(output_is_premultiplied _name)
  if(NOT _w STREQUAL "")
    string(JSON _premult GET "${_json}" clipPreferences outputPremultiplication)
    if(NOT _premult STREQUAL "OfxImageAlphaPremultiplied")
      message("FAIL ${_name}: the output is labelled ${_premult}")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   ${_name}: the output is labelled premultiplied")
    endif()
  endif()
endmacro()

# mean_of(<component> <var>): <var> is the mean of the component (0 to 3, RGBA) of the last
# render(), or empty if it failed
macro(mean_of _component _var)
  set(${_var} "")
  if(NOT _w STREQUAL "")
    list(GET _mean ${_component} ${_var})
  endif()
endmacro()

# last_message(<kind> <regex> <var>): <var> is the index of the last message of the last render()'s
# report of that kind ("persistentMessage", "clearPersistentMessage" or "message") whose text
# matches regex, or -1 (also if the render failed)
macro(last_message _kind _regex _var)
  set(${_var} -1)
  if(NOT _w STREQUAL "")
    string(JSON _nmsg LENGTH "${_json}" messages)
    if(_nmsg GREATER 0)
      math(EXPR _imax "${_nmsg} - 1")
      foreach(_i RANGE ${_imax})
        string(JSON _k GET "${_json}" messages ${_i} kind)
        string(JSON _t GET "${_json}" messages ${_i} text)
        if(_k STREQUAL "${_kind}" AND _t MATCHES "${_regex}")
          set(${_var} ${_i})
        endif()
      endforeach()
    endif()
  endif()
endmacro()

# the cases: render(), border_is_clear() and their own checks, from the case list(s) in CASES (by
# default tests/regression/hostdemo/checks.cmake)
if(NOT DEFINED CASES)
  set(CASES "${CMAKE_CURRENT_LIST_DIR}/../regression/hostdemo/checks.cmake")
endif()
foreach(_c IN LISTS CASES)
  get_filename_component(_c "${_c}" ABSOLUTE)
  include("${_c}")
endforeach()

# the ERROR lines of a debug build's property validation
check_error_logs("${WORK}" _bad)
list(LENGTH _bad _nbad)
math(EXPR _failed "${_failed} + ${_nbad}")
if(_failed GREATER 0)
  message(FATAL_ERROR "render checks: ${_failed} failed")
endif()
