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

# The Text plug-in (and RichText, -DRICHTEXT=ON) alone, in Text.ofx.bundle, for a host that needs
# only Text: cmake -S Text -B <build dir>. The root CMakeLists.txt builds them into Arena.ofx, the
# bundle that Natron ships. Built with openfx's cmake/OpenFX.cmake and SupportExt's
# cmake/SupportExt.cmake, as the root one.
CMAKE_MINIMUM_REQUIRED(VERSION 3.21...3.31) # as the root CMakeLists.txt and openfx
# macOS: the bundle targets macOS 14.0, as the root CMakeLists.txt (see there); set before the first project()
if(CMAKE_HOST_APPLE AND NOT CMAKE_TOOLCHAIN_FILE AND (NOT CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin") AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND "$ENV{MACOSX_DEPLOYMENT_TARGET}" STREQUAL "")
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "Minimum macOS version")
endif()
PROJECT(Text CXX)
# No C++20 modules here: with CMP0155 (NEW since the 3.28 policies), Ninja would scan the
# sources for module dependencies with -DCMAKE_CXX_STANDARD=20 and GCC 14+; keep the 3.16 behaviour.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}")
  message(FATAL_ERROR "Prevented in-tree built. This is bad practice.")
endif()

# Release by default with single-config generators, as the root CMakeLists.txt
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Debug, Release, RelWithDebInfo, MinSizeRel)" FORCE)
endif()

option(RICHTEXT "Enable RichText OFX" OFF)
option(BUNDLE_FONTS_CONF "Bundle fonts.conf" OFF)

set(_arena "${CMAKE_CURRENT_SOURCE_DIR}/..")
if(NOT EXISTS "${_arena}/OpenFX/include" OR NOT EXISTS "${_arena}/SupportExt/cmake/SupportExt.cmake")
  message(FATAL_ERROR
    "\n submodule(s) are missing, please update your repository:\n"
    "  > git submodule update --init --recursive\n")
endif()

# OpenGL: libGL on Linux (-lGL), not GLVND's libOpenGL
if(NOT DEFINED OpenGL_GL_PREFERENCE)
  set(OpenGL_GL_PREFERENCE LEGACY)
endif()

# as the root CMakeLists.txt: supportext_add_sources(), then openfx (openfx::Support and
# cmake/OpenFX.cmake), with SupportExt's DrawSuite overlays (V2) in every translation unit
include("${_arena}/SupportExt/cmake/SupportExt.cmake")
add_compile_definitions(OFXS_HAVE_DRAWSUITE=1)
# x86-64-v2 (SSE4.2) by default, as the root CMakeLists.txt
option(OFX_X86_64_V2 "x86-64: compile the plug-ins and openfx's targets for x86-64-v2 (SSE4.2)" ON)
add_subdirectory("${_arena}/OpenFX" OpenFX EXCLUDE_FROM_ALL)

find_package(PkgConfig REQUIRED)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
# pango 1.42: pango_font_description_set_variations(); pango 1.44: pango_font_get_hb_font();
# pangoft2: pango_fc_font_map_set_config() (pangofc-fontmap.h); HarfBuzz 2.2:
# hb_ot_var_get_axis_infos() (Text's Font axes)
pkg_check_modules(PANGO REQUIRED IMPORTED_TARGET "pango>=1.44" pangocairo pangoft2 "harfbuzz>=2.2")

set(_sources TextOFX.cpp RichText.cpp)
set(_resources net.fxarena.openfx.Text.png net.fxarena.openfx.Text.svg)
if(RICHTEXT)
    list(APPEND _sources RichTextOFX.cpp)
    list(APPEND _resources net.fxarena.openfx.RichText.png net.fxarena.openfx.RichText.svg)
endif()

add_ofx_plugin(Text INFO_PLIST Info.plist SOURCES ${_sources})
# TRANSFORM_INTERACT: TextOFX's transform interact; FILEOPEN: the files at UTF-8 paths
# (RichText.cpp, #352); PIN_LIBRARY: keepPangoFt2Loaded() (RichText.cpp), which also links
# ${CMAKE_DL_LIBS} (dladdr() and dlopen(), in libdl before glibc 2.34)
supportext_add_sources(Text COMPONENTS TRANSFORM_INTERACT FILEOPEN PIN_LIBRARY)
target_include_directories(Text PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${_arena}/Magick") # PackedImage.h, CascadeMenu.h
target_link_libraries(Text PRIVATE openfx::Support PkgConfig::FONTCONFIG PkgConfig::PANGO)
# warnings in Debug builds, as the root CMakeLists.txt
target_compile_options(Text PRIVATE "$<$<AND:$<CONFIG:Debug>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:-Wall;-Wextra>")
ofx_plugin_resources(Text ${_resources})
if(BUNDLE_FONTS_CONF)
    include("${_arena}/Text/FontsConf.cmake")
    arena_bundle_fonts_conf(Text)
endif()
ofx_deploy_bundle(Text)
