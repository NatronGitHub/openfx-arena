# Render a few plug-ins with several threads, then unload the binary before exit, with mt_unload
# (mt_unload.cpp): each run must succeed, really unload the binary (#284), and exit with status 0,
# without crashing, even at exit (PR #114; the cases are in tests/functional/mtunload).
#
#   cmake -DMT_UNLOAD=<mt_unload> -DPLUGIN_PATH=<dir with Arena.ofx.bundle> -DSAMPLES=<dir>
#         -DOCIO=<config.ocio> -DWORK=<dir> [-DCACHE=<dir>] [-DTHREADS=4] [-DREPEAT=1] [-DREADPDF=ON] [-DLEGACYIM=OFF]
#         [-DMAGICK_OPENMP=ON] [-DCASES=<files>] -P mt_unload.cmake
#
# openfx-gmic crashed after a successful render when the host unloaded its binary: worker threads
# of a runtime that it links were still running, or were torn down by a static destructor of the
# unloaded binary. The plug-ins below start such threads: the Magick ones run ImageMagick on
# MAGICK_THREAD_LIMIT=THREADS OpenMP threads (without it, Arena gives ImageMagick one thread), the
# Text, SVG and PDF ones use pango, cairo, librsvg, poppler and glib. Each one gets its own process,
# in hostDemo's default load mode (the binary is unloaded after the scan, loaded again for the
# render, and unloaded before exit). OMP_NUM_THREADS is THREADS, so that the OpenMP runtime has
# that many threads even on a machine with fewer CPUs. SAMPLES has the files of make_samples.cpp.
# READPDF=OFF: the bundle has no ReadPDF (OFX_LICENSE=COMMERCIAL).
# LEGACYIM=ON: the bundle has no Sketch (CMake's LEGACYIM).
# MAGICK_OPENMP=OFF: ImageMagick has no OpenMP (e.g. MacPorts' default variant), so the Magick
# plug-ins start no thread: the unload is still tested, but not the thread checks.
cmake_minimum_required(VERSION 3.21...3.31) # as CMakeLists.txt
foreach(_v MT_UNLOAD PLUGIN_PATH SAMPLES OCIO WORK)
  if(NOT DEFINED ${_v})
    message(FATAL_ERROR "mt_unload.cmake: ${_v} is not set")
  endif()
  get_filename_component(${_v} "${${_v}}" ABSOLUTE)
endforeach()
if(NOT DEFINED CACHE)
  # not set(CACHE ...), which is set()'s cache-entry signature and fails without a type
  string(CONCAT CACHE "${WORK}-cache")
endif()
get_filename_component(CACHE "${CACHE}" ABSOLUTE)
if(NOT DEFINED THREADS)
  set(THREADS 4)
endif()
if(NOT DEFINED REPEAT)
  set(REPEAT 1)
endif()
if(NOT DEFINED READPDF)
  set(READPDF ON)
endif()
if(NOT DEFINED LEGACYIM)
  set(LEGACYIM OFF)
endif()
if(NOT DEFINED MAGICK_OPENMP)
  set(MAGICK_OPENMP ON)
endif()
# the image size of the Magick thread checks (mt_unload --size, canonical; 480x8192 pixels with
# hostDemo's PAR; #360): ImageMagick runs a loop on the whole OpenMP team only if the image is big enough
# (GetMagickNumberThreads() in MagickCore/thread-private.h, for the loops of factor 1 that each
# of these plug-ins runs). ImageMagick 7 before 7.1.2-32 counts the rows: one thread up to
# 64<<factor rows, all of them from 64<<factor<<6, i.e. 8192 rows; 7.1.2-32 and later count the
# pixels: a thread per 262144*factor pixels, i.e. the team of 4 threads from 786433 pixels
# (here 3932160, 15 threads before the cap at the team, so that a factor-2 loop gets 4 too). A
# PAL SD image gets 1 thread from 7.1.2-18 and 2 from 7.1.2-36. ImageMagick 6 runs a thread per
# 64 rows.
set(_magick_size 512x8192)

include("${CMAKE_CURRENT_LIST_DIR}/testenv.cmake") # native(), test_env(), check_error_logs()

