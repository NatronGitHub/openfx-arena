# The cases of regression_render_checks (tests/common/render_checks.cmake, which defines render()
# and the checks): past bugs that rendered without an error, so that the renders of
# tests/regression/hostdemo/arena.txt can't show them. Each case names its issue, or the pull
# request that fixed it when the bug was found there and has no issue.

# ImageMagick 7.1.2-17 and -18 copy the source's intensity instead of its alpha in CopyAlpha
# compositions (MagickCore/composite.c; fixed in 7.1.2-19), with which most Magick plug-ins write
# their output's alpha (MagickPluginHelper, Reflection...): there, the output's alpha is its grey
# level, so the checks of an output's alpha (the Gaussian alpha means and the Reflection opacity,
# below) are skipped; the renders, and their own checks, still run
set(_alpha_checks_skipped OFF)
if(MAGICK_VERSION MATCHES "^7\\.1\\.2-1[78]$")
  set(_alpha_checks_skipped ON)
  message("skipped: the Gaussian alpha-mean and Reflection opacity checks: ImageMagick ${MAGICK_VERSION} copies the intensity, not the alpha, in CopyAlpha compositions (fixed in 7.1.2-19)")
endif()

# What TextOFX 7 and 6, AudioCurve and RichText describe (hostDemo --describe). Text called
# Transform3x3Describe(), which added the Filter and Paint contexts (the Paint one without its
# mandated Brush clip), the Byte and Short depths that render() refuses, and tiles. The Source
# clips of Text and AudioCurve had no components, which a clip must have
# (kOfxImageEffectPropSupportedComponents: "the plugin *must* define at least one") (PR #349);
# RichText's Source had none either (#356).
set(_describe "net.fxarena.openfx.Text 7 General,Generator" "net.fxarena.openfx.Text 6 General,Generator")
if(AUDIO)
  list(APPEND _describe "net.fxarena.openfx.AudioCurve 1 Generator")
endif()
# RichText's Source clip had no components either (#356)
if(RICHTEXT)
  list(APPEND _describe "net.fxarena.openfx.RichText 1 Generator")
endif()
foreach(_d IN LISTS _describe)
  separate_arguments(_d UNIX_COMMAND "${_d}")
  list(GET _d 0 _id)
  list(GET _d 1 _major)
  list(GET _d 2 _expected)
  string(REGEX REPLACE "^.*\\." "" _name "${_id}${_major}_describe")
  describe(${_name} ${_id} ${_major})
  if(NOT _json STREQUAL "")
    set(_errors "")
    set(_contexts "")
    string(JSON _n LENGTH "${_json}" contexts)
    math(EXPR _n "${_n} - 1")
    foreach(_i RANGE ${_n})
      string(JSON _ctx MEMBER "${_json}" contexts ${_i})
      string(REGEX REPLACE "^OfxImageEffectContext" "" _short "${_ctx}")
      list(APPEND _contexts "${_short}")
      string(JSON _depths GET "${_json}" contexts ${_ctx} flags supportedPixelDepths)
      string(REGEX REPLACE "[ \t\r\n]" "" _depths "${_depths}")
      if(NOT _depths STREQUAL "[\"OfxBitDepthFloat\"]")
        list(APPEND _errors "${_short}: depths ${_depths}, expected float only")
      endif()
      string(JSON _tiles GET "${_json}" contexts ${_ctx} flags supportsTiles)
      if(_tiles)
        list(APPEND _errors "${_short}: tiles")
      endif()
      string(JSON _nclips LENGTH "${_json}" contexts ${_ctx} clips)
      math(EXPR _nclips "${_nclips} - 1")
      foreach(_k RANGE ${_nclips})
        string(JSON _clip GET "${_json}" contexts ${_ctx} clips ${_k} name)
        string(JSON _ncomp LENGTH "${_json}" contexts ${_ctx} clips ${_k} supportedComponents)
        if(_ncomp EQUAL 0)
          list(APPEND _errors "${_short}: the ${_clip} clip has no components")
        endif()
      endforeach()
    endforeach()
    # Text never used the Amount of the transform: only version 6, which was released, has it
    if(_id STREQUAL "net.fxarena.openfx.Text" AND _major GREATER_EQUAL 7 AND _json MATCHES "\"transformAmount\"")
      list(APPEND _errors "has transformAmount")
    endif()
    # the number of values used from the dash pattern, which has 3
    if(_id STREQUAL "net.fxarena.openfx.Text" AND _major GREATER_EQUAL 7 AND NOT _json MATCHES "\"strokeDash\",[^}]*\"max\": 3,")
      list(APPEND _errors "the range of strokeDash isn't 0 to 3")
    endif()
    list(SORT _contexts)
    list(JOIN _contexts "," _contexts)
    if(NOT _contexts STREQUAL _expected)
      list(APPEND _errors "contexts ${_contexts}, expected ${_expected}")
    endif()
    if(_errors)
      list(JOIN _errors "; " _errors)
      message("FAIL ${_name}: ${_errors}")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   ${_name}: ${_contexts}, float, no tiles, every clip has components")
    endif()
  endif()
endforeach()

# TextOFX 7 and 6 with a zero scale on one or both axes: cairo can't invert the matrix, so the
# render failed ("Render failed"). The text is flattened to a line or a point, which covers no
# pixel: the render must succeed and draw nothing over the default transparent background
# (PR #349).
foreach(_c "7 0,0" "7 1,0" "6 0,1")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(GET _c 0 _major)
  list(GET _c 1 _scale)
  string(REPLACE "," "x" _sname "${_scale}")
  render(text${_major}_scale${_sname} net.fxarena.openfx.Text ${_major} general -s scale=${_scale})
  mean_of(3 _alpha_mean)
  if(NOT _alpha_mean STREQUAL "")
    if(NOT _alpha_mean EQUAL 0)
      message("FAIL text${_major}_scale${_sname}: alpha mean ${_alpha_mean}, expected nothing drawn")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   text${_major}_scale${_sname}: nothing drawn")
    endif()
  endif()
endforeach()
# ... but the scale applies only without Auto size, and with Uniform only the X scale does: these
# must still draw the text (PR #349)
foreach(_c "autosize -s autoSize=1 -s scale=0,0" "uniform -s uniform=1 -s scale=1,0")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(GET _c 0 _cname)
  list(REMOVE_AT _c 0)
  render(text7_scale0_${_cname} net.fxarena.openfx.Text 7 general ${_c})
  mean_of(3 _alpha_mean)
  if(NOT _alpha_mean STREQUAL "")
    if(NOT _alpha_mean GREATER 0)
      message("FAIL text7_scale0_${_cname}: nothing drawn, expected the text")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   text7_scale0_${_cname}: the text is drawn (alpha mean ${_alpha_mean})")
    endif()
  endif()
endforeach()

# TextOFX 7 at a large Scale: cairo's FreeType backend loaded the glyphs at their size on the
# surface, which FreeType refuses from 49152 pixels per em, so the render failed, from a Scale of
# 768 at the default size (#404). Above 32768 pixels per em, the glyph outlines are now built at a
# smaller size and scaled up. The text is read from files that this script writes, so that the
# full block (U+2588) reaches the plug-in as UTF-8 whatever the command-line encoding. The block,
# centred (centerInteract) on the Center at the middle of a 64x48 canvas (x = 32 pixels times
# hostDemo's PAR, 16/15), covers the canvas at a Scale of 30 (glyphs drawn as before) and above the
# limit: at a Scale of 1000 at the default size of 64 (64000 pixels per em), with and without a
# stroke, and at Scales of 1e5, 3e5 and 1e6 at a size of 16. All those images must be the white
# canvas of the Scale of 30. At 3e5, the outlines were built under the scaled-down CTM with the full
# CTM's translation, past the range of cairo's fixed-point coordinates, and came back elsewhere.
# Without a font that draws the block solid, these image checks are skipped.
# Far past that range, at 1e9, the image must be all or nothing, not a part of the block: empty, or
# the white canvas of the Scale of 30 (at a size of 16, cairo 1.18 on macOS draws nothing from a
# Scale between 1e7 and 2e7, Windows, MSYS2, draws nothing at 1e9, and the Linux builds cover the
# canvas).
file(WRITE "${WORK}/block.txt" "█")
set(_block net.fxarena.openfx.Text 7 general -s canvas=64,48 -s center=34.1333333,24 -s centerInteract=1
           -s "file=${WORK}/block.txt")
render(text7_block_scale30 ${_block} -s size=16 -s scale=30,30)
mean_of(3 _alpha_mean)
set(_crc30 "")
if(_alpha_mean EQUAL 1)
  set(_crc30 "${_crc}")
elseif(NOT _alpha_mean STREQUAL "")
  message("skipped: the text7_block image checks: the block doesn't cover the canvas at a Scale of 30 (alpha mean ${_alpha_mean}): no font draws U+2588 solid")
