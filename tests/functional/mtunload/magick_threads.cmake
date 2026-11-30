# The MagickThreads guard (Magick/MagickCommon.h; #265, #266, #285), in render_Arena_mt_unload
# (tests/common/mt_unload.cmake, which defines check(), _min and _opts): without MAGICK_THREAD_LIMIT,
# ImageMagick runs on one thread in a sequential render (playback, Write nodes, NatronRenderer), so
# that written frames are the same on every machine, and on several in an interactive,
# non-sequential render (the viewer while the user edits), so that the viewer isn't slow.
# mt_unload --interactive renders sequentially, then interactively, and fails unless only the
# interactive render started ImageMagick's OpenMP threads. That MAGICK_THREAD_LIMIT overrides the
# guard is checked by cases.cmake: its renders are sequential, and leave OpenMP threads behind.
# check(<identifier> <major> <context> [name=value...])
if(MAGICK_OPENMP)
  unset(ENV{MAGICK_THREAD_LIMIT}) # it bypasses the guard
  set(_opts --interactive)
  check(net.fxarena.openfx.Charcoal 3 filter) # its own render()
  check(net.fxarena.openfx.Swirl 3 filter) # MagickPluginHelper
  set(_opts "")
  set(ENV{MAGICK_THREAD_LIMIT} "${THREADS}")
else()
  message("note: ImageMagick has no OpenMP, so it runs on one thread whatever the render: the MagickThreads check is skipped")
endif()