test_env("${WORK}" "${PLUGIN_PATH}" "${OCIO}")
# fontconfig's cache is kept between runs (as hostdemo.cmake)
test_cache("${CACHE}")
# hostDemo's default load mode, whatever the caller's environment says
unset(ENV{OFX_HOSTDEMO_KEEP_LOADED})
set(ENV{OMP_NUM_THREADS} "${THREADS}")
# ImageMagick's thread limit: Arena sets it to 1 unless this is set
set(ENV{MAGICK_THREAD_LIMIT} "${THREADS}")
# keep the idle OpenMP pool threads spinning inside the runtime after the render, instead of
# blocking in a kernel wait after a short spin (libgomp's default spin count, libomp's 200 ms
# KMP_BLOCKTIME): a blocked thread is killed at exit without running any more code, so the test
# would pass even if the runtime were unmapped under it. A spinning thread crashes, during
# mt_unload's wait, every time the unload takes its runtime with it.
set(ENV{OMP_WAIT_POLICY} ACTIVE)
set(ENV{GOMP_SPINCOUNT} INFINITY) # libgomp (Linux, MinGW)
set(ENV{KMP_BLOCKTIME} infinite)  # libomp (macOS)

set(_ok 0)
set(_failed "")
set(_n_run 0)
# the minimum number of threads in the process after the render (mt_unload --min-threads): the
# whole OpenMP team for the plug-ins that leave its pool threads behind (THREADS in
# functional/mtunload/cases.cmake, 4 in magick_threads.cmake), so that the test fails instead of
# silently testing nothing if ImageMagick has no OpenMP, runs on fewer threads, or a parameter
# stops enabling it
set(_min 1)
# more mt_unload options for the next check() calls (e.g. --interactive)
set(_opts "")
# check(<identifier> <major> <context> [name=value...]); @SAMPLES@ in a value is SAMPLES
macro(check _id _major _ctx)
  native(_ns "${SAMPLES}")
  set(_args "")
  foreach(_a ${ARGN})
    string(REPLACE "@SAMPLES@" "${_ns}" _a "${_a}")
    list(APPEND _args "${_a}")
  endforeach()
  foreach(_i RANGE 1 ${REPEAT})
    # each run its own debug log, so that an ERROR line points at the run that wrote it
    math(EXPR _n_run "${_n_run} + 1")
    native(_nlog "${WORK}/run${_n_run}.ofxTestLog.txt")
    set(ENV{OFX_PLUGIN_LOGFILE} "${_nlog}")
    execute_process(
      COMMAND "${MT_UNLOAD}" --threads ${THREADS} --min-threads ${_min} ${_opts} ${_id} ${_major} ${_ctx} ${_args}
      WORKING_DIRECTORY "${WORK}"
      RESULT_VARIABLE _r OUTPUT_VARIABLE _log ERROR_VARIABLE _log
      TIMEOUT 300)
    if("${_r}" STREQUAL "0")
      # mt_unload's report: the threads, and the images still loaded after the unload
      string(STRIP "${_log}" _log)
      message("ok   ${_log}")
      math(EXPR _ok "${_ok} + 1")
    else()
      # a crash gives a signal name ("Segmentation fault"), or an NTSTATUS on Windows
      message("FAIL ${_id} v${_major} ${_opts}: ${_r}\n${_log}")
      list(APPEND _failed "${_id}v${_major}${_opts}")
    endif()
  endforeach()
endmacro()

# the cases: check() calls, from the case list(s) in CASES (by default functional/)
if(NOT DEFINED CASES)
  set(CASES "${CMAKE_CURRENT_LIST_DIR}/../functional/mtunload/cases.cmake;${CMAKE_CURRENT_LIST_DIR}/../functional/mtunload/magick_threads.cmake")
endif()
foreach(_c IN LISTS CASES)
  get_filename_component(_c "${_c}" ABSOLUTE)
  include("${_c}")
endforeach()

# the ERROR lines of a debug build's property validation
check_error_logs("${WORK}" _bad)
list(APPEND _failed ${_bad})
list(LENGTH _failed _nf)
message("${_ok} multi-threaded renders (${THREADS} threads) followed by an unload: ${_nf} failed")
if(_failed)
  message(FATAL_ERROR "mt_unload test failed: ${_failed}")
endif()