endif()
foreach(_c "scale1000 -s scale=1000,1000" "scale1000_stroke -s scale=1000,1000 -s strokeSize=3"
           "scale1e5 -s size=16 -s scale=1e5,1e5" "scale3e5 -s size=16 -s scale=3e5,3e5"
           "scale1e6 -s size=16 -s scale=1e6,1e6")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(GET _c 0 _cname)
  list(REMOVE_AT _c 0)
  render(text7_block_${_cname} ${_block} ${_c})
  if(NOT _w STREQUAL "" AND NOT _crc30 STREQUAL "")
    if(NOT _crc STREQUAL _crc30)
      message("FAIL text7_block_${_cname}: crc32 ${_crc}, not that of the white canvas at a Scale of 30 (${_crc30})")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   text7_block_${_cname}: the block covers the canvas, as at a Scale of 30")
    endif()
  endif()
endforeach()
render(text7_block_scale1e9 ${_block} -s size=16 -s scale=1e9,1e9)
mean_of(3 _alpha_mean)
if(NOT _alpha_mean STREQUAL "")
  if(_alpha_mean EQUAL 0)
    message("ok   text7_block_scale1e9: nothing drawn")
  elseif(_crc30 STREQUAL "")
    # (no font draws the block solid: skipped, as said above)
  elseif(_crc STREQUAL _crc30)
    message("ok   text7_block_scale1e9: the block covers the canvas, as at a Scale of 30")
  else()
    message("FAIL text7_block_scale1e9: alpha mean ${_alpha_mean}, expected nothing drawn or the white canvas of a Scale of 30")
    math(EXPR _failed "${_failed} + 1")
  endif()
endif()
# ... also where the layout starts far from the visible text: with Transform unchecked, the layout
# starts at its origin, while the Scale is still about the Center. The outlines were built about
# that point, which a Scale of 3e4 puts past the range of cairo's fixed-point coordinates, and
# nothing was drawn. Here the block is at the bottom right of a 640x480 canvas (Wrap, Align Right,
# Vertical Align Bottom), with the Center inside it (30 pixels from the right and 60 from the
# bottom, the x in canonical coordinates, times the PAR 16/15), and the layout's origin is about
# 600 pixels to its left. At a Scale of 30 (drawn as before) and of 3e4, the block covers the
# canvas: both images must be white.
set(_far net.fxarena.openfx.Text 7 general -s canvas=640,480 -s transform=0 -s wrap=1 -s align=1 -s valign=2
         -s size=200 -s center=650.6666667,60 -s "file=${WORK}/block.txt")
render(text7_far_scale30 ${_far} -s scale=30,30)
mean_of(3 _alpha_mean)
set(_crcfar "")
if(_alpha_mean EQUAL 1)
  set(_crcfar "${_crc}")
elseif(NOT _alpha_mean STREQUAL "")
  message("skipped: text7_far_scale3e4's image check: the block doesn't cover the canvas at a Scale of 30 (alpha mean ${_alpha_mean}): no font draws U+2588 solid")
endif()
render(text7_far_scale3e4 ${_far} -s scale=3e4,3e4)
if(NOT _w STREQUAL "" AND NOT _crcfar STREQUAL "")
  if(NOT _crc STREQUAL _crcfar)
    message("FAIL text7_far_scale3e4: crc32 ${_crc}, not that of the white canvas at a Scale of 30 (${_crcfar})")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_far_scale3e4: the block covers the canvas, as at a Scale of 30")
  endif()
endif()
# ... and where the outlines are scaled, they are where the glyphs would be: the block at a Scale of
# 10 and a size of 16 (160 pixels per em, drawn as before), from the layout's top-left corner at
# the Center (no centerInteract), with an edge on the canvas; then the same, with a second line
# whose space is 5000 points (in markup): it draws nothing, doesn't move the first line, and makes
# the outlines of both lines scaled. Without hinting (Hint Style None, whose outlines don't depend
# on the size), the two images must have the same alpha mean, within 1e-3 (they differ by 1e-4 or
# less: the anti-aliasing). Any font draws the same thing in both.
file(WRITE "${WORK}/block2.txt" "█\n<span size=\"5120000\"> </span>")
set(_edge net.fxarena.openfx.Text 7 general -s canvas=64,48 -s center=34.1333333,24 -s size=16 -s markup=1
          -s hintStyle=1 -s scale=10,10)
render(text7_block_scale10 ${_edge} -s "file=${WORK}/block.txt")
mean_of(3 _alpha_glyphs)
render(text7_block_scale10_outlines ${_edge} -s "file=${WORK}/block2.txt")
mean_of(3 _alpha_mean)
if(NOT _alpha_mean STREQUAL "" AND NOT _alpha_glyphs STREQUAL "")
  # |a - b| <= 1e-3, and the image is neither empty nor full (an edge is on the canvas)
  set(_ok OFF)
  # plain decimals (string(JSON) gives the report's numbers as they are written)
  if(NOT _alpha_glyphs MATCHES "^[0-9]+(\\.[0-9]*)?$" OR NOT _alpha_mean MATCHES "^[0-9]+(\\.[0-9]*)?$")
    message("text7_block_scale10_outlines: the alpha means ${_alpha_glyphs} and ${_alpha_mean} are not plain decimals")
  elseif(_alpha_glyphs GREATER 0 AND _alpha_glyphs LESS 1)
    # CMake has no floating-point arithmetic: compare the means scaled to integers (1e6)
    foreach(_v _alpha_glyphs _alpha_mean)
      string(REGEX MATCH "^([0-9]+)(\\.([0-9]*))?" _m "${${_v}}")
      set(_int "${CMAKE_MATCH_1}")
      set(_frac "${CMAKE_MATCH_3}000000")
      string(SUBSTRING "${_frac}" 0 6 _frac)
      string(REGEX REPLACE "^0+([0-9])" "\\1" _frac "${_frac}")
      math(EXPR ${_v}_e6 "${_int} * 1000000 + ${_frac}")
    endforeach()
    math(EXPR _d "${_alpha_mean_e6} - ${_alpha_glyphs_e6}")
    if(_d LESS_EQUAL 1000 AND _d GREATER_EQUAL -1000)
      set(_ok ON)
    endif()
  endif()
  if(NOT _ok)
    message("FAIL text7_block_scale10_outlines: alpha mean ${_alpha_mean}, expected that of the glyphs (text7_block_scale10: ${_alpha_glyphs}, which must be in (0, 1)) within 1e-3")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_block_scale10_outlines: alpha mean ${_alpha_mean}, as the glyphs (${_alpha_glyphs})")
  endif()
endif()

