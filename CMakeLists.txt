# ***** BEGIN LICENSE BLOCK *****
# Taken from openfx-misc and modified for openfx-arena
# Copyright (C) 2013-2018 INRIA
#
# openfx-misc is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# openfx-misc is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

########################################################################
# Project setup
########################################################################
# CMake 3.21: openfx's cmake/OpenFX.cmake needs it (NatronGitHub/openfx#196). The policies up to
# CMake 3.31 are NEW when this CMake knows them (later ones stay OLD until the upper bound is
# raised after testing a newer CMake).
CMAKE_MINIMUM_REQUIRED(VERSION 3.21...3.31)
# macOS: the bundles target macOS 14.0 (VFX Reference Platform CY2027), as Natron's macOS
# plug-ins; without it, clang targets the SDK's macOS. CMake reads the deployment target at the
# first project(), so it is set here, unless CMAKE_OSX_DEPLOYMENT_TARGET, the
# MACOSX_DEPLOYMENT_TARGET environment variable or a toolchain file says otherwise. Not for cross
# builds to other Apple systems (e.g. CMAKE_SYSTEM_NAME=iOS). openfx's own default (openfx#160)
# only applies when openfx is the top-level project.
if(CMAKE_HOST_APPLE AND NOT CMAKE_TOOLCHAIN_FILE AND (NOT CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin") AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND "$ENV{MACOSX_DEPLOYMENT_TARGET}" STREQUAL "")
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "Minimum macOS version")
endif()
PROJECT(Arena CXX)
# No C++20 modules here: with CMP0155 (NEW since the 3.28 policies), Ninja would scan the
# C++20 sources (e.g. ReadPDF) for module dependencies with GCC 14+; keep the 3.16 behaviour.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}")
  message(FATAL_ERROR "Prevented in-tree built. This is bad practice.")
endif()

# Release by default with single-config generators: CMake's empty build type has
# no optimization (and, like the Debug build, no NDEBUG)
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  message(STATUS "CMAKE_BUILD_TYPE not set: using Release")
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Debug, Release, RelWithDebInfo, MinSizeRel)" FORCE)
endif()

option(OLD_POPPLER "Support poppler-lib < 0.83" OFF)
# AUTO: AudioCurve if pkg-config finds sox
set(AUDIO "AUTO" CACHE STRING "Build AudioCurve (sox): AUTO (if pkg-config finds sox), ON or OFF")
set_property(CACHE AUDIO PROPERTY STRINGS AUTO ON OFF)
option(RICHTEXT "Enable RichText OFX" OFF)
# MinGW bundles for hosts other than Natron, which doesn't ship the MinGW DLLs
option(MINGW_STATIC "MinGW: link the bundles statically (-static)" OFF)
# Not in the Arena bundle: their own bundles
option(HALDCLUT "Also build HaldCLUT.ofx.bundle (requires curl)" OFF)
option(OCL "Also build OCL.ofx.bundle, the OpenCL plug-ins" OFF)
option(BUNDLE_FONTS_CONF "Bundle fonts.conf" OFF)
set(MAGICK_PKG_CONFIG "Magick++" CACHE STRING "ImageMagick pkg-config name")
# ImageMagick variants
option(LEGACYIM "Old ImageMagick: leave out Sketch, Polaroid and Edges" OFF)
set(IM "" CACHE STRING "ImageMagick version: 68 (6.8: no Magick seed), 7 (MinGW: also link oleaut32), or empty")
set_property(CACHE IM PROPERTY STRINGS "" 68 7)
# COMMERCIAL (Natron's NATRON_LICENSE): leave out the plug-ins that
# link GPL-only libraries, i.e. ReadPDF (poppler)
set(OFX_LICENSE "GPL" CACHE STRING "GPL, or COMMERCIAL to leave out ReadPDF (poppler is GPL)")
set_property(CACHE OFX_LICENSE PROPERTY STRINGS GPL COMMERCIAL)
if(NOT OFX_LICENSE MATCHES "^(GPL|COMMERCIAL)$")
  message(FATAL_ERROR "OFX_LICENSE must be GPL or COMMERCIAL, not \"${OFX_LICENSE}\"")
endif()

option(BUILD_TESTING "Build the ctest tests of tests/ (bundle loads, hostDemo renders, readers, unloads)" OFF)
# CI: a runner whose packages lost python3, NumPy or magick would otherwise drop the ReadPSD layer
# test without a failure
option(ARENA_REQUIRE_READPSD_LAYERS "BUILD_TESTING: fail the configure if the ReadPSD layer test (readpsd_layers) is not registered" OFF)
option(ARENA_ALLOW_NON_HDRI "Build with an ImageMagick without HDRI: a warning instead of an error (some effects render wrongly)" OFF)

# Check that submodule have been initialized and updated
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/OpenFX/include" OR NOT EXISTS "${PROJECT_SOURCE_DIR}/SupportExt/cmake/SupportExt.cmake"
   OR NOT EXISTS "${PROJECT_SOURCE_DIR}/OpenFX-IO/IOSupport/cmake/IOSupport.cmake")
  message(FATAL_ERROR
    "\n submodule(s) are missing, please update your repository:\n"
    "  > git submodule update --init --recursive\n")
endif()

# OpenGL: libGL on Linux (-lGL), not GLVND's libOpenGL
if(NOT DEFINED OpenGL_GL_PREFERENCE)
  set(OpenGL_GL_PREFERENCE LEGACY)
endif()

# supportext_add_sources(), from Arena's own SupportExt. Included first, before anything
# that could include OpenFX-IO's copy (OpenFX-IO/SupportExt, e.g. through IOSupport's
# CMake): the first SupportExt.cmake included is the one every call uses, and the
# SupportExt submodule is the one Arena pins.
include(SupportExt/cmake/SupportExt.cmake)
# ioSupport_add_sources(), from OpenFX-IO's IOSupport; after SupportExt.cmake, which it uses,
# so that its supportext_add_sources() calls use Arena's SupportExt
include(OpenFX-IO/IOSupport/cmake/IOSupport.cmake)

# openfx::Api and openfx::Support (with the OFX_EXTENSIONS_* and OFX_SUPPORTS_OPENGLRENDER
# definitions), and cmake/OpenFX.cmake: add_ofx_plugin(),
# ofx_plugin_resources(), ofx_target_openmp(), ofx_deploy_bundle(), ARCHDIR, and the
# OFX_CXX_STANDARD, OFX_USE_OPENMP, OFX_DEPLOY_BUNDLES and PLUGIN_INSTALLDIR (default
# OFX/Plugins, relative to CMAKE_INSTALL_PREFIX) cache variables. EXCLUDE_FROM_ALL: build
# only what Arena links. With BUILD_TESTING, also openfx's hostDemo, for the render test
# (tests/common/hostdemo.cmake); normal builds don't build it.
if(BUILD_TESTING)
  set(BUILD_EXAMPLE_HOSTS ON)
endif()
# SupportExt's OFX 1.5 DrawSuite overlay backend (SupportExt/ofxsOverlayDraw.h). It must have
# the same value in every translation unit (ODR: it changes class layouts and inline functions;
# MSVC checks it with #pragma detect_mismatch), so it is set for the whole tree, before
# add_subdirectory(OpenFX).
add_compile_definitions(OFXS_HAVE_DRAWSUITE=1)
# MinGW: ImageMagick's magick-config.h (from Magick++.h) defines _FILE_OFFSET_BITS 64, but
# <sys/types.h> may already have fixed off_t at 32 bits before it, and <sys/stat.h> then pairs a
# 48-byte struct stat with stat() = stat64(), which writes 56 bytes into it. Set it in every
# translation unit, before any header.
if(MINGW)
  add_compile_definitions(_FILE_OFFSET_BITS=64)
