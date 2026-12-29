# The cases of text_font_variations (tests/common/render_checks.cmake, which defines render()):
# TextOFX 7's Font variations parameter, which sets the axes of a variable font
# (https://github.com/NatronGitHub/openfx-arena/issues/429), with Albert Sans (one axis, wght from
# 100 to 900; PROVENANCE.md here) as its Custom font. wght=650 must draw more ink than Semi bold
# (600) and less than Bold (700), the Weight menu being at Normal; wght=600 must draw what the
# Weight menu's Semi bold draws, the same image, also with the Weight menu at Bold, which the axis
# overrides. An empty Font variations is the default, the render of a project saved without it.
# The text is centred (centerInteract) on the middle of the canvas (x = 280 pixels times hostDemo's
# PAR, 16/15), where it fits at every weight.
set(_vf net.fxarena.openfx.Text 7 general -s canvas=560,96 -s center=298.6666667,48 -s centerInteract=1
    -s size=48 -s text=Hamburgefonstiv
    -s "custom=${CMAKE_CURRENT_LIST_DIR}/AlbertSans-wght.ttf" -s "font=Albert Sans")
set(_vf_ok ON)
foreach(_case default semibold bold wght600 wght650 bold_wght600)
  set(_args "")
  if(_case STREQUAL "semibold")
    set(_args -s weight=7)
  elseif(_case STREQUAL "bold")
    set(_args -s weight=8)
  elseif(_case STREQUAL "wght600")
    set(_args -s fontVariations=wght=600)
  elseif(_case STREQUAL "wght650")
    set(_args -s fontVariations=wght=650)
  elseif(_case STREQUAL "bold_wght600")
    set(_args -s weight=8 -s fontVariations=wght=600)
  endif()
  render(text7_fontvar_${_case} ${_vf} ${_args})
  mean_of(3 _vf_${_case})
  set(_vf_crc_${_case} "${_crc}")
  if(_vf_${_case} STREQUAL "")
    set(_vf_ok OFF)
  endif()
endforeach()
if(_vf_ok)
  # (if(LESS) compares the decimal means as numbers)
  set(_vf_fails "")
  if(NOT _vf_default LESS _vf_semibold OR NOT _vf_semibold LESS _vf_wght650 OR NOT _vf_wght650 LESS _vf_bold)
    list(APPEND _vf_fails "expected Normal < Semi bold < wght=650 < Bold")
  endif()
  if(NOT _vf_crc_wght600 STREQUAL _vf_crc_semibold)
    list(APPEND _vf_fails "wght=600 is not the image of Semi bold")
  endif()
  if(NOT _vf_crc_bold_wght600 STREQUAL _vf_crc_semibold)
    list(APPEND _vf_fails "Bold with wght=600 is not the image of Semi bold")
  endif()
  set(_vf_means "alpha means: Normal ${_vf_default}, Semi bold ${_vf_semibold}, wght=600 ${_vf_wght600}, wght=650 ${_vf_wght650}, Bold ${_vf_bold}, Bold with wght=600 ${_vf_bold_wght600}")
  if(_vf_fails)
    list(JOIN _vf_fails "; " _vf_fails)
    message("FAIL text7_fontvar: ${_vf_fails} (${_vf_means})")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_fontvar: Font variations sets the wght axis (${_vf_means})")
  endif()
endif()