# ReadSVG 4, an SVG <text> at a large Scale: librsvg draws text through Pango and cairo, which
# might have hit FreeType's limit of about 49152 pixels per em as Text 7 did (#404). It doesn't:
# the same block, centred on a 64x48 document, at a size of 64 and a Scale of 1000 (64000 pixels
# per em), and at a size of 16 and a Scale of 3e4 (480000 pixels per em), must give the white
# canvas of a Scale of 30.
# (the baseline is lower at a size of 64, so that the block still covers the document's centre)
foreach(_f "16;30" "64;48")
  list(GET _f 0 _size)
  list(GET _f 1 _y)
  file(WRITE "${WORK}/block${_size}.svg" "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"48\" viewBox=\"0 0 64 48\">
  <text x=\"32\" y=\"${_y}\" font-size=\"${_size}\" text-anchor=\"middle\" fill=\"#ffffff\">█</text>
</svg>
")
endforeach()
render(readsvg4_block_scale30 net.fxarena.openfx.ReadSVG 4 general -s "filename=${WORK}/block16.svg" -s transformScale=30,30)
mean_of(3 _alpha_mean)
set(_crcsvg30 "")
if(_alpha_mean EQUAL 1)
  set(_crcsvg30 "${_crc}")
elseif(NOT _alpha_mean STREQUAL "")
  message("skipped: the readsvg4_block image checks: the block doesn't cover the canvas at a Scale of 30 (alpha mean ${_alpha_mean}): no font draws U+2588 solid")
endif()
foreach(_c "size64_scale1000 block64 1000" "size16_scale3e4 block16 3e4")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(GET _c 0 _cname)
  list(GET _c 1 _svgname)
  list(GET _c 2 _scale)
  render(readsvg4_block_${_cname} net.fxarena.openfx.ReadSVG 4 general -s "filename=${WORK}/${_svgname}.svg"
         -s transformScale=${_scale},${_scale})
  if(NOT _w STREQUAL "" AND NOT _crcsvg30 STREQUAL "")
    if(NOT _crc STREQUAL _crcsvg30)
      message("FAIL readsvg4_block_${_cname}: crc32 ${_crc}, not that of the white canvas at a Scale of 30 (${_crcsvg30})")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   readsvg4_block_${_cname}: the block covers the canvas, as at a Scale of 30")
    endif()
  endif()
endforeach()

# TextOFX 7 and ReadSVG 4 at a Scale of 1e300: the determinant of the transform overflowed to
# infinity, which cairo refuses ("invalid matrix"), and the render failed (#404). As for a zero
# scale, the render must succeed and draw nothing (ReadSVG already draws nothing from a Scale of
# about 1e4 to 1e6, depending on the size of the document's shapes, past the range of cairo's
# fixed-point coordinates).
foreach(_c "text7_scale1e300 net.fxarena.openfx.Text 7 general -s scale=1e300,1e300"
           "text7_scale1e300_rotate net.fxarena.openfx.Text 7 general -s scale=1e300,1e300 -s rotate=30"
           "readsvg4_scale1e300 net.fxarena.openfx.ReadSVG 4 general -s filename=${SAMPLES}/sample.svg -s transformScale=1e300,1e300")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(GET _c 0 _cname)
  list(REMOVE_AT _c 0)
  render(${_cname} ${_c})
  mean_of(3 _alpha_mean)
  if(NOT _alpha_mean STREQUAL "")
    if(NOT _alpha_mean EQUAL 0)
      message("FAIL ${_cname}: alpha mean ${_alpha_mean}, expected nothing drawn")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   ${_cname}: nothing drawn")
    endif()
  endif()
endforeach()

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

# TextOFX 7, Auto size with a Circle radius or an Arc Angle, which Auto size disables: the image of
# the straight text with its stroke, above. A circle used to draw nothing, and an arc to be drawn in
# the canvas of the straight text.
if(NOT _w STREQUAL "")
  set(_straight "${_crc}")
  foreach(_c "circle -s circleRadius=20" "arc -s arcAngle=180 -s arcRadius=20")
    separate_arguments(_c UNIX_COMMAND "${_c}")
    list(POP_FRONT _c _cname)
    render(text7_autosize_${_cname} net.fxarena.openfx.Text 7 general -s autoSize=1 -s strokeSize=4 ${_c})
    if(NOT _w STREQUAL "")
      if(NOT _crc STREQUAL _straight)
        message("FAIL text7_autosize_${_cname}: not the image of text7_autosize_stroke (means ${_mean})")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   text7_autosize_${_cname}: the image of text7_autosize_stroke")
      endif()
    endif()
  endforeach()
endif()

# TextOFX 7, Auto size with Horizontal align: the canvas is measured with the alignment that is
# drawn. It used to be measured with the lines at the left, which cut the glyphs of a shorter line
# that overhang it, here a slanted T at the right edge.
# The stroke has a margin in the canvas, so nothing may touch the border.
file(WRITE "${WORK}/overhang.txt" "HHHH\nT")
# The slant is fontconfig's, for a font without an italic: without it nothing overhangs.
set(_overhang net.fxarena.openfx.Text 7 general -s autoSize=1 -s transform=0 -s strokeSize=2
    -s "custom=${CMAKE_CURRENT_LIST_DIR}/../../functional/fontvariations/AlbertSans-wght.ttf" -s "font=Albert Sans"
    -s size=150 -s "file=${WORK}/overhang.txt" -s align=1)
render(text7_autosize_upright ${_overhang} -s style=0)
set(_upright "${_crc}")
render(text7_autosize_align ${_overhang} -s style=2)
if(NOT _w STREQUAL "" AND _crc STREQUAL _upright)
  message("skipped: the text7_autosize_align image check: the italic isn't slanted")
else()
  border_is_clear(text7_autosize_align)
endif()
# The same at a reduced render scale, where the font size and the hinted glyphs are rounded: the text
# can be larger than at scale 1, which alone was measured, and its right edge was cut. The stroke leaves a
# margin of two pixels, whatever the hinting of the FreeType version.
foreach(_c "left 0 0.5 4" "right 1 0.5 4" "left 0 0.25 8" "right 1 0.25 8")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(POP_FRONT _c _cname _align _scale _stroke_size)
  render(text7_autosize_${_cname}_${_scale} ${_overhang} -s style=2 -s strokeSize=${_stroke_size} -s align=${_align} --scale ${_scale})
  border_is_clear(text7_autosize_${_cname}_${_scale})
endforeach()

# TextOFX 7, the dashes of the stroke follow the render scale, as the stroke width: at half the
# scale, a text with every length twice as large is the same image. The dashes used to have the
# same length in pixels at every scale.
set(_dash net.fxarena.openfx.Text 7 general -s text=I -s strokeDash=2)
render(text7_dash ${_dash} -s canvas=100,200 -s center=40,190 -s size=120 -s strokeSize=4 -s strokeDashPattern=10,6,0)
set(_full "${_crc}")
if(NOT _w STREQUAL "")
  render(text7_dash_half ${_dash} --scale 0.5 -s canvas=200,400 -s center=80,380 -s size=240 -s strokeSize=8 -s strokeDashPattern=20,12,0)
  if(NOT _w STREQUAL "")
    if(NOT _crc STREQUAL _full)
      message("FAIL text7_dash_half: not the image of text7_dash")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   text7_dash_half: the image of text7_dash")
    endif()
  endif()
endif()

# TextOFX 7, what the Stroke dash count's hint says of 1, 2 and 3: each pattern and its longer form
# are the same image (1: gaps as long as the dashes; 2 and 3: the other values aren't used, or are)
foreach(_c "1 10,6,3 2 10,10,0 same" "2 10,6,3 2 10,6,0 same" "3 10,6,3 2 10,6,0 differs" "3 10,10,10 1 10,0,0 same")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(POP_FRONT _c _n1 _p1 _n2 _p2 _expected)
  set(_dash net.fxarena.openfx.Text 7 general -s text=I -s canvas=100,200 -s center=40,190 -s size=120 -s strokeSize=4)
  render(text7_dash_count_${_n1}_a ${_dash} -s strokeDash=${_n1} -s strokeDashPattern=${_p1})
  set(_first "${_crc}")
  render(text7_dash_count_${_n1}_b ${_dash} -s strokeDash=${_n2} -s strokeDashPattern=${_p2})
  if(_first STREQUAL _crc)
    set(_result same)
  else()
    set(_result differs)
  endif()
  if(NOT _result STREQUAL _expected)
    message("FAIL text7_dash_count: ${_n1} of ${_p1} and ${_n2} of ${_p2}: ${_result}, expected ${_expected}")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_dash_count: ${_n1} of ${_p1} and ${_n2} of ${_p2}: ${_result}")
  endif()
endforeach()

# TextOFX 7, Antialiasing None on the text drawn as outlines, with a stroke, on a circle and on an
# arc: every pixel is either empty or opaque. These were always antialiased.
foreach(_c "stroke -s strokeSize=3" "circle -s circleRadius=60" "arc -s arcAngle=300 -s arcRadius=60")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(POP_FRONT _c _cname)
  render(text7_noaa_${_cname} net.fxarena.openfx.Text 7 general -s canvas=300,200 -s center=160,100 -s size=40 -s antialiasing=1 ${_c})
  if(NOT _w STREQUAL "")
    list(GET _mean 3 _alpha_mean)
    read_alpha(text7_noaa_${_cname})
    if(NOT _hex STREQUAL "")
      # without the 1. (0000803f), only 0. (a regex with both alternatives crashes CMake on Linux)
      string(REPLACE "0000803f" "" _partial "${_hex}")
      if(NOT _partial MATCHES "^0*$" OR NOT _alpha_mean GREATER 0)
        message("FAIL text7_noaa_${_cname}: antialiased, or nothing drawn (alpha mean ${_alpha_mean})")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   text7_noaa_${_cname}: not antialiased")
      endif()
    endif()
  endif()
endforeach()

# TextOFX 7, Letter spacing with Markup checked, which disables it: no effect, also if the markup is
# invalid (a lone &) and drawn as plain text, which used to be spaced.
set(_invalid "")
foreach(_spacing 0 20)
  render(text7_markup_invalid_${_spacing} net.fxarena.openfx.Text 7 general -s markup=1 -s "text=a & b" -s letterSpace=${_spacing})
  if(_w STREQUAL "")
    break()
  endif()
  if(_spacing EQUAL 0)
    set(_invalid "${_crc}")
  elseif(NOT _crc STREQUAL _invalid)
    message("FAIL text7_markup_invalid: Letter spacing changes the image")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_markup_invalid: Letter spacing has no effect")
  endif()
endforeach()

# TextOFX 7: the params that the render doesn't use are disabled, and only those: the disabled params
# after each list of param changes (hostDemo's @dump-params), without the secret ones. An animated
# Circle radius, Stroke size, Stroke dash count or Arc Angle that is 0 at some times leaves the params of
# both states enabled. TextOFX 6 disables none.
set(_transform rotate scale uniform skewX skewY skewOrder center resetCenter transformInteractOpen interactive centerInteract positionRelative)
set(_in_canvas wrap justify align valign scrollX scrollY)
set(_stroke strokeColor strokeDash strokeDashPattern)
set(_font sizeRelative subpixel)
foreach(_c "default 7" "autosize 7 autoSize=1" "no_transform 7 transform=0" "wrap 7 transform=0 wrap=1"
           "autosize_align 7 autoSize=1 transform=0" "circle 7 transform=0 circleRadius=60 arcAngle=90 strokeSize=2"
           "circle_keys 7 circleRadius@0=0 circleRadius@10=60"
           "stroke_arc_keys 7 strokeSize@0=0 strokeSize@10=2 strokeDash@0=0 strokeDash@10=2 arcAngle@0=0 arcAngle@10=90" "arc 7 transform=0 arcAngle=90" "stroke 7 strokeSize=2"
           "dash 7 strokeSize=2 strokeDash=1" "font 7 markup=1 antialiasing=3 sizeUnit=1"
           "subpixel_stroke 7 antialiasing=3 strokeSize=2"
           "file 7 \"file=${CMAKE_CURRENT_LIST_FILE}\"" "nofile 7 \"file=${WORK}/none.txt\"" "text6 6 autoSize=1 circleRadius=60")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(POP_FRONT _c _cname _major)
  list(TRANSFORM _c PREPEND "-s;")
  render(text_states_${_cname} net.fxarena.openfx.Text ${_major} general -s canvas=64,48 ${_c} -s @dump-params)
  if(_w STREQUAL "")
    continue()
  endif()
  set(_expected_default ${_in_canvas} circleWords arcRadius ${_stroke} ${_font})
  set(_expected_autosize ${_transform} canvas ${_in_canvas} circleRadius circleWords arcRadius arcAngle ${_stroke} ${_font})
  set(_expected_no_transform centerInteract justify circleWords arcRadius ${_stroke} ${_font})
  set(_expected_wrap centerInteract circleWords arcRadius ${_stroke} ${_font})
  set(_expected_autosize_align ${_expected_autosize})
  list(REMOVE_ITEM _expected_autosize_align align)
  set(_expected_circle centerInteract justify scrollX scrollY arcRadius arcAngle strokeSize ${_stroke} ${_font})
  set(_expected_circle_keys ${_in_canvas} arcRadius ${_stroke} ${_font})
  set(_expected_stroke_arc_keys ${_in_canvas} circleWords ${_font})
  set(_expected_arc centerInteract justify align scrollX scrollY circleWords strokeSize ${_stroke} ${_font})
  set(_expected_stroke ${_in_canvas} circleWords arcRadius strokeDashPattern ${_font})
  set(_expected_dash ${_in_canvas} circleWords arcRadius ${_font})
  set(_expected_font ${_in_canvas} circleWords arcRadius ${_stroke} size letterSpace)
  set(_expected_subpixel_stroke ${_expected_stroke})
  set(_expected_file ${_expected_default} text subtitle fps)
  set(_expected_nofile ${_expected_default})
  set(_expected_text6)
  string(JSON _states GET "${_json}" paramCheckpoints 0 params)
  string(JSON _n LENGTH "${_states}")
  math(EXPR _n "${_n} - 1")
  set(_disabled "")
  foreach(_i RANGE ${_n})
    string(JSON _p MEMBER "${_states}" ${_i})
    string(JSON _enabled GET "${_states}" ${_p} enabled)
    string(JSON _secret GET "${_states}" ${_p} secret)
    if(NOT _enabled AND NOT _secret)
      list(APPEND _disabled ${_p})
    endif()
  endforeach()
  set(_expected ${_expected_${_cname}})
  list(SORT _expected)
  list(SORT _disabled)
  if(NOT "${_disabled}" STREQUAL "${_expected}")
    message("FAIL text_states_${_cname}: disabled: ${_disabled}; expected: ${_expected}")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text_states_${_cname}: disabled: ${_disabled}")
  endif()
endforeach()

# TextOFX 7, Style Bold with the default Weight: bold, i.e. more ink than the default style on the
# same canvas; the Weight param used to override it, so Bold rendered as Normal (#247, PR #253).
# Version 6 keeps that (it shipped in Natron 2.5.0).
render(text7_regular net.fxarena.openfx.Text 7 general)
set(_regular "")
if(NOT _w STREQUAL "")
  list(GET _mean 3 _regular)
  # Font axes, which the instance computes when it is created (no font param is set here): the axes
  # of the default font, or "none", which depend on the system (#429)
  string(JSON _axes ERROR_VARIABLE _axes_err GET "${_json}" params fontAxes value)
  if(NOT _axes_err STREQUAL "NOTFOUND" OR NOT _axes MATCHES "^Font axes: " OR _axes STREQUAL "Font axes: font not installed")
    message("FAIL text7_regular_fontaxes: Font axes is \"${_axes}\" ${_axes_err}, expected the default font's axes or none")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   text7_regular_fontaxes: \"${_axes}\"")
  endif()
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