endif()
# x86-64: Natron 2.6 and its plug-ins require an x86-64 processor with SSE4.2 (x86-64-v2), on
# Linux, Windows and Intel macOS. openfx's OFX_X86_64_V2 (OpenFX/cmake/OpenFX.cmake, OFF there) adds
# -march=x86-64-v2 to openfx's targets and to the plug-ins: ON by default for Arena, declared
# before add_subdirectory(OpenFX) so that openfx's option() keeps it (-DOFX_X86_64_V2=OFF: the
# compiler's default). Arm64 and 32-bit builds, and a -march already in the C/C++ flags, are kept.
option(OFX_X86_64_V2 "x86-64: compile the plug-ins and openfx's targets for x86-64-v2 (SSE4.2)" ON)
add_subdirectory(OpenFX EXCLUDE_FROM_ALL)



# Libraries, found by pkg-config. Link with "pkg-config --static --libs": e.g. MacPorts'
# ImageMagick +natron (Natron's SDK) is a static library, which needs the libraries of its
# delegates.
find_package(PkgConfig REQUIRED)
set(ARENA_LIBRARIES "")
macro(arena_pkg_check_modules _prefix)
  pkg_check_modules(${_prefix} REQUIRED IMPORTED_TARGET ${ARGN})
  set(_libs "")
  set(_framework FALSE)
  foreach(_f ${${_prefix}_STATIC_LDFLAGS})
    if(_framework)
      list(APPEND _libs "-Wl,-framework,${_f}") # one item: CMake would split "-framework X"
      set(_framework FALSE)
    elseif(_f STREQUAL "-framework")
      set(_framework TRUE)
    elseif(_f STREQUAL "-Wl,-z,nodelete" OR _f STREQUAL "-Wl,--export-dynamic")
      # linker options for the libraries that ask for them, not for a plug-in: sysprof-capture-4.pc
      # (sysprof 50, Ubuntu 26.04; not 46, Ubuntu 24.04), which glib-2.0.pc requires privately, has
      # -Wl,-z,nodelete, which made Arena.ofx impossible to unload (render_Arena_mt_unload);
      # gmodule-2.0.pc (through librsvg) has -Wl,--export-dynamic
    else()
      list(APPEND _libs "${_f}")
    endif()
  endforeach()
  set_target_properties(PkgConfig::${_prefix} PROPERTIES INTERFACE_LINK_LIBRARIES "${_libs}" INTERFACE_LINK_OPTIONS "")
  list(APPEND ARENA_LIBRARIES PkgConfig::${_prefix})
endmacro()
arena_pkg_check_modules(MAGICK ${MAGICK_PKG_CONFIG})
arena_pkg_check_modules(LCMS2 lcms2)
arena_pkg_check_modules(FONTCONFIG fontconfig)
# pango 1.42: pango_font_description_set_variations() (Text); pango 1.44: pango_font_get_hb_font()
# (Text); pangoft2: pango_fc_font_map_set_config() (Text, pangofc-fontmap.h); HarfBuzz 2.2:
# hb_ot_var_get_axis_infos() (Text's Font axes)
arena_pkg_check_modules(PANGO "pango>=1.44" pangocairo pangoft2 "harfbuzz>=2.2")
arena_pkg_check_modules(XML libxml-2.0)
arena_pkg_check_modules(ZIP libzip)
arena_pkg_check_modules(SVG librsvg-2.0)
arena_pkg_check_modules(GLIB glib-2.0)
arena_pkg_check_modules(CAIRO cairo)
if(OFX_LICENSE STREQUAL "GPL")
  pkg_check_modules(POPPLER_PROBE QUIET poppler-glib)
  if(NOT POPPLER_PROBE_FOUND)
    message(FATAL_ERROR "poppler-glib not found (needed by ReadPDF): install poppler-glib or use -DOFX_LICENSE=COMMERCIAL")
  endif()
  # gio-2.0: ReadPDF makes the file URI with GIO (poppler-glib requires it only privately)
  arena_pkg_check_modules(POPPLER poppler-glib gio-2.0)
endif()
arena_pkg_check_modules(REVENGE librevenge-0.0 librevenge-generators-0.0 librevenge-stream-0.0)
arena_pkg_check_modules(CDR libcdr-0.1)
string(TOUPPER "${AUDIO}" _audio)
if(NOT _audio MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "AUDIO must be AUTO, ON or OFF, not \"${AUDIO}\"")
endif()
if(_audio STREQUAL "AUTO")
  pkg_check_modules(SOX_PROBE QUIET sox)
  if(SOX_PROBE_FOUND)
    set(BUILD_AUDIO ON)
  else()
    set(BUILD_AUDIO OFF)
  endif()
elseif(_audio STREQUAL "ON")
  set(BUILD_AUDIO ON)
else()
  set(BUILD_AUDIO OFF)
endif()
message(STATUS "AudioCurve (AUDIO=${AUDIO}): ${BUILD_AUDIO}")
if(BUILD_AUDIO)
  arena_pkg_check_modules(SOX sox)
endif()
if(HALDCLUT)
  # HaldCLUT uses libCurl to download ~100MiB of CLUT profiles
  arena_pkg_check_modules(CURL libcurl)
  list(REMOVE_ITEM ARENA_LIBRARIES PkgConfig::CURL) # HaldCLUT's own bundle
endif()

# OpenColorIO 2.5 or later (OpenFX-IO's GenericOCIO.h), for GenericReader's colorspace parameters (with the
# shared link line)
pkg_check_modules(OCIO REQUIRED IMPORTED_TARGET OpenColorIO>=2.5)
list(APPEND ARENA_LIBRARIES PkgConfig::OCIO)

# ImageMagick's .pc passes on the -fopenmp it was built with, which Apple clang
# rejects: drop it, and let ofx_target_openmp() add OpenMP (OFX_USE_OPENMP). Keep
# its OpenMP runtime (-lomp, -lgomp) in the link, which a static ImageMagick needs:
# ofx_target_openmp() puts libomp's directory on the link path (or see after
# ofx_target_openmp(Arena) below).
# ARENA_MAGICK_OPENMP: whether this ImageMagick was built with OpenMP (-fopenmp, or its
# runtime, in its .pc), for the thread check of tests/common/mt_unload.cmake (e.g. MacPorts' default
# ImageMagick variant is built with --disable-openmp, its +natron variant with OpenMP)
set(ARENA_MAGICK_OPENMP OFF)
foreach(_prop INTERFACE_COMPILE_OPTIONS INTERFACE_LINK_LIBRARIES)
  get_target_property(_flags PkgConfig::MAGICK ${_prop})
  if(_flags)
    foreach(_f IN LISTS _flags)
      if(_f STREQUAL "-fopenmp" OR _f MATCHES "(^-l|/lib)(gomp|omp|iomp5)([.-]|$)")
        set(ARENA_MAGICK_OPENMP ON)
      endif()
    endforeach()
    list(REMOVE_ITEM _flags -fopenmp)
    set_property(TARGET PkgConfig::MAGICK PROPERTY ${_prop} "${_flags}")
  endif()
