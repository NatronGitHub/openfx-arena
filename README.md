# OpenFX-Arena [![GPL2 License](http://img.shields.io/:license-gpl2-blue.svg?style=flat-square)](https://github.com/NatronGitHub/openfx-arena/blob/master/LICENSE) [![Open Hub](https://www.openhub.net/p/openfx-arena/widgets/project_thin_badge?format=gif&ref=Thin+badge)](https://www.openhub.net/p/openfx-arena?ref=Thin+badge) [![Continuous Integration tests](https://github.com/NatronGitHub/openfx-arena/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/NatronGitHub/openfx-arena/actions/workflows/ci.yml) [![Extended builds](https://github.com/NatronGitHub/openfx-arena/actions/workflows/extended.yml/badge.svg?branch=master)](https://github.com/NatronGitHub/openfx-arena/actions/workflows/extended.yml)

A set of [OpenFX](https://openeffects.org) plugins designed for [Natron](https://natrongithub.github.io/).

## Plugins

 * OpenRaster
 * ReadCDR
 * ReadKrita
 * ReadSVG
 * ReadPDF
 * Text
 * Arc
 * Charcoal
 * Edges
 * Implode
 * Modulate
 * Oilpaint
 * Polar
 * Polaroid
 * ReadMisc
 * ReadPSD *(and XCF)*
 * Reflection
 * Roll
 * Sketch
 * Swirl
 * Texture
 * Tile
 * Wave
 * Morphology
 * AudioCurve

Not shipped, built in bundles of their own with a CMake option (below): the OpenCL plug-ins share ``OCL.ofx.bundle`` (``-DOCL=ON``), and HaldCLUT is in ``HaldCLUT.ofx.bundle`` (``-DHALDCLUT=ON``):

 * Bulge (OCL)
 * Ripple (OCL)
 * Twirl (OCL)
 * Sharpen (OCL)
 * Cartoon (OCL)
 * Duotone (OCL)
 * Edge (OCL)
 * CLFilter (OCL)
 * HaldCLUT *(similar plugin also included in openfx-gmic)*

Experimental, not shipped, added to ``Arena.ofx`` with ``-DRICHTEXT=ON``:

 * RichText *(requires modifications to Natron)*

## Requirements

 * OpenColorIO 2.5 or later *(the readers, through OpenFX-IO's GenericOCIO)*
 * fontconfig *(Text/RichText)*
 * libxml2 *(OpenRaster/ReadKrita/HaldCLUT)*
 * libzip 1.x *(OpenRaster/ReadKrita)*
 * pango 1.44 *(Text/RichText)*
 * HarfBuzz 2.2 *(Text)*
 * cairo *(Text/ReadCDR/ReadSVG/ReadPDF)*
 * librsvg2 *(ReadCDR/ReadSVG)*
 * libcdr 0.1.x *(ReadCDR)*
 * librevenge *(ReadCDR)*
 * poppler-glib 0.83+ *(ReadPDF)*
 * lcms 2.x *(ReadPSD)*
 * ImageMagick (Magick++) 7, or 6.9.2 or later (older ImageMagick 6 with ``-DIM=68`` or ``-DLEGACYIM=ON``, below), Q16 or Q32, with HDRI, lcms2, zlib, freetype, libpng. HDRI is required, since the plug-ins pass floating-point pixels to ImageMagick: the configure stops without it, unless ``-DARENA_ALLOW_NON_HDRI=ON`` (below). Natron 2.6 targets ImageMagick 7, static, Q32, HDRI, with OpenMP; ImageMagick 6 HDRI still builds. The Magick effects run ImageMagick on several threads (as many as the host allows) for interactive renders. The other renders, Texture, Sketch and the readers keep the current limit, usually one thread: the limit only changes when no other ImageMagick call is running. The ``MAGICK_THREAD_LIMIT`` environment variable, when set, overrides this.
 * OpenCL 1.2 compatible hardware and drivers *(for optional OCL plugins)*
 * libcurl *(for optional HaldCLUT plugin)*
 * libsox *(AudioCurve)*
 * expat *(the tests, ``-DBUILD_TESTING=ON``: openfx's hostDemo)*
 * Python 3.6 or later with NumPy, and ImageMagick's ``magick`` or ``convert`` *(the ReadPSD layer test; without them, the configure leaves that test out)*
 * On x86-64, a processor with SSE4.2 (x86-64-v2), as Natron 2.6 requires

## Notes

**Do not use these plugins in DaVinci Resolve or Fusion! Some plugins use OFX features not available in software from BlackMagic Design.**

## Build

```
git clone https://github.com/NatronGitHub/openfx-arena
cd openfx-arena
git submodule update -i --recursive
```

### CMake

CMake is the only build. This builds one OFX plug-in bundle, *Arena.ofx* (the plug-ins of the official Natron bundle), with CMake 3.21 or later, out of tree. It is assembled in ``build/Plugins``, and installed into ``PLUGIN_INSTALLDIR``: ``OFX/Plugins`` by default, e.g. ``/usr/OFX/Plugins/Arena.ofx.bundle`` with the prefix ``/usr``. A relative ``-DPLUGIN_INSTALLDIR`` is relative to ``CMAKE_INSTALL_PREFIX``; ``-DPLUGIN_INSTALLDIR=.`` gives the previous layout, with the bundle directly in ``CMAKE_INSTALL_PREFIX`` (e.g. ``-DCMAKE_INSTALL_PREFIX=/usr/OFX/Plugins``). ``cmake -S Text -B <build dir>`` builds the Text plug-in (and RichText, ``-DRICHTEXT=ON``) alone, in ``Text.ofx.bundle``, for a host that needs only Text (not shipped).

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

The commands above use Ninja, as CI and Natron do; any other CMake generator works too. For an IDE, let CMake generate the project instead of maintaining one: e.g. ``cmake -S . -B build-xcode -G Xcode`` on macOS. On Windows, Arena is built with MSYS2 UCRT64 (MinGW GCC), not MSVC, so use an IDE that opens CMake projects with that toolchain.

Options:

  * ``-DAUDIO=AUTO|ON|OFF``: ``AudioCurve``; ``AUTO``, the default, builds it if pkg-config finds sox
  * ``-DRICHTEXT=ON``: add the experimental ``RichText`` to ``Arena.ofx`` *(only for developers)*
  * ``-DOFX_LICENSE=COMMERCIAL``: leave out ``ReadPDF`` and poppler
  * ``-DLEGACYIM=ON``: old ImageMagick, without ``Sketch``, ``Polaroid`` and ``Edges``
  * ``-DIM=68``: ImageMagick 6.8: build ``Texture`` and ``Sketch`` without their random seeds (their noise then changes at each render). ``-DIM=7``: with MinGW, also link ``oleaut32``; elsewhere it has no effect, the ImageMagick version is detected at compile time.
  * ``-DMAGICK_PKG_CONFIG=XXX``: Custom Magick++ pkg-config name (default ``Magick++``, which ImageMagick 6 and 7 both install): only needed to pick one of several ImageMagick installs, e.g. ``Magick++-6.Q16HDRI``
  * ``-DOFX_USE_OPENMP=OFF``: build without OpenMP (on macOS with Apple clang, OpenMP uses MacPorts' libomp). On Linux, with an ImageMagick built with OpenMP, a host that unloads ``Arena.ofx`` after a multi-threaded render may then crash, and the configure warns about it. The same can happen with a clang build that uses libomp against an ImageMagick that uses libgomp (not detected). Natron's builds use OpenMP.
  * ``-DOFX_X86_64_V2=OFF``: build for the compiler's default x86-64 instead of x86-64-v2 (ON by default: ``-march=x86-64-v2`` on x86-64, unless the C/C++ flags already choose a ``-march``)
  * ``-DOFX_CXX_STANDARD=20``: C++ standard (17 by default; ``ReadPDF`` is always built as C++20)
  * ``-DCMAKE_OSX_DEPLOYMENT_TARGET=XX``: the minimum macOS of the bundles; 14.0 by default, unless the ``MACOSX_DEPLOYMENT_TARGET`` environment variable or a toolchain file sets it
  * ``-DOFX_DEPLOY_BUNDLES=ON``: on macOS, copy the non-system libraries into the installed bundle (Release builds)
  * ``-DMINGW_STATIC=ON``: link MinGW bundles statically, for hosts other than Natron
  * ``-DHALDCLUT=ON``, ``-DOCL=ON``: also build ``HaldCLUT.ofx.bundle`` and ``OCL.ofx.bundle``, assembled in ``build/Plugins-HaldCLUT`` and ``build/Plugins-OCL``
  * ``-DBUNDLE_FONTS_CONF=ON``: Bundle fonts.conf *(If not using Natron and on Windows/macOS)*
  * ``-DOLD_POPPLER=ON``: poppler < 0.83
  * ``-DBUILD_TESTING=ON``: ``ctest`` loads the bundles and renders the plug-ins (the tests of ``tests/``); ``ctest -L functional`` and ``ctest -L regression`` run the tests of ``tests/functional`` and ``tests/regression``
  * ``-DARENA_REQUIRE_READPSD_LAYERS=ON``: with ``BUILD_TESTING``, fail the configure if the ReadPSD layer test can't be registered (it needs hostDemo, Python 3.6 or later with NumPy, and ImageMagick's ``magick`` or ``convert``); CI sets it
  * ``-DARENA_ALLOW_NON_HDRI=ON``: build with an ImageMagick without HDRI, with a warning instead of the error. Some effects then render wrongly: ImageMagick clamps every value to its quantum range, so Sketch loses its noise and results above 1 are lost

### Tests

A test of a contract (every plug-in loads and renders, the readers' render windows, the ReadPSD layers) goes in ``tests/functional/<suite>/``; a test that reproduces a past bug goes in ``tests/regression/<suite>/``. Most tests are cases in a list: a line of the hostDemo lists (``hostdemo/*.txt``) or of a ``cases.cmake`` file. Each regression case names, in its comment or in the header of its list, its issue, or the pull request that fixed it when the bug was found there and has no issue; a functional list names the feature it tests, and its header gives the link.
The drivers that run the cases (``hostdemo.cmake``, ``reader_window.cmake``, ``reader_malformed.cmake``, ...) and the sample generator ``make_samples.cpp`` are in ``tests/common/``; the header of each driver describes its format and options. The small OFX hosts that some drivers run (``reader_window``, ``mt_unload``, ``text_srt``, ``text_fontmaps``) are built on hostDemo's host classes and share the plug-in scan, the parameter writes and the render calls of ``test_host.h``.
A new test needs the label of its directory, set with ``set_tests_properties(<test> PROPERTIES LABELS functional)`` (or ``regression``) in ``CMakeLists.txt``, and the configure fails on a test without one: CI runs ``ctest -L functional`` and ``ctest -L regression`` as two steps, and both must pass.
The test ``regression_plugin_majors`` checks, in the shipped bundle ``Arena.ofx``, that no plug-in's major is more than 1 above the highest major of its identifier in the previous release, listed in ``tests/released-versions.txt``, and that a plug-in the release did not ship is at major 1: a saved project needs at most one new major per release cycle, and a major that no release shipped changes in place. After each release, with the release tag fetched, ``SupportExt/tools/released_versions.py tests/released-versions.json > tests/released-versions.txt`` updates the list, from the sources at the release tag; until then, in a clone with the release tags, the test's output (``ctest -V``) warns that a newer release is tagged.

### Natron's testing bundles

Natron's CI can test Natron with the ``Arena.ofx`` bundles of openfx-arena's [``natron_testing``](https://github.com/NatronGitHub/openfx-arena/releases/tag/natron_testing) pre-release, as it does with openfx-io's and openfx-misc's. They are built by [``natron-testing.yml``](.github/workflows/natron-testing.yml) every Saturday and on demand (not for pull requests), with Natron's prebuilt SDKs, as Natron's own packages are. Only runs of master publish, and only the bundles whose tests passed:

| Stable asset | Platform | Built with |
|--------------|----------|------------|
| ``openfx-arena-build-rocky9-testing.zip`` | Linux x86_64 | Natron's Linux SDK, in a ``rockylinux/rockylinux:9`` container |
| ``openfx-arena-build-rocky9_aarch64-testing.zip`` | Linux aarch64 | the same |
| ``openfx-arena-build-windows_ucrt64-testing.zip`` | Windows x86-64 | MSYS2 UCRT64 and Natron's package repository |
| ``openfx-arena-build-macos-testing.zip`` | macOS arm64, 14.0 and later | Natron's macOS SDK |
| ``openfx-arena-build-macos_x86_64-testing.zip`` | macOS x86_64, 14.0 and later | the same |

Each build is also published as ``openfx-arena-master-<OS>-<arch>-<YYYYMMDD>-<sha>.zip``, with its tests log and build key, for 30 days (the two newest of each platform are kept). Each zip holds ``Arena.ofx.bundle``, with the libraries it needs and their licences in ``Contents/Resources/Licenses`` (``LIBRARIES.txt`` gives the package of each library), a ``README.txt``, a ``SOURCES.txt`` that says where the complete source code of everything in the bundle is (on SourceForge), and ``sources/``, the list of those sources (on macOS, with the MacPorts Portfiles and patches they were built with). The same ``SOURCES.txt`` is published next to each zip: ``<name>.SOURCES.txt`` for ``<name>.zip``. The macOS bundle ships its own OpenMP runtime (``libomp.dylib``), since macOS has none. A host that also loads a plug-in with another libomp then has two OpenMP runtimes, which can crash. (Natron's release installer builds its own Arena and links the plug-ins' copies to the one in Natron.app.)

What the workflow takes from Natron (SDKs, scripts, licence lists), and what to bump when Natron changes it, is in the workflow's header.

## License

openfx-arena is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License version 2 (or later) as published by the Free Software Foundation.

Some plug-ins and functions are licensed under the GNU Lesser General Public License 2.1 (or later):

 * Audio/*
 * Text/RichText.h
 * Text/RichText.cpp
 * Text/RichTextOFX.cpp

The CorelDRAW sample of the tests, `tests/functional/readcdr/fdo65220-2.cdr`, comes from LibreOffice and is licensed under the Mozilla Public License 2.0 (`tests/functional/readcdr/MPL-2.0.txt`; its origin is in `PROVENANCE.md` there). It is test data only, not part of the plug-ins.

The variable font of the Text tests, `tests/functional/fontvariations/AlbertSans-wght.ttf`, is Albert Sans from Google Fonts and is licensed under the SIL Open Font License 1.1 (`tests/functional/fontvariations/OFL.txt`; its origin is in `PROVENANCE.md` there). It is test data only, not part of the plug-ins.