# ReadPDF with a poppler data directory next to the host, <host directory>/../Resources/poppler, as in
# the Natron packages: from poppler 0.85 on, poppler-glib replaces poppler's settings whenever no
# document is open, so the directory that ReadPDF set was dropped at the first document, and only
# poppler's own data was used (e.g. for the CJK fonts that a PDF doesn't embed). The text of
# sample_cmap.pdf uses a CMap, ArenaTest-H, that only this directory has: poppler must not report it
# missing. poppler-glib logs its errors at GLib's info level, printed with G_MESSAGES_DEBUG. Without the
# directory (the build tree's hostDemo), the CMap must be reported missing, so that the check can fail
# (PR #348).
if(READPDF)
  set(_pdfdata "${WORK}/pdfdata")
  file(COPY "${HOSTDEMO}" DESTINATION "${_pdfdata}/bin")
  file(WRITE "${_pdfdata}/Resources/poppler/cMap/Adobe-Japan1/ArenaTest-H" [=[
%!PS-Adobe-3.0 Resource-CMap
/CIDInit /ProcSet findresource begin
12 dict begin
begincmap
/CIDSystemInfo 3 dict dup begin /Registry (Adobe) def /Ordering (Japan1) def /Supplement 0 def end def
/CMapName /ArenaTest-H def
/CMapType 1 def
1 begincodespacerange
<0000> <FFFF>
endcodespacerange
1 begincidrange
<0000> <FFFF> 0
endcidrange
endcmap
CMapName currentdict /CMap defineresource pop
end
end
]=])
  set(_cmap_missing "(Couldn't find|Unknown CMap).*ArenaTest-H")
  set(ENV{G_MESSAGES_DEBUG} all)
  render(readpdf_nodata fr.inria.openfx.ReadPDF 1 general -s "filename=${SAMPLES}/sample_cmap.pdf")
  set(_nodata_w "${_w}")
  set(_nodata_log "${_log}")
  set(_hostdemo "${HOSTDEMO}")
  get_filename_component(_hdname "${HOSTDEMO}" NAME)
  set(HOSTDEMO "${_pdfdata}/bin/${_hdname}")
  render(readpdf_data fr.inria.openfx.ReadPDF 1 general -s "filename=${SAMPLES}/sample_cmap.pdf")
  set(HOSTDEMO "${_hostdemo}")
  unset(ENV{G_MESSAGES_DEBUG})
  if(NOT _w STREQUAL "" AND NOT _nodata_w STREQUAL "")
    if(NOT _nodata_log MATCHES "${_cmap_missing}")
      message("FAIL readpdf_nodata: poppler doesn't report the missing CMap ArenaTest-H, so readpdf_data can't fail\n${_nodata_log}")
      math(EXPR _failed "${_failed} + 1")
    elseif(_log MATCHES "${_cmap_missing}")
      message("FAIL readpdf_data: the CMap of Resources/poppler is not found\n${_log}")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   readpdf_data: the CMap of Resources/poppler is found")
    endif()
  endif()
endif()

# OpenRaster without a merged image (mergedimage.png, required since OpenRaster 0.0.2) and with several
# layers: the colour plane showed the bottom layer. It shows the top one, the same image as
# sample_xy.ora's, with a warning that the other layers are not shown (PR #348).
render(openraster_xy fr.inria.openfx.OpenRaster 2 general -s "filename=${SAMPLES}/sample_xy.ora")
set(_crcxy "")
if(NOT _w STREQUAL "")
  set(_crcxy "${_crc}")
endif()
render(openraster_layers fr.inria.openfx.OpenRaster 2 general -s "filename=${SAMPLES}/sample_layers.ora")
last_message(persistentMessage "no merged image" _warned)
if(NOT _w STREQUAL "" AND NOT _crcxy STREQUAL "")
  if(NOT _crc STREQUAL _crcxy)
    message("FAIL openraster_layers: crc32 ${_crc}, not that of the top layer (openraster_xy, ${_crcxy})")
    math(EXPR _failed "${_failed} + 1")
  elseif(_warned LESS 0)
    message("FAIL openraster_layers: no warning about the missing merged image")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   openraster_layers: the top layer, with a warning")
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

# Morphology at render scale 1/2: the kernel size was not scaled (#322), so a Dilate with
# Octagon:4 grew the white squares of a checkerboard as much as Octagon:8 at scale 1. At 1/2, the
# proportion of white (the red mean) must be about that of Octagon:4 at scale 1: between those of
# Octagon:2 and Octagon:6.
set(_morph net.fxarena.openfx.Morphology 2 filter -i "Source=checker:32#rgb")
render(morphology_octagon2 ${_morph} -s kernel=Octagon:2)
mean_of(0 _low)
render(morphology_octagon6 ${_morph} -s kernel=Octagon:6)
mean_of(0 _high)
render(morphology_octagon4_half ${_morph} -s kernel=Octagon:4 --scale 0.5)
if(NOT _w STREQUAL "" AND NOT _low STREQUAL "" AND NOT _high STREQUAL "")
  list(GET _mean 0 _red)
  if(NOT _red GREATER _low OR NOT _red LESS _high)
    message("FAIL morphology_octagon4_half: red mean ${_red}, expected between ${_low} (Octagon:2) and ${_high} (Octagon:6) at scale 1")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   morphology_octagon4_half: red mean ${_red}, between ${_low} and ${_high}")
  endif()
