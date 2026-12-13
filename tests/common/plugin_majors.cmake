# The plug-in majors, against the previous release: no plug-in's major may be more than 1 above the
# highest major of its identifier in tests/released-versions.txt (its first line is
# "# release <tag> <date>", then comments and "identifier major" lines; no "# bundles" line), and a
# plug-in that the release did not ship must be at major 1. A saved project needs at most one new
# major per release cycle (an incompatible change), and a major that no release shipped changes in
# place. After each release,
# SupportExt/tools/released_versions.py tests/released-versions.json > tests/released-versions.txt
# updates the file, which the test needs; in a clone with the release tags (not CI's shallow
# checkouts), a warning in the test's output says when a newer release than the file's is tagged.
# tests/released-versions.json gives the conditions of the release builds: GPL, sox in the
# SDKs (so AudioCurve ships), RICHTEXT off (Natron's build-plugins.sh passes only LICENSE).
#
# cmake -DVERIFY=<verify_plugin_loads> -DPLUGIN=<bundle binary> -DRELEASED=<released-versions.txt>
#       [-DSRC=<source dir> -DGIT=<git>] -P plugin_majors.cmake
# The identifiers and majors are those that the shipped bundle, Arena.ofx, registers
# (verify_plugin_loads prints "plugin[i] : <identifier> v<major>.<minor>").
# the file, as the messages name it: relative to the source dir
set(_rel "${RELEASED}")
if(SRC)
  file(RELATIVE_PATH _rel "${SRC}" "${RELEASED}")
endif()
if(NOT EXISTS "${RELEASED}")
  message("FAIL  ${_rel}: no such file")
  message(FATAL_ERROR "the majors are not checked: ${_rel} is missing")
endif()
file(STRINGS "${RELEASED}" _lines)
set(_release "")
set(_num 0)
foreach(_line IN LISTS _lines)
  math(EXPR _num "${_num} + 1")
  if(_num EQUAL 1 AND _line MATCHES "^# release ([^ ]+) ")
    set(_release "${CMAKE_MATCH_1}")
  elseif(_line MATCHES "^# (release|bundles) ")
    # the release only on line 1; no "# bundles" line: Arena ships one bundle, all checked
    message("FAIL  ${_rel}:${_num}: unexpected \"# ${CMAKE_MATCH_1}\" line: '${_line}'")
    message(FATAL_ERROR "the majors are not checked: ${_rel} is malformed")
  elseif(NOT _line MATCHES "^#" AND NOT _line MATCHES "^[ \t]*$")
    if(NOT _line MATCHES "^[ \t]*([^ \t]+)[ \t]+([0-9]+)[ \t]*$")
      message("FAIL  ${_rel}:${_num}: expected \"identifier major\": '${_line}'")
      message(FATAL_ERROR "the majors are not checked: ${_rel} is malformed")
    endif()
    set(_base_${CMAKE_MATCH_1} ${CMAKE_MATCH_2})
  endif()
endforeach()
if(_release STREQUAL "")
  message("FAIL  ${_rel}:1: expected \"# release <tag> <date>\"")
  message(FATAL_ERROR "the majors are not checked: ${_rel} is malformed")
endif()
set(_bad 0)
string(REGEX REPLACE "^.*[/\\]([^/\\]+)\\.ofx\\.bundle[/\\].*$" "\\1" _bundle "${PLUGIN}")
execute_process(COMMAND "${VERIFY}" "${PLUGIN}" RESULT_VARIABLE _r OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _r EQUAL 0)
  message(FATAL_ERROR "verify_plugin_loads ${PLUGIN} exited with ${_r}\n${_out}${_err}")
endif()
string(REGEX MATCHALL "plugin\\[[0-9]+\\] : [^ \r\n]+ v[0-9]+" _found "${_out}")
if(NOT _found)
  message(FATAL_ERROR "no plug-in found in ${PLUGIN}\n${_out}${_err}")
endif()
foreach(_p IN LISTS _found)
  string(REGEX REPLACE "^plugin\\[[0-9]+\\] : ([^ ]+) v([0-9]+)$" "\\1;\\2" _p "${_p}")
  list(GET _p 0 _id)
  list(GET _p 1 _major)
  if(DEFINED _base_${_id})
    math(EXPR _allowed "${_base_${_id}} + 1")
    if(_major GREATER _allowed)
      message("FAIL  ${_id} v${_major} (${_bundle}.ofx.bundle): major ${_major}, at most ${_allowed} (its highest major in ${_release} is ${_base_${_id}})")
      math(EXPR _bad "${_bad} + 1")
    endif()
  elseif(NOT _major EQUAL 1)
    message("FAIL  ${_id} v${_major} (${_bundle}.ofx.bundle): major ${_major} (a plug-in not in ${_release} must be major 1)")
    math(EXPR _bad "${_bad} + 1")
  endif()
endforeach()
if(_bad EQUAL 1)
  message("majors: 1 major not allowed, against ${_release} (${_rel})")
elseif(_bad)
  message("majors: ${_bad} majors not allowed, against ${_release} (${_rel})")
else()
  message("majors: ok, against ${_release} (${_rel})")
endif()
# The newest Natron-X.Y.Z tag that HEAD contains, if newer than the file's release: a warning, which
# doesn't fail the test (no git, no tags or a failing git: nothing)
if(GIT AND SRC AND _release MATCHES "^Natron-([0-9]+\\.[0-9]+\\.[0-9]+)$")
  set(_baseline "${CMAKE_MATCH_1}")
  set(_newest "${CMAKE_MATCH_1}")
  execute_process(COMMAND "${GIT}" -C "${SRC}" tag --merged HEAD
                  RESULT_VARIABLE _r OUTPUT_VARIABLE _tags ERROR_QUIET)
  string(REPLACE "\n" ";" _tags "${_tags}")
  foreach(_tag IN LISTS _tags)
    if(_r EQUAL 0 AND _tag MATCHES "^Natron-([0-9]+\\.[0-9]+\\.[0-9]+)$" AND CMAKE_MATCH_1 VERSION_GREATER _newest)
      set(_newest "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  if(_newest VERSION_GREATER _baseline)
    message("WARNING  majors baseline is ${_release} but Natron-${_newest} is released: regenerate ${_rel}")
  endif()
endif()
if(_bad)
  message(FATAL_ERROR "majors not allowed against the previous release (see \"majors:\" above)")
endif()
