# The MagickThreads guard (Magick/MagickCommon.h; #265, #266, #285), in render_Arena_mt_unload
# (tests/common/mt_unload.cmake, which defines check(), _min and _opts): without MAGICK_THREAD_LIMIT,
# ImageMagick runs on one thread in a sequential render (playback, Write nodes, NatronRenderer), so
# that written frames are the same on every machine, and on several in an interactive,
# non-sequential render (the viewer while the user edits), so that the viewer isn't slow.
# mt_unload --interactive renders sequentially, then interactively, and fails unless only the
# interactive render started ImageMagick's OpenMP threads. That MAGICK_THREAD_LIMIT overrides the
# guard is checked by cases.cmake: its renders are sequential, and leave OpenMP threads behind.
# The renders are on an image big enough for ImageMagick to use the whole OpenMP team
# (_magick_size, mt_unload.cmake), so that the interactive render adds 7 threads: with PAL SD
# images it added 1 (ImageMagick 7.1.2-32 and later run them on 2 threads), within the noise of
# the process's thread count on Windows, and the check was Linux only (#299).
# check(<identifier> <major> <context> [name=value...])
if(NOT MAGICK_OPENMP)
  message("note: ImageMagick has no OpenMP, so it runs on one thread whatever the render: the MagickThreads check is skipped")
else()
  unset(ENV{MAGICK_THREAD_LIMIT}) # it bypasses the guard
  # 8 threads (the host's CPU count and OpenMP's), so that the 7 OpenMP threads that the
  # interactive render adds are clearly more than the threads that come and go, and at least 8
  # threads must be left after it
  set(_threads ${THREADS})
  set(THREADS 8)
  set(ENV{OMP_NUM_THREADS} 8)
  set(_min 8)
  set(_opts --interactive --size ${_magick_size})
  # the idle pool threads wait in the kernel (mt_unload.cmake keeps them spinning for the unload
  # checks of cases.cmake): this check counts them, and they exist whether they spin or sleep. 8
  # spinning libomp threads on the 3 cores of a macOS arm64 runner made these two renders take
  # 4.5 minutes, 20 times as long as on Linux
  set(ENV{OMP_WAIT_POLICY} PASSIVE)
  set(ENV{GOMP_SPINCOUNT} 0)
  set(ENV{KMP_BLOCKTIME} 0)
  check(net.fxarena.openfx.Charcoal 3 filter) # its own render()
  check(net.fxarena.openfx.Swirl 3 filter) # MagickPluginHelper
  set(ENV{OMP_WAIT_POLICY} ACTIVE)
  set(ENV{GOMP_SPINCOUNT} INFINITY)
  set(ENV{KMP_BLOCKTIME} infinite)
  set(_opts "")
  set(_min 1)
  set(THREADS ${_threads})
  set(ENV{OMP_NUM_THREADS} "${THREADS}")
  set(ENV{MAGICK_THREAD_LIMIT} "${THREADS}")
endif()