endif()

# A radius that ImageMagick truncates is rounded (#322): at 1/2, Square:3 (1.5) renders as
# Square:4 (2), a centred 5x5 square, not a 4x4 one, which dilates by one pixel more on one side.
render(morphology_square4_half ${_morph} -s kernel=Square:4 --scale 0.5)
set(_crc4 "")
if(NOT _w STREQUAL "")
  set(_crc4 "${_crc}")
endif()
render(morphology_square3_half ${_morph} -s kernel=Square:3 --scale 0.5)
if(NOT _w STREQUAL "" AND NOT _crc4 STREQUAL "")
  if(NOT _crc STREQUAL _crc4)
    message("FAIL morphology_square3_half: crc32 ${_crc}, Square:4 gives ${_crc4}: the radius 1.5 is not rounded to 2")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   morphology_square3_half: same image as Square:4")
  endif()
endif()

# Ring keeps an inner radius below 1 (#322): at 1/2, Ring:1,2 is Ring:0.5,1, the 4 neighbours;
# clamped to Ring:1,1, the ring was empty and the Dilate black.
render(morphology_ring12_half ${_morph} -s kernel=Ring:1,2 --scale 0.5)
mean_of(0 _red)
if(NOT _red STREQUAL "")
  if(NOT _red GREATER 0)
    message("FAIL morphology_ring12_half: black (red mean ${_red}): the ring is empty")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   morphology_ring12_half: red mean ${_red}")
  endif()
endif()

# The same for the distance per pixel of the Distance method (#334): at 1/2, a pixel is two pixels
# of the final render, so Euclidean:4x5% (5% of the range per pixel) gave half the distances of
# the final render, a darker image. At 1/2, the red mean must be between those of
# Euclidean:4x4% and Euclidean:4x6% at scale 1.
set(_dist ${_morph} -s method=6)
render(distance_scale4 ${_dist} -s kernel=Euclidean:4x4%)
mean_of(0 _low)
render(distance_scale6 ${_dist} -s kernel=Euclidean:4x6%)
mean_of(0 _high)
render(distance_scale5_half ${_dist} -s kernel=Euclidean:4x5% --scale 0.5)
if(NOT _w STREQUAL "" AND NOT _low STREQUAL "" AND NOT _high STREQUAL "")
  list(GET _mean 0 _red)
  if(NOT _red GREATER _low OR NOT _red LESS _high)
    message("FAIL distance_scale5_half: red mean ${_red}, expected between ${_low} (Euclidean:4x4%) and ${_high} (Euclidean:4x6%) at scale 1")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   distance_scale5_half: red mean ${_red}, between ${_low} and ${_high}")
  endif()
endif()

# Without a radius, with '%', ImageMagick takes the scale as the radius too (ParseGeometry()):
# Euclidean:x5% is Euclidean:5x5%, so both must give the same image at 1/2 (before #334,
# Euclidean:x5% became Euclidean:x3%, a 3% scale, while Euclidean:5x5% kept its 5%). The test uses
# IterativeDistance, whose reach is the radius times the iterations: with Distance's two-pass
# chamfer, the radius doesn't change the image.
set(_idist ${_morph} -s method=21)
render(distance_noradius_half ${_idist} -s kernel=Euclidean:x5% --scale 0.5)
set(_crc5 "")
if(NOT _w STREQUAL "")
  set(_crc5 "${_crc}")
endif()
render(distance_radius5_half ${_idist} -s kernel=Euclidean:5x5% --scale 0.5)
if(NOT _w STREQUAL "" AND NOT _crc5 STREQUAL "")
  if(NOT _crc STREQUAL _crc5)
    message("FAIL distance_radius5_half: crc32 ${_crc}, Euclidean:x5% gives ${_crc5}: the scale is not the radius")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   distance_radius5_half: same image as Euclidean:x5%")
  endif()
endif()

# The same for a convolution: the sigma of Gaussian was not scaled either (#322). With the default
# Transparent virtual pixels, the blur makes the border of an opaque input transparent, so the alpha
# mean decreases as the sigma grows: at 1/2, Gaussian:0x4 (the radius 0 is "auto") must be between
# Gaussian:0x6 and Gaussian:0x2 at scale 1. The input is opaque everywhere: the checkerboard's alpha
# is the checkerboard itself, whose mean the blur keeps at 0.5, so the three means differed by less
# than 1e-9, which ImageMagick Q16 HDRI's float pixels can't order.
set(_conv net.fxarena.openfx.Morphology 2 filter -i "Source=solid:1,1,1,1" -s method=0)
render(gaussian_sigma2 ${_conv} -s kernel=Gaussian:0x2)
mean_of(3 _high)
render(gaussian_sigma6 ${_conv} -s kernel=Gaussian:0x6)
mean_of(3 _low)
render(gaussian_sigma4_half ${_conv} -s kernel=Gaussian:0x4 --scale 0.5)
if(NOT _w STREQUAL "" AND NOT _low STREQUAL "" AND NOT _high STREQUAL "" AND NOT _alpha_checks_skipped)
  list(GET _mean 3 _alpha_mean)
  if(NOT _alpha_mean GREATER _low OR NOT _alpha_mean LESS _high)
    message("FAIL gaussian_sigma4_half: alpha mean ${_alpha_mean}, expected between ${_low} (Gaussian:0x6) and ${_high} (Gaussian:0x2) at scale 1")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   gaussian_sigma4_half: alpha mean ${_alpha_mean}, between ${_low} and ${_high}")
  endif()
endif()

# Oilpaint at render scale 1/4: the scaled radius was rounded, so radius 1 gave 0, which
# ImageMagick reads as "auto", a wider kernel: the preview was smoother than at radius 4 (#323).
# The scaled radius is at least 1: radius 1 and radius 4 (1 at this scale) give the same image.
set(_oil net.fxarena.openfx.Oilpaint 3 filter -i "Source=checker:10#rgb" --scale 0.25)
render(oilpaint_radius4_quarter ${_oil} -s radius=4)
set(_crc4 "")
if(NOT _w STREQUAL "")
  set(_crc4 "${_crc}")
endif()
render(oilpaint_radius1_quarter ${_oil} -s radius=1)
if(NOT _w STREQUAL "" AND NOT _crc4 STREQUAL "")
  if(NOT _crc STREQUAL _crc4)
    message("FAIL oilpaint_radius1_quarter: crc32 ${_crc}, radius 4 gives ${_crc4}: the radius is not 1")
    math(EXPR _failed "${_failed} + 1")
  else()
    message("ok   oilpaint_radius1_quarter: same image as radius 4")
  endif()
endif()

# Sketch: ImageMagick seeded the sketch's noise at random on each call, so the same frame rendered
# differently every time (a cached frame didn't match its re-render). It is now seeded from the
# frame (PR #362): two renders of the same frame are identical, and the next frame differs.
if(DEFINED MAGICK_SEED AND NOT MAGICK_SEED)
  message("skipped: the Sketch seed checks: the bundle can't seed ImageMagick (NOMAGICKSEED)")
else()
  foreach(_major 3 2)
    set(_sk net.fxarena.openfx.Sketch ${_major} filter -i "Source=checker:10#rgb")
    render(sketch${_major}_first ${_sk})
    set(_crcfirst "")
    if(NOT _w STREQUAL "")
      set(_crcfirst "${_crc}")
    endif()
    render(sketch${_major}_again ${_sk})
    if(NOT _w STREQUAL "" AND NOT _crcfirst STREQUAL "")
      if(NOT _crc STREQUAL _crcfirst)
        message("FAIL sketch${_major}_again: crc32 ${_crc}, the first render gave ${_crcfirst}")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   sketch${_major}_again: same image as the first render")
      endif()
    endif()
    render(sketch${_major}_frame1 ${_sk} --frames 1)
    if(NOT _w STREQUAL "" AND NOT _crcfirst STREQUAL "")
      if(_crc STREQUAL _crcfirst)
        message("FAIL sketch${_major}_frame1: crc32 ${_crc}, the same as frame 0: the noise doesn't vary along the sequence")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   sketch${_major}_frame1: differs from frame 0")
      endif()
    endif()
    # Negative frames (#278): the seed, 1 + the frame as an unsigned long, wrapped, so frames -1
    # and -2 both seeded 0 (-2 gave ~0UL, "at random", replaced by 0) and rendered the same, and
    # the seeds of the other negative frames differed between 32-bit (Windows) and 64-bit unsigned
    # longs. magickFrameSeed() now gives each frame its own 32-bit seed: frame -2 differs from -1.
    render(sketch${_major}_frame_m1 ${_sk} --frames -1)
    set(_crcm1 "")
    if(NOT _w STREQUAL "")
      set(_crcm1 "${_crc}")
    endif()
    render(sketch${_major}_frame_m2 ${_sk} --frames -2)
    if(NOT _w STREQUAL "" AND NOT _crcm1 STREQUAL "")
      if(_crc STREQUAL _crcm1)
        message("FAIL sketch${_major}_frame_m2: crc32 ${_crc}, the same as frame -1: the negative frames share a seed")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   sketch${_major}_frame_m2: differs from frame -1")
      endif()
    endif()
  endforeach()
