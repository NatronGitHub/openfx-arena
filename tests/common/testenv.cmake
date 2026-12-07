# The environment setup and the ERROR-log check that the cmake -P test drivers of this
# directory share (include()d by hostdemo.cmake, reader_window.cmake, reader_malformed.cmake,
# mt_unload.cmake, render_checks.cmake, readsvg_dpi.cmake and text_srt.cmake). Each driver still
# sets what differs: the directory of the caches (test_cache()), the load mode and the threads.

# native paths for the programs under test: backslashes on Windows (file(TO_NATIVE_PATH) would
# also escape the spaces elsewhere)
macro(native _out _path)
  if(CMAKE_HOST_WIN32)
    file(TO_NATIVE_PATH "${_path}" ${_out})
  else()
    set(${_out} "${_path}")
  endif()
endmacro()

# test_env(<work> <plugin path> <ocio config>): wipes and creates the work directory, and sets
# the environment of the programs under test (they are run directly, so that a crash is reported
# as such): OFX_PLUGIN_PATH, OCIO, and HOME in the work directory, so that the plug-ins' files in
# the home directory (e.g. HaldCLUT's ~/.clut) stay in the build tree. On Windows, HaldCLUT takes
# its home from HOMEDRIVE and HOMEPATH instead, so these are the work directory too (a drive-letter
# path, as CI's are)
function(test_env _work _pluginpath _ocio)
  file(REMOVE_RECURSE "${_work}")
  file(MAKE_DIRECTORY "${_work}")
  native(_n "${_pluginpath}")
  set(ENV{OFX_PLUGIN_PATH} "${_n}")
  native(_n "${_ocio}")
  set(ENV{OCIO} "${_n}")
  native(_n "${_work}")
  set(ENV{HOME} "${_n}")
  if(CMAKE_HOST_WIN32 AND _n MATCHES "^([A-Za-z]:)(.*)$")
    set(ENV{HOMEDRIVE} "${CMAKE_MATCH_1}")
    set(ENV{HOMEPATH} "${CMAKE_MATCH_2}")
  endif()
endfunction()

# test_cache(<dir>): creates <dir> and puts the caches that would otherwise go to the home
# directory there, e.g. fontconfig's. <dir> is either a directory kept between runs (so that
# fontconfig doesn't rebuild its cache) or the work directory. Elsewhere fontconfig's cache is in
# XDG_CACHE_HOME. On Windows, fonts.conf asks for the local application data folder
# (WINDOWSUSERFONTDIR, LOCAL_APPDATA_FONTCONFIG_CACHE, its first cache directory), which Windows
# resolves as %USERPROFILE%\AppData\Local, not from LOCALAPPDATA, and which must exist: without
# it, every fontconfig config load printed "SHGetFolderPathA failed" and "Cannot load config
# file" (Text, TextOFX). So USERPROFILE is <dir> there, and has that folder; the plug-ins' home
# files go to HOME (HaldCLUT's to HOMEDRIVE and HOMEPATH), which stay in the work directory.
function(test_cache _dir)
  file(MAKE_DIRECTORY "${_dir}")
  native(_n "${_dir}")
  set(ENV{XDG_CACHE_HOME} "${_n}")
  # ImageMagick takes its user config folder (policy.xml, type.xml) from the first of
  # XDG_CONFIG_HOME, LOCALAPPDATA, APPDATA and USERPROFILE that is set (IM7 MagickCore/configure.c),
  # and fontconfig reads $XDG_CONFIG_HOME/fontconfig: an empty folder here, so that the caller's
  # config isn't read
  file(MAKE_DIRECTORY "${_dir}/config")
  native(_c "${_dir}/config")
  set(ENV{XDG_CONFIG_HOME} "${_c}")
  if(CMAKE_HOST_WIN32)
    set(ENV{USERPROFILE} "${_n}")
    file(MAKE_DIRECTORY "${_dir}/AppData/Local")
    # ImageMagick's user config and module folder, %LOCALAPPDATA%\ImageMagick, in the test cache:
    # only a fallback, which it reads when XDG_CONFIG_HOME (XDG_CACHE_HOME for OpenCL) is unset,
    # and both are set above
    native(_n "${_dir}/AppData/Local")
    set(ENV{LOCALAPPDATA} "${_n}")
  endif()
endfunction()

# check_error_logs(<work> <out var> [<regex of ERROR lines to ignore>]): a debug build's property
# validation (Support's ofxsLog.cpp) writes an "ERROR : " line in the log of each run
# (OFX_PLUGIN_LOGFILE, <work>/*ofxTestLog.txt) for a host property that is missing or wrong
# (#228). Prints each log that has one, and sets <out var> to the list of those logs.
function(check_error_logs _work _out)
  file(GLOB _logs "${_work}/*ofxTestLog.txt")
  set(_bad "")
  foreach(_l IN LISTS _logs)
    file(STRINGS "${_l}" _errors REGEX "ERROR : ")
    if(ARGC GREATER 2)
      list(FILTER _errors EXCLUDE REGEX "${ARGV2}")
    endif()
    if(_errors)
      list(JOIN _errors "\n" _errors)
      message("FAIL ${_l}:\n${_errors}")
      list(APPEND _bad "${_l}")
    endif()
  endforeach()
  set(${_out} "${_bad}" PARENT_SCOPE)
endfunction()
