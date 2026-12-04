# The cases of nonascii_paths (tests/common/render_checks.cmake, which defines render()): files
# whose path has a non-ASCII character, in a directory "Frédéric", read by the plug-ins whose file
# opening must take the UTF-8 path: Text's Text File and Subtitle File, ReadCDR and AudioCurve.
# ReadMisc (ImageMagick, which converts UTF-8 paths to wide ones on Windows) is the control. Each
# case has an ASCII twin in a directory "ascii": it shows that the check itself works.
#
# OFX passes file paths as UTF-8 strings. On Windows the narrow C and C++ file APIs take the path in
# the ANSI code page unless the host set a UTF-8 locale (Natron does), so a UTF-8 path may not open
# in other hosts. hostDemo passes its command line as UTF-8 on Windows (NatronGitHub/openfx#484) and
# sets no UTF-8 locale: every case is required on every platform, and on Windows it is the test of
# the plug-ins' UTF-8 file opening (#352).

# the directories, and the tags that name their cases (the output files keep ASCII names)
set(_dir_ascii "${WORK}/ascii")
set(_dir_nonascii "${WORK}/Frédéric")
foreach(_tag ascii nonascii)
  set(_f "${_dir_${_tag}}")
  file(MAKE_DIRECTORY "${_f}")
  file(WRITE "${_f}/probe.txt" "Probe")
  file(WRITE "${_f}/probe.srt" "1\n00:00:01,000 --> 00:00:02,000\nProbe\n")
  file(COPY "${SAMPLES}/fdo65220-2.cdr" "${SAMPLES}/sample.bmp" "${SAMPLES}/sample.wav" DESTINATION "${_f}")
endforeach()

# the reference of the Text File cases: the same text, from the Text param
render(text_ref net.fxarena.openfx.Text 7 general -s text=Probe)
set(_textref "${_crc}")
foreach(_tag ascii nonascii)
  set(_f "${_dir_${_tag}}")
  # Text File: the render must be that of its text, not of the Text param's default
  render(textfile_${_tag} net.fxarena.openfx.Text 7 general -s "file=${_f}/probe.txt")
  if(NOT _w STREQUAL "")
    if(NOT _crc STREQUAL _textref)
      message("FAIL textfile_${_tag}: crc32 ${_crc}, not that of the text (${_textref}): the file was not read")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   textfile_${_tag}")
    endif()
  endif()
  # Subtitle File: loading it replaces the Text param by the cue's keys (hostDemo's string params
  # keep only the last value set, the "" that ends the cue)
  render(subtitle_${_tag} net.fxarena.openfx.Text 7 general -s text=Probe -s "subtitle=${_f}/probe.srt")
  if(NOT _w STREQUAL "")
    string(JSON _text GET "${_json}" params text value)
    if(_text STREQUAL "Probe")
      message("FAIL subtitle_${_tag}: the Text param is unchanged: the file was not read")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   subtitle_${_tag}")
    endif()
  endif()
  # ReadCDR and ReadMisc: the file is read (ReadCDR at 45 DPI, as readcdr_dpi45, to keep it small)
  render(readcdr_${_tag} fr.inria.openfx.ReadCDR 1 general -s "filename=${_f}/fdo65220-2.cdr" -s dpi=45)
  if(NOT _w STREQUAL "")
    message("ok   readcdr_${_tag}: ${_w}x${_h}")
  endif()
  render(readmisc_${_tag} fr.inria.openfx.ReadMisc 1 general -s "filename=${_f}/sample.bmp")
  if(NOT _w STREQUAL "")
    message("ok   readmisc_${_tag}: ${_w}x${_h}")
  endif()
  # AudioCurve (in the bundle with sox only): setting the file sets the Frame Range to its length
  # (one second, 24 frames at the default 24 fps, make_samples.cpp), and Generate keys the Curve
  # Data at each of those frames; a file that doesn't open leaves the default range and no key
  if(AUDIO)
    render(audiocurve_${_tag} net.fxarena.openfx.AudioCurve 1 generator -i Source=none -s "audio=${_f}/sample.wav" -s generate)
    if(NOT _w STREQUAL "")
      string(JSON _end GET "${_json}" params frames value 1)
      string(JSON _keys ERROR_VARIABLE _err LENGTH "${_json}" params curve keys)
      if(NOT _end EQUAL 24 OR NOT _keys EQUAL 24)
        message("FAIL audiocurve_${_tag}: Frame Range end ${_end}, ${_keys} keys, expected 24 and 24: the file was not read")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   audiocurve_${_tag}: 24 keys")
      endif()
    endif()
  endif()
endforeach()