endif()

# Texture at negative frames (#278): its seed hashed (unsigned)(time), undefined at times <= -1: 0
# on arm64 (frames -1 and -2 rendered the same) and wrapped on x86-64. The time, truncated toward
# zero, is now mapped by magickFrameSeed(), the same on every platform: frame -1 renders the same
# twice, frame -2 differs from it, and frame -0.5 (a motion-blur sample of frame 0) still renders
# as frame 0.
if(DEFINED MAGICK_SEED AND NOT MAGICK_SEED)
  message("skipped: the Texture seed checks: the bundle can't seed ImageMagick (NOMAGICKSEED)")
else()
  set(_tex net.fxarena.openfx.Texture 3 general -s width=64 -s height=48 -i Source=none)
  render(texture_frame_m1 ${_tex} --frames -1)
  set(_crcm1 "")
  if(NOT _w STREQUAL "")
    set(_crcm1 "${_crc}")
  endif()
  render(texture_frame_m1_again ${_tex} --frames -1)
  if(NOT _w STREQUAL "" AND NOT _crcm1 STREQUAL "")
    if(NOT _crc STREQUAL _crcm1)
      message("FAIL texture_frame_m1_again: crc32 ${_crc}, the first render gave ${_crcm1}")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   texture_frame_m1_again: same image as the first render")
    endif()
  endif()
  render(texture_frame_m2 ${_tex} --frames -2)
  if(NOT _w STREQUAL "" AND NOT _crcm1 STREQUAL "")
    if(_crc STREQUAL _crcm1)
      message("FAIL texture_frame_m2: crc32 ${_crc}, the same as frame -1: the negative frames share a seed")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   texture_frame_m2: differs from frame -1")
    endif()
  endif()
  render(texture_frame_0 ${_tex})
  set(_crc0 "")
  if(NOT _w STREQUAL "")
    set(_crc0 "${_crc}")
  endif()
  render(texture_frame_m05 ${_tex} --frames -0.5)
  if(NOT _w STREQUAL "" AND NOT _crc0 STREQUAL "")
    if(NOT _crc STREQUAL _crc0)
      message("FAIL texture_frame_m05: crc32 ${_crc}, frame 0 gave ${_crc0}: a time in (-1, 0) has lost frame 0's seed")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   texture_frame_m05: same image as frame 0")
    endif()
  endif()
endif()

macro(reflection_is_opaque _name)
  if(NOT _alpha_checks_skipped)
    alpha_is_opaque(${_name})
  endif()
endmacro()
# Reflection on an odd size: the mirror and reflection modes split the image in two halves of
# size/2, and left the last row or column transparent (#324). The input is an opaque 15x15 PF
# file (RGB: alpha 1), written here: its value 0.998 (0x3f7f7f7f) has no zero or newline byte,
# and its header has spaces, so that file(WRITE) writes it unchanged on every platform. The
# output must be opaque with the default parameters (Reflection on, Mirror None), with a
# Reflection offset, and in each Mirror mode that splits the image (1 North to 8 SouthEast), with
# and without Reflection.
string(ASCII 127 _del)
string(REPEAT "${_del}${_del}${_del}?" 675 _pixels)
file(WRITE "${WORK}/opaque15.pfm" "PF 15 15 -1.0 ${_pixels}")
set(_refl net.fxarena.openfx.Reflection 4 filter -i Source=file:opaque15.pfm)
render(reflection_odd ${_refl})
reflection_is_opaque(reflection_odd)
render(reflection_odd_offset2 ${_refl} -s offset=2)
reflection_is_opaque(reflection_odd_offset2)
render(reflection_odd_offset-2 ${_refl} -s offset=-2)
reflection_is_opaque(reflection_odd_offset-2)
foreach(_mode RANGE 1 8)
  render(reflection_odd_mirror${_mode} ${_refl} -s mirror=${_mode})
  reflection_is_opaque(reflection_odd_mirror${_mode})
  render(reflection_odd_mirror${_mode}_only ${_refl} -s mirror=${_mode} -s reflection=0)
  reflection_is_opaque(reflection_odd_mirror${_mode}_only)
endforeach()

# Reflection on a one-row input (#335): half the height is 0, and the offset ended at +1 whatever
# its value (the second clamp undid the first's -1), so the reflection's crop height was -1. There
# is no row for the reflection: the output must be opaque, with no offset, a positive one and a
# negative one.
string(REPEAT "${_del}${_del}${_del}?" 45 _pixels)
file(WRITE "${WORK}/opaque15x1.pfm" "PF 15 1 -1.0 ${_pixels}")
set(_refl net.fxarena.openfx.Reflection 4 filter -i Source=file:opaque15x1.pfm)
render(reflection_row ${_refl})
reflection_is_opaque(reflection_row)
render(reflection_row_offset2 ${_refl} -s offset=2)
reflection_is_opaque(reflection_row_offset2)
render(reflection_row_offset-2 ${_refl} -s offset=-2)
reflection_is_opaque(reflection_row_offset-2)

# A Font family string that names no installed font (a project saved on another machine): TextOFX 7
# and 6, Text and Polaroid rendered another font, the substitute of Pango or ImageMagick, without
# saying so. The render must fail with an error that names the family. TextOFX must still render a
# generic family (sans-serif), and a family that a fontconfig alias maps to an installed font (not
# tested: the aliases and fonts differ between the CI systems); ImageMagick doesn't (it
# fails with UnableToReadFont), so Text and Polaroid report it as not installed (#373).
foreach(_c "text7 net.fxarena.openfx.Text 7 general font"
           "text6 net.fxarena.openfx.Text 6 general font"
           "text5 net.fxarena.openfx.Text 5 general font -i Source=none -s width=64 -s height=48"
           "polaroid net.fxarena.openfx.Polaroid 2 filter selectedFont")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(POP_FRONT _c _cname _id _major _ctx _param)
  render_report(${_cname}_nosuchfont ${_id} ${_major} ${_ctx} ${_c} -s ${_param}=NoSuchFont)
  render_fails(${_cname}_nosuchfont "^Font family 'NoSuchFont' is not installed$")
  if(_cname STREQUAL "text7")
    # Font axes doesn't show the substitute font's axes (#429)
    set(_axes "")
    if(NOT _json STREQUAL "")
      string(JSON _axes ERROR_VARIABLE _axes_err GET "${_json}" params fontAxes value)
    endif()
    if(NOT _axes STREQUAL "Font axes: font not installed")
      message("FAIL text7_nosuchfont_fontaxes: Font axes is \"${_axes}\", expected \"Font axes: font not installed\"")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   text7_nosuchfont_fontaxes: \"${_axes}\"")
    endif()
  endif()
  if(_id STREQUAL "net.fxarena.openfx.Text" AND NOT _major EQUAL 5)
    render(${_cname}_sansserif ${_id} ${_major} ${_ctx} ${_c} -s ${_param}=sans-serif)
    if(NOT _w STREQUAL "")
      message("ok   ${_cname}_sansserif: renders")
    endif()
  else()
    render_report(${_cname}_sansserif ${_id} ${_major} ${_ctx} ${_c} -s ${_param}=sans-serif)
    render_fails(${_cname}_sansserif "^Font family 'sans-serif' is not installed$")
  endif()
endforeach()

# The default of the Font family menu of Text and Polaroid: Arial, else the fallback font
# (DejaVu-Sans-Book, else DejaVu-Sans), else the first option. Arial was skipped when it was the first
# option, so that the menu defaulted to the fallback when both were installed, and the fallback was
# looked up under one name only, DejaVu-Sans-Book with ImageMagick 7, which Rocky Linux 9 lists as
# DejaVu-Sans (#402). The options are those of hostDemo's --describe: only where Arial is the first
# font can this check fail on the first bug.
foreach(_c "text5 net.fxarena.openfx.Text 5 name" "polaroid net.fxarena.openfx.Polaroid 2 font")
  separate_arguments(_c UNIX_COMMAND "${_c}")
  list(POP_FRONT _c _cname _id _major _param)
  describe(${_cname}_font_default ${_id} ${_major})
  if(NOT _json STREQUAL "")
    string(JSON _ctx MEMBER "${_json}" contexts 0)
    string(JSON _params GET "${_json}" contexts ${_ctx} params)
    choice_options("${_params}" ${_param} _options)
    set(_default "")
    string(JSON _np LENGTH "${_params}")
    math(EXPR _np "${_np} - 1")
    foreach(_i RANGE ${_np})
      string(JSON _pname GET "${_params}" ${_i} name)
      if(_pname STREQUAL _param)
        string(JSON _default GET "${_params}" ${_i} default)
      endif()
    endforeach()
    list(FIND _options Arial _expected)
    foreach(_alt DejaVu-Sans-Book DejaVu-Sans)
      if(_expected EQUAL -1)
        list(FIND _options ${_alt} _expected)
      endif()
    endforeach()
    if(_expected EQUAL -1)
      set(_expected 0)
    endif()
    if(_options STREQUAL "NOTFOUND" OR NOT _default EQUAL _expected)
      message("FAIL ${_cname}_font_default: the default is \"${_default}\", expected ${_expected}")
      math(EXPR _failed "${_failed} + 1")
    elseif(_options STREQUAL "")
      message("skipped: ${_cname}_font_default: ImageMagick lists no font")
    else()
      list(GET _options ${_expected} _font)
      message("ok   ${_cname}_font_default: option ${_expected} (${_font})")
    endif()
  endif()
