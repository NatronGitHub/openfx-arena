# The cases of regression_render_checks (tests/common/render_checks.cmake, which defines render()
# and the checks): past bugs that rendered without an error, so that the renders of
# tests/regression/hostdemo/arena.txt can't show them. Each case names its issue.

# TextOFX 7, Auto size with a stroke: the RoD has a margin of one stroke width around the text,
# which the stroke fits in (half a width outside the outlines, at most one at the mitred joins);
# it used to be cut (#135, PR #206). The stroke is red and the text white by default: the red
# mean is above the green one if the stroke is drawn at all.
render(text7_autosize_stroke net.fxarena.openfx.Text 7 general -s autoSize=1 -s strokeSize=4)
border_is_clear(text7_autosize_stroke)
if(NOT _w STREQUAL "")
  list(GET _mean 0 _red)
  list(GET _mean 1 _green)
  if(NOT _red GREATER _green)
    message("FAIL text7_autosize_stroke: no stroke (red mean ${_red}, green mean ${_green})")
    math(EXPR _failed "${_failed} + 1")
  endif()
endif()

# TextOFX 7, Style Bold with the default Weight: bold, i.e. more ink than the default style on the
# same canvas; the Weight param used to override it, so Bold rendered as Normal (#247, PR #253).
# Version 6 keeps that (it shipped in Natron 2.5.0).
render(text7_regular net.fxarena.openfx.Text 7 general)
set(_regular "")
if(NOT _w STREQUAL "")
  list(GET _mean 3 _regular)
endif()
render(text7_bold net.fxarena.openfx.Text 7 general -s style=1)
if(NOT _w STREQUAL "" AND NOT _regular STREQUAL "")
  list(GET _mean 3 _bold)
  if(NOT _bold GREATER _regular)
    message("FAIL text7_bold: not bolder than text7_regular (alpha mean ${_bold}, regular ${_regular})")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_bold: bolder than text7_regular (alpha mean ${_bold}, regular ${_regular})")
  endif()
endif()

# ReadCDR at a DPI other than the default (90): the page of fdo65220-2.cdr is A4, 8.2677 x 11.6929 in,
# so 744x1052 at 90 DPI and 372x526 at 45 DPI (librsvg rounds each size to the nearest pixel:
# 372.05 x 526.18). The DPI was applied twice: 186x263 (#279). A low DPI keeps the output small.
# the CMake path (forward slashes, which hostDemo takes on Windows too), not native(): render() is a
# macro, which parses its arguments again, so a backslash in them is an escape ("\a" fails)
render(readcdr_dpi45 fr.inria.openfx.ReadCDR 1 general -s "filename=${SAMPLES}/fdo65220-2.cdr" -s dpi=45)
if(NOT _w STREQUAL "")
  if(NOT _w EQUAL 372 OR NOT _h EQUAL 526)
    message("FAIL readcdr_dpi45: ${_w}x${_h}, expected 372x526")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   readcdr_dpi45: 372x526")
  endif()
endif()

# ReadCDR at a DPI of 0, below the range (which starts at 1): a host may pass it (hostDemo does), and
# it rendered at 90 DPI (744x1052). It is clamped to 1 DPI: 8x12 (8.27 x 11.69, rounded) (#287).
render(readcdr_dpi0 fr.inria.openfx.ReadCDR 1 general -s "filename=${SAMPLES}/fdo65220-2.cdr" -s dpi=0)
if(NOT _w STREQUAL "")
  if(NOT _w EQUAL 8 OR NOT _h EQUAL 12)
    message("FAIL readcdr_dpi0: ${_w}x${_h}, expected 8x12")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   readcdr_dpi0: 8x12")
  endif()
endif()

# The ImageMagick filters: their output is premultiplied (composited over black), and must be
# labelled so whatever the input: it took the label of an unpremultiplied input (hostDemo's
# inputs are unpremultiplied), so that the nodes that follow (a colour node's (Un)premult, a
# writer) took it as unpremultiplied (#321). Swirl renders through MagickPluginHelper,
# Reflection by itself.
render(premult_swirl net.fxarena.openfx.Swirl 3 filter -i Source=rod:0,0,64,48)
output_is_premultiplied(premult_swirl)
render(premult_reflection net.fxarena.openfx.Reflection 4 filter -i Source=rod:0,0,64,48)
output_is_premultiplied(premult_reflection)