endforeach()
message(STATUS "ImageMagick with OpenMP: ${ARENA_MAGICK_OPENMP}")
# HDRI is required (README.md): the plug-ins pass floating-point pixels to ImageMagick, and
# without HDRI it clamps every value, the results of its operations included, to the quantum
# range. ImageMagick 6 and 7 define MAGICKCORE_HDRI_SUPPORT when HDRI is on.
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_LIBRARIES PkgConfig::MAGICK)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
# checked again at each configure: MAGICK_PKG_CONFIG may change. A Magick++.h that doesn't compile
# stops the configure; ARENA_ALLOW_NON_HDRI only turns the missing HDRI into a warning (#372).
unset(ARENA_MAGICK_COMPILES CACHE)
unset(ARENA_MAGICK_HDRI CACHE)
check_cxx_source_compiles("
#include <Magick++.h>
int main() { return 0; }" ARENA_MAGICK_COMPILES)
if(ARENA_MAGICK_COMPILES)
  check_cxx_source_compiles("
#include <Magick++.h>
#if !defined(MAGICKCORE_HDRI_SUPPORT)
#error ImageMagick without HDRI
#endif
int main() { return 0; }" ARENA_MAGICK_HDRI)
endif()
unset(CMAKE_REQUIRED_LIBRARIES)
unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
if(NOT ARENA_MAGICK_COMPILES)
  message(FATAL_ERROR "Magick++.h of ${MAGICK_PKG_CONFIG} ${MAGICK_VERSION} doesn't compile "
    "(see CMakeConfigureLog.yaml). Pick another ImageMagick with -DMAGICK_PKG_CONFIG, or with "
    "PKG_CONFIG_PATH in a new build directory.")
elseif(NOT ARENA_MAGICK_HDRI)
  if(ARENA_ALLOW_NON_HDRI)
    set(_level WARNING)
    set(_what "Some effects will render wrongly (Sketch, and every result above 1 is clamped).")
  else()
    set(_level FATAL_ERROR)
    set(_what "Configure with -DARENA_ALLOW_NON_HDRI=ON to build anyway, with some effects rendering wrongly.")
  endif()
  message(${_level} "${MAGICK_PKG_CONFIG} ${MAGICK_VERSION} is not an HDRI build of ImageMagick, "
    "which the plug-ins require (README.md). Pick another ImageMagick with -DMAGICK_PKG_CONFIG "
    "(e.g. Magick++-7.Q16HDRI), or with PKG_CONFIG_PATH in a new build directory. ${_what}")
  unset(_level)
  unset(_what)
endif()
# ARENA_MAGICK_VERSION: ImageMagick 7's version with its patch level (MagickCore/version.h, e.g.
# 7.1.2-18; pkg-config says only 7.1.2), empty if not found, for the tests that check what some
# ImageMagick releases do differently (tests/regression/hostdemo/checks.cmake)
set(ARENA_MAGICK_VERSION "")
find_file(_magick_version_h MagickCore/version.h PATHS ${MAGICK_INCLUDE_DIRS} NO_DEFAULT_PATH NO_CACHE)
if(_magick_version_h)
  file(STRINGS "${_magick_version_h}" _v REGEX "^#define MagickLib(VersionText|Addendum) ")
  if(_v MATCHES "VersionText +\"([0-9.]+)\".*Addendum +\"(-[0-9]+)\"")
    set(ARENA_MAGICK_VERSION "${CMAKE_MATCH_1}${CMAKE_MATCH_2}")
  endif()
endif()
message(STATUS "ImageMagick version: ${ARENA_MAGICK_VERSION}")
if(MINGW)
  # the libraries a static ImageMagick needs
  set_property(TARGET PkgConfig::MAGICK APPEND PROPERTY INTERFACE_LINK_LIBRARIES gdi32 freetype expat z ws2_32)
  # a static ImageMagick built --without-modules has coders/url.c in libMagickCore, which calls
  # URLDownloadToFileA, but MagickCore.pc doesn't list urlmon (NatronGitHub/Natron#1863)
  set_property(TARGET PkgConfig::MAGICK APPEND PROPERTY INTERFACE_LINK_LIBRARIES urlmon)
  if(IM STREQUAL "7")
    set_property(TARGET PkgConfig::MAGICK APPEND PROPERTY INTERFACE_LINK_LIBRARIES oleaut32)
  endif()
endif()
if(NOT DEFINED OFX_LIBOMP_ROOT)
  set(OFX_LIBOMP_ROOT "${MAGICK_PREFIX}") # ofx_target_openmp(): libomp next to ImageMagick, else MacPorts
endif()

# The plug-ins and resources of the Arena bundle, in the order of the plug-ins in the bundle
# (except ReadPDF, built separately, see below)
set(SOURCES
    lodepng/lodepng.cpp
    Text/RichText.cpp
    Text/TextOFX.cpp
    Extra/ReadCDR.cpp
    Extra/ReadSVG.cpp
    Extra/ReadKrita.cpp
    Extra/OpenRaster.cpp)
set(RESOURCES
    Text/net.fxarena.openfx.Text.png
    Text/net.fxarena.openfx.Text.svg
    Extra/fr.inria.openfx.ReadCDR.png
    Extra/fr.inria.openfx.ReadCDR.svg
    Extra/net.fxarena.openfx.ReadSVG.png
    Extra/net.fxarena.openfx.ReadSVG.svg
    Extra/fr.inria.openfx.ReadKrita.png
    Extra/fr.inria.openfx.ReadKrita.svg
    Extra/fr.inria.openfx.OpenRaster.png
    Extra/fr.inria.openfx.OpenRaster.svg)
if(BUILD_AUDIO)
    list(APPEND SOURCES Audio/AudioCurve.cpp)
    list(APPEND RESOURCES Audio/net.fxarena.openfx.AudioCurve.png)
endif()
if(RICHTEXT)
    list(APPEND SOURCES Text/RichTextOFX.cpp)
    list(APPEND RESOURCES Text/net.fxarena.openfx.RichText.png Text/net.fxarena.openfx.RichText.svg)
endif()
if(OFX_LICENSE STREQUAL "GPL")
    # ReadPDF.cpp is built in the ArenaReadPDF object library (see below)
    list(APPEND RESOURCES Extra/fr.inria.openfx.ReadPDF.png Extra/fr.inria.openfx.ReadPDF.svg)
endif()
if(NOT LEGACYIM)
    list(APPEND SOURCES
        Magick/Sketch.cpp
        Magick/Polaroid.cpp
        Magick/Edges.cpp)
    list(APPEND RESOURCES
        Magick/net.fxarena.openfx.Sketch.png
        Magick/net.fxarena.openfx.Sketch.svg
        Magick/net.fxarena.openfx.Polaroid.png
        Magick/net.fxarena.openfx.Polaroid.svg
        Magick/net.fxarena.openfx.Edges.png
        Magick/net.fxarena.openfx.Edges.svg)
endif()
list(APPEND SOURCES
    Magick/Texture.cpp
    Magick/Tile.cpp
    Magick/Reflection.cpp
    Magick/Arc.cpp
    Magick/Polar.cpp
    Magick/Roll/Roll.cpp
    Magick/Wave/Wave.cpp
    Magick/Swirl/Swirl.cpp
    Magick/Implode.cpp
    Magick/Charcoal.cpp
    Magick/Oilpaint.cpp
    Magick/ReadPSD.cpp
    Magick/Modulate.cpp
    Magick/ReadMisc.cpp
    Magick/Text.cpp
    Magick/Morphology/Morphology.cpp
    Magick/MagickPlugin.cpp)
# Magick/Text.cpp has the identifier of Text/TextOFX.cpp: only TextOFX's icons are
# in the bundle
list(APPEND RESOURCES
    Magick/Extra.png
    Magick/Extra.svg
    Magick/net.fxarena.openfx.Tile.png
    Magick/net.fxarena.openfx.Tile.svg
    Magick/net.fxarena.openfx.Reflection.png
    Magick/net.fxarena.openfx.Reflection.svg
    Magick/net.fxarena.openfx.Arc.png
    Magick/net.fxarena.openfx.Arc.svg
    Magick/net.fxarena.openfx.Polar.png
    Magick/net.fxarena.openfx.Polar.svg
    Magick/Roll/net.fxarena.openfx.Roll.png
    Magick/Roll/net.fxarena.openfx.Roll.svg
    Magick/Wave/net.fxarena.openfx.Wave.png
    Magick/Wave/net.fxarena.openfx.Wave.svg
    Magick/Swirl/net.fxarena.openfx.Swirl.png
    Magick/Swirl/net.fxarena.openfx.Swirl.svg
    Magick/net.fxarena.openfx.Implode.png
    Magick/net.fxarena.openfx.Implode.svg
    Magick/net.fxarena.openfx.Charcoal.png
    Magick/net.fxarena.openfx.Charcoal.svg
    Magick/net.fxarena.openfx.Oilpaint.png
    Magick/net.fxarena.openfx.Oilpaint.svg
    Magick/net.fxarena.openfx.ReadPSD.png
    Magick/net.fxarena.openfx.ReadPSD.svg
    Magick/net.fxarena.openfx.Modulate.png
    Magick/net.fxarena.openfx.Modulate.svg
    Magick/fr.inria.openfx.ReadMisc.png
    Magick/fr.inria.openfx.ReadMisc.svg
    Magick/net.fxarena.openfx.Texture.png
    Magick/net.fxarena.openfx.Texture.svg
    Magick/Morphology/net.fxarena.openfx.Morphology.png
    Magick/Morphology/net.fxarena.openfx.Morphology.svg)

# No RPATH into OpenColorIO's libdir: a Linux bundle's RUNPATH only has
# $ORIGIN-relative entries (openfx's linuxCheckBundle.sh); the installers bundle OpenColorIO
add_ofx_plugin(Arena INFO_PLIST Bundle/Info.plist SOURCES ${SOURCES})
# OPENMP: magickInitialize() keeps the OpenMP runtime loaded after an unload (#315); PIN_LIBRARY:
# Text keeps libpangoft2 loaded after an unload (RichText.cpp's keepPangoFt2Loaded()); FILEOPEN:
# opening files at UTF-8 paths on Windows (Text, ReadCDR, ReadPSD, ReadSVG, AudioCurve, #352)
supportext_add_sources(Arena COMPONENTS TEXT TRANSFORM_INTERACT MULTIPLANE PIN_LIBRARY OPENMP FILEOPEN)
# GenericReader, with GenericOCIO and SequenceParsing. OpenColorIO is PkgConfig::OCIO, not
# OpenColorIO::OpenColorIO: the helper adds neither GenericOCIO's OpenGL code nor
# OFX_IO_USING_OCIO, which Arena sets itself (below)
ioSupport_add_sources(Arena COMPONENTS GenericReader)
target_include_directories(Arena PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Magick"
    "${CMAKE_CURRENT_SOURCE_DIR}/Extra"
    "${CMAKE_CURRENT_SOURCE_DIR}/Audio"
    "${CMAKE_CURRENT_SOURCE_DIR}/Bundle"
    "${CMAKE_CURRENT_SOURCE_DIR}/Text"
    "${CMAKE_CURRENT_SOURCE_DIR}/lodepng")
target_link_libraries(Arena PRIVATE openfx::Support ${ARENA_LIBRARIES})
ofx_target_openmp(Arena)
# On Linux, Arena keeps the OpenMP runtime loaded after it unloads (ofxsPinOpenMPRuntime()), which
# only works if Arena itself is built with OpenMP: without it, the OpenMP runtime of an ImageMagick
# built with OpenMP may unload with Arena while its worker threads still run, and a host that
# unloads Arena after a multi-threaded render may crash (#329). Natron's builds use OpenMP. Linux
# only, as the pinning of #328 (with MinGW, it would keep Arena.ofx itself loaded).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND ARENA_MAGICK_OPENMP AND NOT TARGET OpenMP::OpenMP_CXX)
  if(OFX_USE_OPENMP)
    set(_arena_openmp_fix "Install the compiler's OpenMP runtime (libgomp with gcc, libomp with clang) to avoid this.")
  else()
    set(_arena_openmp_fix "Build with OpenMP (-DOFX_USE_OPENMP=ON) to avoid this.")
  endif()
  message(WARNING "Arena is built without OpenMP but ImageMagick uses OpenMP: a host that unloads Arena.ofx after a multi-threaded render may crash. ${_arena_openmp_fix}")
  unset(_arena_openmp_fix)
endif()
# ImageMagick's -lomp needs the directory of libomp: with Apple clang, ofx_target_openmp() puts
# the libomp it links on the link path. Otherwise (OFX_USE_OPENMP=OFF, no libomp found, or
# another compiler, e.g. MacPorts clang, which links libomp by full path): next to
# ImageMagick, else MacPorts' (macOS).
if(NOT TARGET OpenMP::OpenMP_CXX OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
  if(EXISTS "${MAGICK_PREFIX}/lib/libomp")
    set(_libomp_dir "${MAGICK_PREFIX}/lib/libomp")
  elseif(APPLE AND EXISTS "/opt/local/lib/libomp")
    set(_libomp_dir "/opt/local/lib/libomp")
  endif()
  if(_libomp_dir)
    # an interface property, read at generation: also applies to the targets linked
    # with PkgConfig::MAGICK before this point
    set_property(TARGET PkgConfig::MAGICK APPEND PROPERTY INTERFACE_LINK_DIRECTORIES "${_libomp_dir}")
  endif()
endif()
target_compile_definitions(Arena PRIVATE OFX_IO_USING_OCIO)
# ARENA_MAGICK_SEED: Arena can seed ImageMagick's random numbers (OFF: NOMAGICKSEED)
set(ARENA_MAGICK_SEED ON)
if(LEGACYIM)
    target_compile_definitions(Arena PRIVATE LEGACYIM NOMAGICKSEED)
    set(ARENA_MAGICK_SEED OFF)
elseif(IM STREQUAL "68")
    target_compile_definitions(Arena PRIVATE NOMAGICKSEED)
    set(ARENA_MAGICK_SEED OFF)
endif()
if(OLD_POPPLER)
    target_compile_definitions(Arena PRIVATE LEGACY_POPPLER)
endif()

if(OFX_LICENSE STREQUAL "GPL")
    # ReadPDF.cpp includes poppler's C++ headers (GlobalParams.h), which need
    # C++17 since poppler 21.12 (#23) and C++20 (std::span) in recent versions.
    # Only that file is built with this standard, with GNU extensions (gnu++2a:
    # MinGW GCC 16 headers need them in C++20 mode), in an
    # object library that is otherwise built like the other Arena sources.
    set(POPPLER_CXX_STANDARD 20 CACHE STRING "C++ standard of ReadPDF.cpp")
    set(_std ${POPPLER_CXX_STANDARD})
    if(OFX_CXX_STANDARD GREATER _std)
        set(_std ${OFX_CXX_STANDARD})
    endif()
    add_library(ArenaReadPDF OBJECT Extra/ReadPDF.cpp)
    set_target_properties(ArenaReadPDF PROPERTIES
        CXX_STANDARD ${_std} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON
        POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    target_include_directories(ArenaReadPDF PRIVATE $<TARGET_PROPERTY:Arena,INCLUDE_DIRECTORIES>)
    target_compile_definitions(ArenaReadPDF PRIVATE $<TARGET_PROPERTY:Arena,COMPILE_DEFINITIONS>)
    target_compile_options(ArenaReadPDF PRIVATE $<TARGET_PROPERTY:Arena,COMPILE_OPTIONS>)
    target_link_libraries(ArenaReadPDF PRIVATE openfx::Support ${ARENA_LIBRARIES})
    ofx_target_openmp(ArenaReadPDF)
    target_link_libraries(Arena PRIVATE ArenaReadPDF)
endif()

ofx_plugin_resources(Arena ${RESOURCES})

# fonts.conf
if(BUNDLE_FONTS_CONF)
    include(Text/FontsConf.cmake)
    arena_bundle_fonts_conf(Arena)
endif()

ofx_deploy_bundle(Arena)

# HaldCLUT.ofx.bundle
if(HALDCLUT)
    # in a directory of its own, so that a test host loads only the bundle it tests: each
    # bundle's debug Support library would open the same log file (OFX_PLUGIN_LOGFILE)
    set(OFX_PLUGIN_BUILD_DIR "${OFX_PLUGIN_BUILD_DIR}-HaldCLUT")
    add_ofx_plugin(HaldCLUT INFO_PLIST Magick/HaldCLUT/Info.plist
        SOURCES Magick/HaldCLUT/HaldCLUT.cpp Magick/MagickPlugin.cpp)
    unset(OFX_PLUGIN_BUILD_DIR) # back to the cache variable
    supportext_add_sources(HaldCLUT COMPONENTS OPENMP) # for magickInitialize()
    target_include_directories(HaldCLUT PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Magick")
    target_link_libraries(HaldCLUT PRIVATE openfx::Support PkgConfig::MAGICK PkgConfig::CURL PkgConfig::XML)
    ofx_target_openmp(HaldCLUT)
    if(LEGACYIM)
        target_compile_definitions(HaldCLUT PRIVATE LEGACYIM NOMAGICKSEED)
    elseif(IM STREQUAL "68")
        target_compile_definitions(HaldCLUT PRIVATE NOMAGICKSEED)
    endif()
    ofx_plugin_resources(HaldCLUT
        Magick/HaldCLUT/net.fxarena.openfx.HaldCLUT.png
        Magick/HaldCLUT/net.fxarena.openfx.HaldCLUT.svg
        Magick/HaldCLUT/net.fxarena.openfx.HaldCLUT.xml
        Magick/Extra.png
        Magick/Extra.svg)
    ofx_deploy_bundle(HaldCLUT)
endif()

# OCL.ofx.bundle: the system OpenCL (on macOS, the framework), or the
# headers and libraries in OCL/OpenCL
if(OCL)
    if(NOT APPLE)
        if(NOT OpenCL_INCLUDE_DIR)
            set(OpenCL_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/OCL/OpenCL" CACHE PATH "OpenCL headers")
        endif()
        if(CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(_ocl_lib "${CMAKE_CURRENT_SOURCE_DIR}/OCL/OpenCL/lib64")
        else()
            set(_ocl_lib "${CMAKE_CURRENT_SOURCE_DIR}/OCL/OpenCL/lib32")
        endif()
        find_library(OpenCL_LIBRARY NAMES OpenCL HINTS "${_ocl_lib}")
    endif()
    find_package(OpenCL REQUIRED)
    set(_ocl_plugins Bulge Cartoon Duotone Edge Ripple Sharpen Twirl)
    set(_ocl_sources OCL/OCLPlugin.cpp OCL/ofxsTransformInteractCustom.cpp)
    set(_ocl_resources OCL/OpenCL.png)
    foreach(_p ${_ocl_plugins})
        list(APPEND _ocl_sources OCL/${_p}/${_p}.cpp)
        list(APPEND _ocl_resources
            OCL/${_p}/net.fxarena.opencl.${_p}.png
            OCL/${_p}/net.fxarena.opencl.${_p}.svg
            OCL/${_p}/net.fxarena.opencl.${_p}.cl)
    endforeach()
    # CLFilter compiles the kernel source of its param: it has an icon, but no .svg nor .cl
    list(APPEND _ocl_sources OCL/CLFilter/CLFilter.cpp)
    list(APPEND _ocl_resources OCL/CLFilter/net.fxarena.opencl.CLFilter.png)
    # in a directory of its own, as HaldCLUT
    set(OFX_PLUGIN_BUILD_DIR "${OFX_PLUGIN_BUILD_DIR}-OCL")
    add_ofx_plugin(OCL INFO_PLIST OCL/Info.plist SOURCES ${_ocl_sources})
    unset(OFX_PLUGIN_BUILD_DIR) # back to the cache variable
    # SupportExt's include directories (ofxsTransformInteractCustom.cpp uses the
    # kParamTransform3x3Invert macro of ofxsTransform3x3.h, not its code), and FILEOPEN for
    # OFX::read_file_utf8 (OCLPlugin.cpp reads the kernels)
    supportext_add_sources(OCL COMPONENTS FILEOPEN)
    target_include_directories(OCL PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/OCL")
    target_link_libraries(OCL PRIVATE openfx::Support OpenCL::OpenCL)
    # ofxsTransformInteractCustom.cpp draws with OpenGL through the V1 overlay entry (OverlayDraw)
    find_package(OpenGL REQUIRED)
    target_link_libraries(OCL PRIVATE OpenGL::GL)
    ofx_plugin_resources(OCL ${_ocl_resources})
    ofx_deploy_bundle(OCL)
endif()

foreach(_t Arena HaldCLUT OCL)
    if(TARGET ${_t})
        # warnings in Debug builds
        target_compile_options(${_t} PRIVATE "$<$<AND:$<CONFIG:Debug>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:-Wall;-Wextra>")
        if(MINGW AND MINGW_STATIC)
            target_link_options(${_t} PRIVATE -static)
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
            # FreeBSD's ports
            target_include_directories(${_t} PRIVATE /usr/local/include)
            target_link_directories(${_t} PRIVATE /usr/local/lib)
        endif()
    endif()
endforeach()

# ctest: load each bundle with the plug-in load test of the CI (OpenFX-IO's
# verify_plugin_loads, with RTLD_NOW so that a missing symbol fails), which prints
# Num_plugins (#72). Each test has the label of the directory of its cases, functional
# (a contract) or regression (a past bug): tests/functional, tests/regression
if(BUILD_TESTING)
    enable_testing()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/OpenFX/HostSupport/src/ofxhBinary.cpp" _binary)
    string(REPLACE "RTLD_LAZY" "RTLD_NOW" _binary "${_binary}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ofxhBinaryStrict.cpp" "${_binary}")
    add_executable(verify_plugin_loads
        OpenFX-IO/tests/verify_plugin_loads.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/ofxhBinaryStrict.cpp"
        OpenFX/HostSupport/src/ofxhUtilities.cpp) # (logMessage(), which ofxhBinary.cpp calls, and the Windows UTF-8 helpers)
    target_include_directories(verify_plugin_loads PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/OpenFX/HostSupport/include" "${CMAKE_CURRENT_SOURCE_DIR}/OpenFX/include")
    target_link_libraries(verify_plugin_loads PRIVATE ${CMAKE_DL_LIBS})
    # the number of plug-ins each bundle must have
    # 41 without AudioCurve (BUILD_AUDIO), ReadPDF (OFX_LICENSE=GPL) and RichText; 43 with the first
    # two (per-PR CI), 44 with RichText too (the weekly Linux build)
    set(_n_Arena 41)
    if(BUILD_AUDIO)
        math(EXPR _n_Arena "${_n_Arena} + 1")
    endif()
    if(OFX_LICENSE STREQUAL "GPL")
        math(EXPR _n_Arena "${_n_Arena} + 1")
    endif()
    if(LEGACYIM)
        # Sketch, Polaroid and Edges, two major versions each
        math(EXPR _n_Arena "${_n_Arena} - 6")
    endif()
    if(RICHTEXT)
        math(EXPR _n_Arena "${_n_Arena} + 1")
    endif()
    # the workflows read it from CMakeCache.txt, to check the installed bundle
    set(ARENA_PLUGIN_COUNT ${_n_Arena} CACHE INTERNAL "The number of plug-ins of Arena.ofx")
    set(_n_HaldCLUT 1)
    set(_n_OCL 8)
    # fail on a non-zero exit status, and unless the count is printed
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/verify_plugin_loads.cmake" [=[
execute_process(COMMAND "${VERIFY}" "${PLUGIN}" RESULT_VARIABLE _r OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
message("${_out}${_err}")
if(NOT _r EQUAL 0)
  message(FATAL_ERROR "verify_plugin_loads exited with ${_r}")
endif()
if(NOT _out MATCHES "Num_plugins: ${COUNT}\r?\n")
  message(FATAL_ERROR "expected Num_plugins: ${COUNT}")
endif()
]=])
    foreach(_t Arena HaldCLUT OCL)
        if(TARGET ${_t})
            add_test(NAME load_${_t} COMMAND "${CMAKE_COMMAND}"
                -DVERIFY=$<TARGET_FILE:verify_plugin_loads> -DPLUGIN=$<TARGET_FILE:${_t}> -DCOUNT=${_n_${_t}}
                -P "${CMAKE_CURRENT_BINARY_DIR}/verify_plugin_loads.cmake")
            set_tests_properties(load_${_t} PROPERTIES LABELS functional)
        endif()
    endforeach()
    # no plug-in's major more than 1 above the previous release's, and a plug-in that it didn't ship
    # at 1 (tests/released-versions.txt), in the shipped bundle; git finds a newer release (a warning)
    find_package(Git QUIET)
    add_test(NAME regression_plugin_majors COMMAND "${CMAKE_COMMAND}"
        -DVERIFY=$<TARGET_FILE:verify_plugin_loads> -DPLUGIN=$<TARGET_FILE:Arena>
        -DRELEASED=${CMAKE_CURRENT_SOURCE_DIR}/tests/released-versions.txt
        -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DGIT=${GIT_EXECUTABLE}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/plugin_majors.cmake")
    set_tests_properties(regression_plugin_majors PROPERTIES LABELS regression)
    # the options of Natron's cascading menus (Magick/CascadeMenu.h): a UTF-8 name's submenu is its
    # first character, not its first byte, and ASCII names keep their options (#390)
    add_executable(cascade_menu tests/regression/cascademenu/cascade_menu.cpp)
    target_include_directories(cascade_menu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Magick")
    add_test(NAME regression_cascade_menu COMMAND cascade_menu)
    set_tests_properties(regression_cascade_menu PROPERTIES LABELS regression)

    # render test: every plug-in rendered once with openfx's hostDemo (tests/functional/hostdemo), the
    # readers on samples written by make_samples (ImageMagick, libzip), sample.svg, and a CorelDRAW
    # file from LibreOffice (tests/functional/readcdr/PROVENANCE.md)
    if(TARGET hostDemo)
        set(_samples "${CMAKE_CURRENT_BINARY_DIR}/hostdemo-samples")
        add_executable(make_samples tests/common/make_samples.cpp)
        target_link_libraries(make_samples PRIVATE PkgConfig::MAGICK PkgConfig::LCMS2 PkgConfig::ZIP)
        ofx_target_openmp(make_samples)
        set(_sample_files sample.png sample.psd sample.bmp sample.ora sample.kra sample.pdf sample.svg sample_hald.png
            sample_xy.png sample_xy.psd sample_half.psd sample_xy.bmp sample_xy.ora sample_xy.kra sample_xy.pdf sample_big.ora sample_big.kra sample_offset.ora sample_noxy.ora sample_warning.bmp sample_cmap.pdf sample_layers.ora sample.wav sample_utf8.icc
            bad_nosize.kra bad_nosize.ora bad_hugecanvas.ora bad_hugexml.kra bad_hugexml.ora bad_hugepng.kra bad_hugepng.ora
            bad_corrupt.kra bad_corrupt.ora bad_corrupt.cdr bad_corrupt.bmp bad_corrupt.psd bad_corrupt.svg bad_empty.svg bad_pngbomb.kra bad_truncpng.kra bad_huge.svg
            bad_selfref.svg bad_cycle_a.svg bad_cycle_b.svg bad_use_ext.svg bad_fill_ext.svg bad_fill_pat.svg bad_xss.svg
            bad_xss.css bad_gzip.svgz sample_png.svg
            fdo65220-2.cdr)
        list(TRANSFORM _sample_files PREPEND "${_samples}/")
        add_custom_command(OUTPUT ${_sample_files}
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${_samples}"
            COMMAND make_samples "${_samples}"
            COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/sample.svg"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/functional/readcdr/fdo65220-2.cdr" "${_samples}"
            DEPENDS make_samples tests/common/sample.svg tests/functional/readcdr/fdo65220-2.cdr
            VERBATIM)
        # hostDemo is in openfx's EXCLUDE_FROM_ALL directory: build it with the tests
        add_custom_target(hostdemo_test ALL DEPENDS ${_sample_files} hostDemo)
        # the plug-ins of the lists that this build leaves out (hostdemo.cmake's ABSENT)
        set(_absent_Arena "")
        if(NOT BUILD_AUDIO)
            list(APPEND _absent_Arena net.fxarena.openfx.AudioCurve)
        endif()
        if(NOT OFX_LICENSE STREQUAL "GPL")
            list(APPEND _absent_Arena fr.inria.openfx.ReadPDF)
        endif()
        if(NOT RICHTEXT)
            list(APPEND _absent_Arena net.fxarena.openfx.RichText)
        endif()
        if(LEGACYIM)
            list(APPEND _absent_Arena net.fxarena.openfx.Sketch net.fxarena.openfx.Polaroid net.fxarena.openfx.Edges)
        endif()
        # each bundle's list in tests/functional/hostdemo (every plug-in, each major version), and
        # its regression list in tests/regression/hostdemo if it has one (PARTIAL: only the
        # plug-ins it lists), each in three modes:
        # - render_<bundle>: hostDemo's default mode, which unloads the binary after the scan and
        #   loads it again at the first use (two load cycles per run, NatronGitHub/openfx#174);
        # - render_<bundle>_ofx14: hostDemo as an OFX 1.4 host (--ofx14): every plug-in must also
        #   work in a host that has neither OFX 1.5 nor the extensions (#101);
        # - render_Arena_keep_loaded: the binary kept loaded (OFX_HOSTDEMO_KEEP_LOADED=1), as
        #   Natron 2.6 will (#103).
        # The regression tests are named regression_render_<bundle>[_<mode>].
        foreach(_t Arena HaldCLUT OCL)
            if(TARGET ${_t})
                string(TOLOWER "${_t}" _list)
                list(JOIN _absent_${_t} "," _absent)
                foreach(_kind functional regression)
                    set(_file "${CMAKE_CURRENT_SOURCE_DIR}/tests/${_kind}/hostdemo/${_list}.txt")
                    # a bundle may have no regression list; its functional list is required: a
                    # missing one fails render_<bundle> (hostdemo.cmake can't read it)
                    if(_kind STREQUAL "regression" AND NOT EXISTS "${_file}")
                        continue()
                    endif()
                    set(_name render_${_t})
                    set(_work "${CMAKE_CURRENT_BINARY_DIR}/hostdemo-${_t}")
                    set(_partial OFF)
                    if(_kind STREQUAL "regression")
                        set(_name regression_render_${_t})
                        set(_work "${_work}-regression")
                        set(_partial ON)
                    endif()
                    set(_modes default ofx14)
                    if(_t STREQUAL "Arena")
                        list(APPEND _modes keep_loaded)
                    endif()
                    foreach(_mode IN LISTS _modes)
                        set(_ofx14 OFF)
                        set(_keep OFF)
                        set(_suffix "")
                        set(_wsuffix "")
                        if(_mode STREQUAL "ofx14")
                            set(_ofx14 ON)
                            set(_suffix _ofx14)
                            set(_wsuffix -ofx14)
                        elseif(_mode STREQUAL "keep_loaded")
                            set(_keep ON)
                            set(_suffix _keep_loaded)
                            set(_wsuffix -keep-loaded)
                        endif()
                        add_test(NAME ${_name}${_suffix} COMMAND "${CMAKE_COMMAND}"
                            -DHOSTDEMO=$<TARGET_FILE:hostDemo> -DVERIFY=$<TARGET_FILE:verify_plugin_loads>
                            -DBINARY=$<TARGET_FILE:${_t}> -DLIST=${_file}
                            -DSAMPLES=${_samples} -DWORK=${_work}${_wsuffix}
                            -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                            -DOFX14=${_ofx14} -DKEEP_LOADED=${_keep} -DPARTIAL=${_partial} -DABSENT=${_absent}
                            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/hostdemo.cmake")
                        set_tests_properties(${_name}${_suffix} PROPERTIES LABELS ${_kind})
                    endforeach()
                endforeach()
            endif()
        endforeach()

        # ReadSVG's output size at several DPIs, in physical and user units, for both major
        # versions (#98, tests/regression/readsvg)
        if(TARGET Arena)
            # the bundle has ReadPDF only with OFX_LICENSE=GPL
            set(_readpdf OFF)
            if(OFX_LICENSE STREQUAL "GPL")
                set(_readpdf ON)
            endif()
            set(_exact OFF)
            if(NOT SVG_VERSION VERSION_LESS 2.52)
                set(_exact ON) # rsvg_handle_get_intrinsic_size_in_pixels()
            endif()
            add_test(NAME readsvg_dpi COMMAND "${CMAKE_COMMAND}"
                -DHOSTDEMO=$<TARGET_FILE:hostDemo> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/tests/regression/readsvg
                -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/readsvg-dpi -DEXACT=${_exact}
                -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/regression/readsvg/cases.cmake
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/readsvg_dpi.cmake")
            set_tests_properties(readsvg_dpi PROPERTIES LABELS regression)
            # what some plug-ins draw, where a render without an error doesn't show the bug
            # (tests/regression/hostdemo/checks.cmake)
            add_test(NAME regression_render_checks COMMAND "${CMAKE_COMMAND}"
                -DHOSTDEMO=$<TARGET_FILE:hostDemo> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/render-checks -DSAMPLES=${_samples} -DREADPDF=${_readpdf}
                -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache -DAUDIO=${BUILD_AUDIO} -DRICHTEXT=${RICHTEXT}
                -DMAGICK_VERSION=${ARENA_MAGICK_VERSION} -DMAGICK_SEED=${ARENA_MAGICK_SEED} -DLCMS2_VERSION=${LCMS2_VERSION}
                -DSVG_VERSION=${SVG_VERSION}
                -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/regression/hostdemo/checks.cmake
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/render_checks.cmake")
            set_tests_properties(regression_render_checks PROPERTIES LABELS regression)
            # the plug-ins that read files, on files whose path has a non-ASCII character
            # (tests/functional/nonascii/cases.cmake, #352)
            add_test(NAME nonascii_paths COMMAND "${CMAKE_COMMAND}"
                -DHOSTDEMO=$<TARGET_FILE:hostDemo> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/nonascii-paths -DSAMPLES=${_samples} -DAUDIO=${BUILD_AUDIO}
                -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/functional/nonascii/cases.cmake
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/render_checks.cmake")
            set_tests_properties(nonascii_paths PROPERTIES LABELS functional)
            # TextOFX 7's Font variations on a variable font (tests/functional/fontvariations/cases.cmake)
            add_test(NAME text_font_variations COMMAND "${CMAKE_COMMAND}"
                -DHOSTDEMO=$<TARGET_FILE:hostDemo> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/text-font-variations -DSAMPLES=${_samples}
                -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/functional/fontvariations/cases.cmake
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/render_checks.cmake")
            set_tests_properties(text_font_variations PROPERTIES LABELS functional)
        endif()

        # the readers with render windows smaller than the image (#105, tests/common/reader_window.cmake):
        # reader_window is a small host built from hostDemo's host classes, since hostDemo
        # renders the whole RoD of a plug-in without tiles, whatever --window
        if(TARGET Arena)
            # the test hosts below (reader_window, mt_unload, text_srt, text_fontmaps, transform_overlay): hostDemo's host
            # classes and what the test hosts share (tests/common/test_host.h), built once
            set(_hd "${CMAKE_CURRENT_SOURCE_DIR}/OpenFX/HostSupport/examples")
            add_library(arena_test_host STATIC tests/common/test_host.cpp
                "${_hd}/hostDemoClipInstance.cpp" "${_hd}/hostDemoEffectInstance.cpp"
                "${_hd}/hostDemoHostDescriptor.cpp" "${_hd}/hostDemoParamInstance.cpp")
            target_include_directories(arena_test_host PUBLIC "${_hd}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/common")
            target_link_libraries(arena_test_host PUBLIC OfxHost)
            add_executable(reader_window tests/common/reader_window.cpp)
            target_link_libraries(reader_window PRIVATE arena_test_host)
            # on Windows, an 8 MB main-thread stack, as Natron.exe and hostDemo (openfx's
            # ofx_host_stack(), https://github.com/NatronGitHub/openfx/issues/469): it runs the
            # plug-ins' actions on that thread
            ofx_host_stack(reader_window)
            # reader_window: the cases of tests/functional/readerwindow; regression_reader_window:
            # those of tests/regression/readerwindow
            foreach(_kind functional regression)
                set(_name reader_window)
                set(_work "${CMAKE_CURRENT_BINARY_DIR}/reader-window")
                if(_kind STREQUAL "regression")
                    set(_name regression_reader_window)
                    set(_work "${_work}-regression")
                endif()
                add_test(NAME ${_name} COMMAND "${CMAKE_COMMAND}"
                    -DREADER_WINDOW=$<TARGET_FILE:reader_window> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR} -DREADPDF=${_readpdf}
                    -DSAMPLES=${_samples} -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                    -DWORK=${_work} -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/${_kind}/readerwindow/cases.cmake
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/reader_window.cmake")
                set_tests_properties(${_name} PROPERTIES LABELS ${_kind})
            endforeach()
            # the readers' colorspace guess with a config whose sRGB is "sRGB D65", as Natron 2.6's: without
            # "sRGB" (srgb-d65), and with "sRGB" as its alias (srgb-alias); each must save "sRGB D65"
            # (tests/regression/readersrgb/cases.cmake)
            foreach(_config srgb-d65 srgb-alias)
                set(_name regression_reader_srgb)
                if(_config STREQUAL "srgb-alias")
                    set(_name regression_reader_srgb_alias)
                endif()
                add_test(NAME ${_name} COMMAND "${CMAKE_COMMAND}"
                    -DREADER_WINDOW=$<TARGET_FILE:reader_window> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR} -DREADPDF=${_readpdf}
                    -DSAMPLES=${_samples} -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config-${_config}.ocio
                    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/reader-${_config}
                    -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/regression/readersrgb/cases.cmake
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/reader_window.cmake")
                set_tests_properties(${_name} PROPERTIES LABELS regression)
            endforeach()

            # the readers on malformed and missing files (tests/common/reader_malformed.cmake, #128, #129): each
            # must fail cleanly, with an error and its message, without crashing
            add_test(NAME reader_malformed COMMAND "${CMAKE_COMMAND}"
                -DHOSTDEMO=$<TARGET_FILE:hostDemo> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR} -DREADPDF=${_readpdf}
                -DSAMPLES=${_samples} -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/reader-malformed
                -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/regression/readermalformed/cases.cmake
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/reader_malformed.cmake")
            set_tests_properties(reader_malformed PROPERTIES LABELS regression)

            # a few plug-ins rendered with several threads (the OFX multi-thread suite and
            # ImageMagick's OpenMP), then the binary unloaded before exit (tests/common/mt_unload.cmake): no
            # crash, even at exit (#114). mt_unload is hostDemo's host with HostSupport's multi-thread
            # suite set to several threads, since hostDemo leaves it at one
            add_executable(mt_unload tests/common/mt_unload.cpp)
            target_link_libraries(mt_unload PRIVATE arena_test_host ${CMAKE_DL_LIBS})
            # on Windows, an 8 MB main-thread stack, as reader_window
            ofx_host_stack(mt_unload)
            add_test(NAME render_Arena_mt_unload COMMAND "${CMAKE_COMMAND}"
                -DMT_UNLOAD=$<TARGET_FILE:mt_unload> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR} -DREADPDF=${_readpdf} -DLEGACYIM=${LEGACYIM}
                -DMAGICK_OPENMP=${ARENA_MAGICK_OPENMP}
                -DSAMPLES=${_samples} -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/mt-unload
                -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                "-DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/functional/mtunload/cases.cmake$<SEMICOLON>${CMAKE_CURRENT_SOURCE_DIR}/tests/functional/mtunload/magick_threads.cmake"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/mt_unload.cmake")
            set_tests_properties(render_Arena_mt_unload PROPERTIES LABELS functional)

            # the frames that TextOFX keys the cues of a subtitle file on (tests/regression/textsrt):
            # text_srt is hostDemo's host with string params that keep their keys, which hostDemo's
            # don't
            add_executable(text_srt tests/common/text_srt.cpp)
            target_link_libraries(text_srt PRIVATE arena_test_host)
            # on Windows, an 8 MB main-thread stack, as reader_window
            ofx_host_stack(text_srt)
            add_test(NAME regression_text_srt COMMAND "${CMAKE_COMMAND}"
                -DTEXT_SRT=$<TARGET_FILE:text_srt> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/text-srt-regression
                -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                -DCASES=${CMAKE_CURRENT_SOURCE_DIR}/tests/regression/textsrt/cases.cmake
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/text_srt.cmake")
            set_tests_properties(regression_text_srt PROPERTIES LABELS regression)

            # TextOFX's fontmaps, shared by renders and region-of-definition calls on several
            # threads at once and replaced by custom font changes (tests/common/text_fontmaps.cpp):
            # hostDemo calls everything on one thread
            find_package(Threads REQUIRED)
            add_executable(text_fontmaps tests/common/text_fontmaps.cpp)
            target_link_libraries(text_fontmaps PRIVATE arena_test_host PkgConfig::FONTCONFIG Threads::Threads)
            ofx_host_stack(text_fontmaps)
            add_test(NAME text_fontmaps COMMAND "${CMAKE_COMMAND}"
                -DTEXT_FONTMAPS=$<TARGET_FILE:text_fontmaps> -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/text-fontmaps
                -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/text_fontmaps.cmake")
            set_tests_properties(text_fontmaps PROPERTIES LABELS functional)

            # when ReadSVG and Text show the handles of their transform (tests/common/transform_overlay.cpp): while its
            # tab is open in Natron, while its group is unfolded in the other hosts. hostDemo has no overlay
            add_executable(transform_overlay tests/common/transform_overlay.cpp)
            target_link_libraries(transform_overlay PRIVATE arena_test_host)
            ofx_host_stack(transform_overlay)
            foreach(_mode natron group)
                add_test(NAME transform_overlay_${_mode} COMMAND "${CMAKE_COMMAND}"
                    -DTRANSFORM_OVERLAY=$<TARGET_FILE:transform_overlay> -DMODE=${_mode}
                    -DSVG=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/sample.svg -DPLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}
                    -DOCIO=${CMAKE_CURRENT_SOURCE_DIR}/tests/common/config.ocio
                    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/transform-overlay-${_mode}
                    -DCACHE=${CMAKE_CURRENT_BINARY_DIR}/hostdemo-cache
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/common/transform_overlay.cmake")
                set_tests_properties(transform_overlay_${_mode} PROPERTIES LABELS functional)
            endforeach()

            # the test hosts reject an integer argument out of the int range instead of testing a
            # wrapped value (4294967297 was taken as 1): TestHost::parseInt() (mt_unload's
            # --threads, and every integer or choice parameter) and reader_window's lists
            # (--rod); both are rejected before any plug-in is loaded
            # (https://github.com/NatronGitHub/openfx-arena/pull/428)
            add_test(NAME regression_test_host_int_range COMMAND mt_unload --threads 4294967297 test.host.none 1 filter)
            add_test(NAME regression_test_host_int_list_range COMMAND reader_window test.host.none 1 --rod 0,0,4294967297,1)
            set_tests_properties(regression_test_host_int_range PROPERTIES LABELS regression
                PASS_REGULAR_EXPRESSION "^Usage: ")
            set_tests_properties(regression_test_host_int_list_range PROPERTIES LABELS regression
                PASS_REGULAR_EXPRESSION "^Error: --rod x1,y1,x2,y2")

            # Windows: reader_window, mt_unload, text_srt, text_fontmaps and transform_overlay have the 8 MB stack reserve
            # of ofx_host_stack() above (https://github.com/NatronGitHub/openfx/issues/469), read from
            # their PE headers by openfx's own check
            if(WIN32)
                add_test(NAME regression_stack_reserve COMMAND "${CMAKE_COMMAND}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/OpenFX/HostSupport/tests/regression/stackReserve.cmake"
                    $<TARGET_FILE:reader_window> $<TARGET_FILE:mt_unload>
                    $<TARGET_FILE:text_srt> $<TARGET_FILE:text_fontmaps> $<TARGET_FILE:transform_overlay>)
                set_tests_properties(regression_stack_reserve PROPERTIES LABELS regression)
            endif()
        endif()

        # ReadPSD's layer menu (#74, #78, tests/functional/readpsd): needs Python 3 with NumPy, and
        # ImageMagick's magick or convert for the layered PSD (mklayers.py finds it)
        # (python3 from the PATH: FindPython3 may pick another one)
        find_program(ARENA_PYTHON3 python3)
        set(_numpy FALSE)
        if(ARENA_PYTHON3)
            # Python 3.6 or later (Rocky 8's), with NumPy
            execute_process(COMMAND "${ARENA_PYTHON3}" -c "import sys; assert sys.version_info >= (3, 6); import numpy"
                RESULT_VARIABLE _r OUTPUT_QUIET ERROR_QUIET)
            if(_r EQUAL 0)
                set(_numpy TRUE)
            endif()
        endif()
        # magick or convert next to Magick++, else magick, else a convert that is ImageMagick's
        # (Windows has System32\convert.exe)
        find_program(ARENA_MAGICK_TOOL NAMES magick convert HINTS "${MAGICK_PREFIX}/bin" NO_DEFAULT_PATH)
        find_program(ARENA_MAGICK_TOOL NAMES magick)
        if(NOT ARENA_MAGICK_TOOL)
            find_program(_arena_convert convert)
            if(_arena_convert)
                execute_process(COMMAND "${_arena_convert}" -version OUTPUT_VARIABLE _v ERROR_QUIET
                    RESULT_VARIABLE _r TIMEOUT 30)
                if(_r EQUAL 0 AND _v MATCHES "ImageMagick")
                    set(ARENA_MAGICK_TOOL "${_arena_convert}" CACHE FILEPATH "ImageMagick's magick or convert" FORCE)
                endif()
            endif()
        endif()
        if(_numpy AND ARENA_MAGICK_TOOL)
            add_test(NAME readpsd_layers COMMAND "${ARENA_PYTHON3}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/functional/readpsd/test_layers.py"
                --hostdemo $<TARGET_FILE:hostDemo> "${OFX_PLUGIN_BUILD_DIR}")
            set_tests_properties(readpsd_layers PROPERTIES ENVIRONMENT "MAGICK=${ARENA_MAGICK_TOOL}" LABELS functional)
        else()
            message(STATUS "BUILD_TESTING: no ReadPSD layer test (tests/functional/readpsd needs Python 3.6 or later with NumPy, and ImageMagick's magick or convert)")
        endif()
    else()
        message(STATUS "BUILD_TESTING: no hostDemo (openfx's HostSupport examples), no render test")
    endif()
    # CI runs "ctest -L functional", then "ctest -L regression": a test without one of these
    # labels (the directory of its cases) would run in neither. TESTS lists only this
    # directory's tests: no subdirectory (OpenFX, OpenFX-IO, SupportExt) adds one, and a test
    # added there would need its own label
    get_property(_tests DIRECTORY PROPERTY TESTS)
    foreach(_test IN LISTS _tests)
        get_test_property(${_test} LABELS _labels)
        if(NOT _labels STREQUAL "functional" AND NOT _labels STREQUAL "regression")
            message(FATAL_ERROR "test ${_test}: LABELS must be functional or regression (tests/<kind>/), not \"${_labels}\"")
        endif()
    endforeach()
endif()
if(ARENA_REQUIRE_READPSD_LAYERS AND NOT (BUILD_TESTING AND TEST readpsd_layers))
    message(FATAL_ERROR "ARENA_REQUIRE_READPSD_LAYERS: no readpsd_layers test (it needs BUILD_TESTING, hostDemo, Python 3.6 or later with NumPy, and ImageMagick's magick or convert)")
endif()