endforeach()

# Polaroid with an empty or blank Caption: ImageMagick's PolaroidImage() sized the caption from text
# metrics that it never measured for an empty text, and failed (NegativeOrZeroImageSize), so the node
# never rendered (#391). It must render the frame alone, and look up no font: a Font family that names
# no installed font must not fail it. The three renders must be the same image, and not hostDemo's
# opaque Source passed through (as when PolaroidImage() returns no image): the corner of the image,
# outside the tilted frame, is transparent.
set(_crc_empty "")
foreach(_c "empty;caption=" "blank;caption= " "nosuchfont;caption=;selectedFont=NoSuchFont")
  list(POP_FRONT _c _cname)
  list(TRANSFORM _c PREPEND "-s;")
  render(polaroid_nocaption_${_cname} net.fxarena.openfx.Polaroid 2 filter ${_c})
  if(NOT _w STREQUAL "")
    if(_cname STREQUAL "empty")
      set(_crc_empty "${_crc}")
      read_alpha(polaroid_nocaption_empty)
      string(SUBSTRING "${_hex}" 0 8 _corner)
    endif()
    if(_cname STREQUAL "empty" AND NOT _hex STREQUAL "" AND NOT _corner STREQUAL "00000000")
      message("FAIL polaroid_nocaption_empty: the corner's alpha is ${_corner} (hex), not 0: no frame")
      math(EXPR _failed "${_failed} + 1")
    elseif(NOT _crc STREQUAL _crc_empty)
      message("FAIL polaroid_nocaption_${_cname}: crc32 ${_crc}, expected ${_crc_empty} (the empty caption's)")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   polaroid_nocaption_${_cname}: renders (crc32 ${_crc})")
    endif()
  endif()
endforeach()

# ReadPSD with color management on, in an ImageMagick without lcms: the image was rendered unmanaged,
# with an error message. The render must fail, as for a missing profile (#373); the colour-managed
# cases below are skipped then.
render_report(readpsd_icc_lcms net.fxarena.openfx.ReadPSD 2 general -s icc=1 -s "filename=${SAMPLES}/sample.psd")
set(_nolcms OFF)
if(NOT "${_r}" STREQUAL "0" AND _pmsg MATCHES "^LCMS support missing")
  set(_nolcms ON)
  message("ok   readpsd_icc_lcms: ImageMagick has no lcms, and the render fails; the colour-managed cases are skipped")
elseif(NOT "${_r}" STREQUAL "0")
  message("FAIL readpsd_icc_lcms: the render failed (${_r}) with the message \"${_pmsg}\"\n${_log}")
  math(EXPR _failed "${_failed} + 1")
else()
  message("ok   readpsd_icc_lcms: ImageMagick has lcms")
endif()
if(NOT _nolcms)
  # ReadPSD with color management on and an output ICC profile that this machine doesn't have (a
  # project saved on another machine, which sets the hidden name): the profile was silently not
  # applied (#331). The render must fail with an error that names it (#373), and render once another
  # profile (here None) is picked. The menu then shows the missing name, as an extra option past this
  # machine's profiles, rather than the default sRGB or another profile that a host restored by its
  # index, and the name is kept (#342).
  set(_psd net.fxarena.openfx.ReadPSD 2 general -s icc=1 -s iccOutSelected=NoSuchProfile -s "filename=${SAMPLES}/sample.psd")
  # The missing case: the menu shows the extra option, and the render fails. Picking the extra option
  # (hostDemo finds it by its label) keeps the name and the error.
  set(_extra "")
  foreach(_case missing repick)
    if(_case STREQUAL "missing")
      render_report(readpsd_icc_${_case} ${_psd})
    else()
      render_report(readpsd_icc_${_case} ${_psd} -s "iccOut=NoSuchProfile (not installed)")
    endif()
    if(NOT _json STREQUAL "")
      string(JSON _menu GET "${_json}" params iccOut value)
      string(JSON _name GET "${_json}" params iccOutSelected value)
      if(_case STREQUAL "missing")
        set(_extra "${_menu}")
      endif()
      if(NOT _menu GREATER 0 OR NOT _menu EQUAL _extra OR NOT _name STREQUAL "NoSuchProfile")
        message("FAIL readpsd_icc_${_case}: the menu is ${_menu} and the name \"${_name}\", expected the extra option (${_extra}, not None) and \"NoSuchProfile\"")
        math(EXPR _failed "${_failed} + 1")
      else()
        render_fails(readpsd_icc_${_case} "^Output color profile .NoSuchProfile. is not installed$")
      endif()
    else()
      message("FAIL readpsd_icc_${_case}: no report (${_r})\n${_log}")
      math(EXPR _failed "${_failed} + 1")
    endif()
  endforeach()
  # The changed case: picking None sets the name, and renders.
  render(readpsd_icc_changed ${_psd} -s iccOut=0)
  if(NOT _w STREQUAL "")
    string(JSON _menu GET "${_json}" params iccOut value)
    string(JSON _name GET "${_json}" params iccOutSelected value)
    if(NOT _menu EQUAL 0 OR NOT _name STREQUAL "None")
      message("FAIL readpsd_icc_changed: the menu is ${_menu} and the name \"${_name}\", expected 0 and \"None\"")
      math(EXPR _failed "${_failed} + 1")
    else()
      message("ok   readpsd_icc_changed")
    endif()
  endif()

  # ReadPSD with color management on: the default profiles (#340).
  set(_psdin net.fxarena.openfx.ReadPSD 2 general -s icc=1 -s "filename=${SAMPLES}/sample.psd")
  render(readpsd_icc_in_none ${_psdin})
  if(NOT _w STREQUAL "")
    # The output and RGB menus default to sRGB, by its whole description: the default was the last
    # profile whose description contained "sRGB" (ghostscript's e-sRGB, for example), and None when
    # sRGB was listed first (found in #340). The menus list the profiles that ReadPSD found, wherever
    # the system keeps them (on Linux /usr/share/color/icc, where ghostscript and colord install
    # sRGB): None is only right if no option is sRGB. The options are those of hostDemo's --describe.
    set(_srgbnames "^(sRGB|sRGB IEC61966-2\\.1|Artifex Software sRGB ICC Profile)$")
    # describe() sets _json: keep the render's report
    set(_report "${_json}")
    describe(readpsd_icc_describe net.fxarena.openfx.ReadPSD 2)
    set(_params "")
    if(NOT _json STREQUAL "")
      string(JSON _params GET "${_json}" contexts OfxImageEffectContextGeneral params)
    endif()
    set(_json "${_report}")
    foreach(_p iccOut iccRGB)
      # the first option of the menu that is sRGB, from the description
      set(_srgb "")
      set(_found OFF)
      if(NOT _params STREQUAL "")
        choice_options("${_params}" ${_p} _options)
        if(NOT _options STREQUAL "NOTFOUND")
          set(_found ON)
          foreach(_option IN LISTS _options)
            if(_srgb STREQUAL "" AND _option MATCHES "${_srgbnames}")
              set(_srgb "${_option}")
            endif()
          endforeach()
        endif()
      endif()
      string(JSON _menu GET "${_json}" params ${_p} value)
      string(JSON _name GET "${_json}" params ${_p}Selected value)
      if(NOT _params STREQUAL "" AND NOT _found)
        message("FAIL readpsd_icc_default_${_p}: not in hostDemo's --describe")
        math(EXPR _failed "${_failed} + 1")
      elseif(_menu EQUAL 0 AND NOT _srgb STREQUAL "")
        message("FAIL readpsd_icc_default_${_p}: the menu defaults to None, but it lists \"${_srgb}\"")
        math(EXPR _failed "${_failed} + 1")
      elseif(_menu EQUAL 0 AND NOT _params STREQUAL "")
        # None is right then, but the sRGB default is not checked (e.g. Rocky 9 without colord)
        message("skipped: readpsd_icc_default_${_p}: no sRGB profile is installed, so the sRGB default is not checked (the menu is at None)")
      elseif(_menu EQUAL 0)
        # (the describe failed, a FAIL above)
      elseif(NOT _name MATCHES "${_srgbnames}")
        message("FAIL readpsd_icc_default_${_p}: the menu defaults to \"${_name}\", not sRGB")
        math(EXPR _failed "${_failed} + 1")
      else()
        message("ok   readpsd_icc_default_${_p}: ${_name}")
      endif()
    endforeach()
  endif()

  # ReadPSD with an input ICC profile that this machine doesn't have: it was not applied, and the output
  # profile then converted the image as with None (#340). The render must fail with an error that names
  # it, as for the output profile above (#373).
  render_report(readpsd_icc_in_missing ${_psdin} -s iccInSelected=NoSuchProfile)
  render_fails(readpsd_icc_in_missing "NoSuchProfile.* not installed$")
