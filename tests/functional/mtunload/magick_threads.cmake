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
  # 8 threads (the host's CPU count and OpenMP's), so that the OpenMP threads that the interactive
  # render adds (7 where ImageMagick uses the whole team, as on Linux CI, which leaves 4 threads
  # with 4) are clearly more than the threads that come and go on Windows (about 4 between runs in
  # CI). MacPorts' ImageMagick runs these loops on 2 threads at most, so it adds 1 on macOS.
  set(_threads ${THREADS})
  set(THREADS 8)
  set(ENV{OMP_NUM_THREADS} 8)
  set(_opts --interactive)
  check(net.fxarena.openfx.Charcoal 3 filter) # its own render()
  check(net.fxarena.openfx.Swirl 3 filter) # MagickPluginHelper
  set(_opts "")
  set(THREADS ${_threads})
  set(ENV{OMP_NUM_THREADS} "${THREADS}")
  set(ENV{MAGICK_THREAD_LIMIT} "${THREADS}")
else()
  message("note: ImageMagick has no OpenMP, so it runs on one thread whatever the render: the MagickThreads check is skipped")
endif()
