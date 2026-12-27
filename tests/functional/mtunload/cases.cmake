# The cases of render_Arena_mt_unload (tests/common/mt_unload.cmake, which defines check() and
# _min, the minimum number of threads after the render): the plug-ins that start threads (OpenMP
# in ImageMagick, glib's pools) must survive the unload of their binary after a multi-threaded
# render, the openfx-gmic crash that PR #114 describes; and they are the only renders of the
# plug-ins' OFX::MultiThread code on several threads (#114, #261).
# check(<identifier> <major> <context> [name=value...]); @SAMPLES@ in a value is SAMPLES
# the Magick plug-ins with OpenMP. One with its own render() (Charcoal) and one with
# MagickPluginHelper (Swirl) render an image big enough for ImageMagick to run their loops on the
# whole OpenMP team (_magick_size, mt_unload.cmake, #360), so that THREADS threads must be left
# after the render: all the Magick plug-ins of Arena.ofx share one ImageMagick and one OpenMP
# runtime, whose unload these two test with the whole team spinning. The others render the
# default size, a fraction of the time, and test their own unload after a render. On Windows a
# process has 5 or more threads after a render that starts no OpenMP thread, so this check tests
# the team only on Linux and macOS; magick_threads.cmake's check, which counts the threads the
# render adds, tests it on Windows too.
if(MAGICK_OPENMP)
  set(_min ${THREADS})
  set(_opts --size ${_magick_size})
else()
  message("note: ImageMagick has no OpenMP: the Magick plug-ins start no OpenMP thread, so their thread check is skipped (only the unload is tested)")
endif()
check(net.fxarena.openfx.Charcoal 3 filter)
check(net.fxarena.openfx.Swirl 3 filter)
set(_min 1)
set(_opts "")
if(NOT LEGACYIM)
  check(net.fxarena.openfx.Sketch 3 filter)
endif()
check(net.fxarena.openfx.Morphology 2 filter)
check(net.fxarena.openfx.Implode 3 filter)
check(net.fxarena.openfx.Arc 5 filter)
check(net.fxarena.openfx.Polar 5 filter)
# infinite RoD with the default size: give them a size (as tests/functional/hostdemo/arena.txt). They leave
# no pool thread behind (1 thread after the render on macOS), so no thread check
check(net.fxarena.openfx.Texture 3 general width=320 height=240)
check(net.fxarena.openfx.Text 5 general width=320 height=240)
# TextOFX (pango, cairo, fontconfig), and the readers that use glib-based libraries or
# ImageMagick
# Text keeps libpangoft2 loaded after the unload, because pango's fontconfig thread of a released
# fontmap may still run its code (keepPangoFt2Loaded(), RichText.cpp)
set(_opts --expect-loaded libpangoft2)
check(net.fxarena.openfx.Text 7 general)
set(_opts "")
check(net.fxarena.openfx.ReadSVG 4 general filename=@SAMPLES@/sample.svg)
if(READPDF)
  check(fr.inria.openfx.ReadPDF 1 general filename=@SAMPLES@/sample.pdf)
endif()
check(net.fxarena.openfx.ReadPSD 2 general filename=@SAMPLES@/sample.psd)