endif()

# ReadPSD: a user edit of a param clears the error of the last render, as Nuke doesn't render a node
# again while its persistent message is an error (https://github.com/NatronGitHub/openfx-io/pull/677).
# The ICC profile names returned before GenericReader's changedParam(), which clears it: the error
# stayed after a script set another profile. Here the error is the layer's (a choice past the file's
# layers), which changedParam() sets at once, and hostDemo only runs the query actions (a render
# clears the message first): the error stays without the edit, and the edit of the output profile's
# name clears it. The name is set to None first, so that the last edit moves no menu (the output
# menu defaults to sRGB where it is installed).
set(_psdlayer net.fxarena.openfx.ReadPSD 2 general --query -s "filename=${SAMPLES}/sample.psd"
              -s iccOutSelected=None -s layer=9)
render_report(readpsd_edit_clears_noedit ${_psdlayer})
set(_rbefore "${_r}")
set(_before "${_pmsg}")
render_report(readpsd_edit_clears ${_psdlayer} -s iccOutSelected=None)
if(NOT "${_rbefore}" STREQUAL "0" OR NOT "${_r}" STREQUAL "0")
  message("FAIL readpsd_edit_clears: hostDemo failed (${_rbefore} without the edit, ${_r} with it)\n${_log}")
  math(EXPR _failed "${_failed} + 1")
elseif(NOT _before STREQUAL "Layer not found in image")
  message("FAIL readpsd_edit_clears: without the edit, the message is \"${_before}\", expected \"Layer not found in image\"")
  math(EXPR _failed "${_failed} + 1")
elseif(NOT _pmsg STREQUAL "")
  message("FAIL readpsd_edit_clears: the edit of the profile name left the message \"${_pmsg}\"")
  math(EXPR _failed "${_failed} + 1")
else()
  message("ok   readpsd_edit_clears")
endif()
# ... and a valid layer picked after the invalid one clears it (the layer branch of changedParam())
render_report(readpsd_edit_clears_layer ${_psdlayer} -s layer=1)
if(NOT "${_r}" STREQUAL "0")
  message("FAIL readpsd_edit_clears_layer: hostDemo failed (${_r})\n${_log}")
  math(EXPR _failed "${_failed} + 1")
elseif(NOT _pmsg STREQUAL "")
  message("FAIL readpsd_edit_clears_layer: the pick of a valid layer left the message \"${_pmsg}\"")
  math(EXPR _failed "${_failed} + 1")
else()
  message("ok   readpsd_edit_clears_layer")
endif()

# ReadPSD's ICC menus list the profiles by their description, in UTF-8: lcms's ASCII description
# cut each character to one byte, so that a profile described "Écran" was listed as the invalid
# UTF-8 "\xC9cran" (and, in Natron's cascading menus, under the lone byte "\xC9"). Only on macOS,
# where ReadPSD also reads the profiles of ~/Library/ColorSync/Profiles (HOME is WORK): the other
# systems' profile folders are not under HOME. The UTF-8 description needs lcms 2.16 (PR #364).
if(NOT CMAKE_HOST_APPLE)
  message("note: readpsd_icc_utf8 runs on macOS only (ReadPSD's profile folders elsewhere are not under HOME)")
elseif(NOT LCMS2_VERSION OR LCMS2_VERSION VERSION_LESS 2.16)
  message("skipped: readpsd_icc_utf8: lcms ${LCMS2_VERSION} has no UTF-8 profile description (2.16)")
else()
  set(_icc "${WORK}/Library/ColorSync/Profiles")
  file(MAKE_DIRECTORY "${_icc}")
  file(COPY "${SAMPLES}/sample_utf8.icc" DESTINATION "${_icc}")
  describe(readpsd_icc_utf8 net.fxarena.openfx.ReadPSD 2)
  file(REMOVE_RECURSE "${WORK}/Library")
  if(NOT _json STREQUAL "")
    string(JSON _params GET "${_json}" contexts OfxImageEffectContextGeneral params)
    choice_options("${_params}" iccRGB _options)
    if("Écran sRGB" IN_LIST _options)
      message("ok   readpsd_icc_utf8")
    else()
      message("FAIL readpsd_icc_utf8: the RGB menu doesn't list \"Écran sRGB\": ${_options}")
      math(EXPR _failed "${_failed} + 1")
    endif()
  endif()
endif()

# The time domain of Text 5 in the general context, where its only input, the Source, is optional.
# The OFX default time domain (kOfxImageEffectActionGetTimeDomain: "the union of all the frame
# ranges of the non optional input clips, infinite if there are no non optional input clips") leaves
# the optional Source out, so Text 5 must return the Source's frame range itself when the Source is
# connected (hostDemo's inputs have the frame range 0..25), and the host default when it isn't
# (https://github.com/NatronGitHub/Natron/issues/3010). hostDemo gives every clip the range 0..25,
# so the source case checks that the action is trapped, not which range it returns: the Natron-Tests
# case checks that.
foreach(_c "source;kOfxStatOK;[ 0, 25 ]" "nosource;kOfxStatReplyDefault;null")
  list(GET _c 0 _case)
  list(GET _c 1 _status)
  list(GET _c 2 _range)
  set(_args -s width=64 -s height=48)
  if(_case STREQUAL "nosource")
    list(APPEND _args -i Source=none)
  endif()
  render_report(text5_timedomain_${_case} net.fxarena.openfx.Text 5 general ${_args})
  if(_json STREQUAL "")
    message("FAIL text5_timedomain_${_case}: no report (${_r})\n${_log}")
    math(EXPR _failed "${_failed} + 1")
  else()
    # a null timeDomain (an earlier step failed) has no status
    string(JSON _got_status ERROR_VARIABLE _jerr GET "${_json}" timeDomain status)
    if(NOT _jerr STREQUAL "NOTFOUND")
      set(_got_status "no time domain")
      set(_got_range "")
    else()
      string(JSON _got_range GET "${_json}" timeDomain range)
      string(JSON _got_type TYPE "${_json}" timeDomain range)
      if(_got_type STREQUAL "NULL")
        set(_got_range null)
      endif()
    endif()
    string(REGEX REPLACE "[ \n]" "" _got_range "${_got_range}")
    string(REGEX REPLACE "[ \n]" "" _want_range "${_range}")
    if(_got_status STREQUAL _status AND _got_range STREQUAL _want_range)
      message("ok   text5_timedomain_${_case}: ${_got_status} ${_got_range}")
    else()
      message("FAIL text5_timedomain_${_case}: the time domain is ${_got_status} ${_got_range}, expected ${_status} ${_want_range}")
      math(EXPR _failed "${_failed} + 1")
    endif()
  endif()
endforeach()

# ReadSVG 4 on files that refer back to a file being loaded (make_samples.cpp's
# writeSelfReferences()): librsvg before 2.62.90 loaded them until its stack overflowed, which
# aborted the host. With those versions ReadSVG gives librsvg no base file, so it loads no other
# file; later versions stop at 20 nested files. Either way the render succeeds (#431). An image of
# a PNG file (sample_png.svg) is drawn from librsvg 2.62.90 on, and not drawn before (alpha 0).
foreach(_f bad_selfref.svg bad_cycle_a.svg bad_use_ext.svg bad_fill_ext.svg bad_xss.svg bad_gzip.svgz)
  string(MAKE_C_IDENTIFIER "readsvg4_${_f}" _name)
  render(${_name} net.fxarena.openfx.ReadSVG 4 general -s "filename=${SAMPLES}/${_f}")
  if(NOT _w STREQUAL "")
    message("ok   ${_name}: rendered")
  endif()
endforeach()
render(readsvg4_sample_png_svg net.fxarena.openfx.ReadSVG 4 general -s "filename=${SAMPLES}/sample_png.svg")
if(NOT _w STREQUAL "" AND SVG_VERSION)
  mean_of(3 _alpha_mean) # sample_png.svg draws nothing but the image
  if(NOT SVG_VERSION VERSION_LESS 2.62.90)
    if(_alpha_mean GREATER 0)
      message("ok   readsvg4_sample_png_svg: the PNG image is drawn (alpha mean ${_alpha_mean})")
    else()
      message("FAIL readsvg4_sample_png_svg: nothing drawn, expected the image of sample.png")
      math(EXPR _failed "${_failed} + 1")
    endif()
  elseif(_alpha_mean EQUAL 0)
    message("ok   readsvg4_sample_png_svg: the PNG image is not drawn with librsvg ${SVG_VERSION}")
  else()
    message("FAIL readsvg4_sample_png_svg: alpha mean ${_alpha_mean}, expected 0: librsvg ${SVG_VERSION} must load no other file")
    math(EXPR _failed "${_failed} + 1")
  endif()
endif()
