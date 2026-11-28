# The cases of regression_render_checks (tests/common/render_checks.cmake, which defines render()
# and border_is_clear()): past bugs that rendered without an error, so that the renders of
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
