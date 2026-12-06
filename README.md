# OpenFX-Arena [![GPL2 License](http://img.shields.io/:license-gpl2-blue.svg?style=flat-square)](https://github.com/NatronGitHub/openfx-arena/blob/master/LICENSE) [![Open Hub](https://www.openhub.net/p/openfx-arena/widgets/project_thin_badge?format=gif&ref=Thin+badge)](https://www.openhub.net/p/openfx-arena?ref=Thin+badge) [![Continuous Integration tests](https://github.com/NatronGitHub/openfx-arena/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/NatronGitHub/openfx-arena/actions/workflows/ci.yml) [![Extended builds](https://github.com/NatronGitHub/openfx-arena/actions/workflows/extended.yml/badge.svg?branch=master)](https://github.com/NatronGitHub/openfx-arena/actions/workflows/extended.yml)

A set of [OpenFX](http://openfx.sf.net) plugins designed for [Natron](https://natrongithub.github.io/).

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

Optional *(must be built manually)*:

 * Bulge (OCL)
 * Ripple (OCL)
 * Twirl (OCL)
 * Sharpen (OCL)
 * Cartoon (OCL)
 * Duotone (OCL)
 * Edge (OCL)
 * CLFilter (OCL)
 * HaldCLUT *(similar plugin also included in openfx-gmic)*

Experimental:

 * RichText *(requires modifications to Natron)*

## Requirements

 * OpenColorIO 2.5 or later *(the readers, through OpenFX-IO's GenericOCIO)*
 * fontconfig *(Text/RichText)*
 * libxml2 *(OpenRaster/ReadKrita/HaldCLUT)*
 * libzip 1.x *(OpenRaster/ReadKrita)*
 * pango 1.38 *(Text/RichText)*
 * cairo *(Text/ReadCDR/ReadSVG/ReadPDF)*
 * librsvg2 *(ReadCDR/ReadSVG)*
 * libcdr 0.1.x *(ReadCDR)*
 * librevenge *(ReadCDR)*
 * poppler-glib 0.83+ *(ReadPDF)*
 * lcms 2.x *(ReadPSD)*
 * ImageMagick (Magick++) 7, or 6.9.2 or later (older ImageMagick 6 with ``-DIM=68`` or ``-DLEGACYIM=ON``, below), Q16 or Q32, with HDRI, lcms2, zlib, freetype, libpng. HDRI is required, since the plug-ins pass floating-point pixels to ImageMagick (the build doesn't check it). Natron 2.6 targets ImageMagick 7, static, Q32, HDRI, with OpenMP; ImageMagick 6 HDRI still builds. The Magick effects run ImageMagick on several threads (as many as the host allows) for interactive renders. The other renders, Texture and the readers keep the current limit, usually one thread: the limit only changes when no other ImageMagick call is running. The ``MAGICK_THREAD_LIMIT`` environment variable, when set, overrides this.
 * OpenCL 1.2 compatible hardware and drivers *(for optional OCL plugins)*
 * libcurl *(for optional HaldCLUT plugin)*
 * libsox *(AudioCurve)*

## Notes

**Do not use these plugins in DaVinci Resolve or Fusion! Some plugins use OFX features not available in software from BlackMagic Design.**

## Build

```
git clone https://github.com/NatronGitHub/openfx-arena
cd openfx-arena
git submodule update -i --recursive
```

### CMake

CMake is the only build. This builds one OFX plug-in bundle, *Arena.ofx* (the plug-ins of the official Natron bundle), with CMake 3.21 or later, out of tree. It is assembled in ``build/Plugins``, and installed into ``PLUGIN_INSTALLDIR``: ``OFX/Plugins`` by default, e.g. ``/usr/OFX/Plugins/Arena.ofx.bundle`` with the prefix ``/usr``. A relative ``-DPLUGIN_INSTALLDIR`` is relative to ``CMAKE_INSTALL_PREFIX``; ``-DPLUGIN_INSTALLDIR=.`` gives the previous layout, with the bundle directly in ``CMAKE_INSTALL_PREFIX`` (e.g. ``-DCMAKE_INSTALL_PREFIX=/usr/OFX/Plugins``).

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

For an IDE, let CMake generate the project instead of maintaining one: e.g. ``cmake -S . -B build-xcode -G Xcode`` on macOS. On Windows, Arena is built with MSYS2 UCRT64 (MinGW GCC), not MSVC, so use an IDE that opens CMake projects with that toolchain.

Options:

  * ``-DAUDIO=AUTO|ON|OFF``: ``AudioCurve``; ``AUTO``, the default, builds it if pkg-config finds sox
  * ``-DRICHTEXT=ON``: Enable ``RichText`` *(WIP, only for developers)*
  * ``-DOFX_LICENSE=COMMERCIAL``: leave out ``ReadPDF`` and poppler
  * ``-DLEGACYIM=ON``: old ImageMagick, without ``Sketch``, ``Polaroid`` and ``Edges``
  * ``-DIM=68``: ImageMagick 6.8: build ``Texture`` without the random seed. ``-DIM=7``: with MinGW, also link ``oleaut32``; elsewhere it has no effect, the ImageMagick version is detected at compile time.
  * ``-DMAGICK_PKG_CONFIG=XXX``: Custom Magick++ pkg-config name (default ``Magick++``, which ImageMagick 6 and 7 both install): only needed to pick one of several ImageMagick installs, e.g. ``Magick++-6.Q16HDRI``
  * ``-DOFX_USE_OPENMP=OFF``: build without OpenMP (on macOS with Apple clang, OpenMP uses MacPorts' libomp). On Linux, with an ImageMagick built with OpenMP, a host that unloads ``Arena.ofx`` after a multi-threaded render may then crash, and the configure warns about it. The same can happen with a clang build that uses libomp against an ImageMagick that uses libgomp (not detected). Natron's builds use OpenMP.
  * ``-DOFX_CXX_STANDARD=20``: C++ standard (17 by default; ``ReadPDF`` is always built as C++20)
  * ``-DCMAKE_OSX_DEPLOYMENT_TARGET=XX``: the minimum macOS of the bundles; 14.0 by default, unless the ``MACOSX_DEPLOYMENT_TARGET`` environment variable or a toolchain file sets it
  * ``-DOFX_DEPLOY_BUNDLES=ON``: on macOS, copy the non-system libraries into the installed bundle (Release builds)
  * ``-DMINGW_STATIC=ON``: link MinGW bundles statically, for hosts other than Natron
  * ``-DHALDCLUT=ON``, ``-DOCL=ON``: also build ``HaldCLUT.ofx.bundle`` and ``OCL.ofx.bundle``, assembled in ``build/Plugins-HaldCLUT`` and ``build/Plugins-OCL``
  * ``-DBUNDLE_FONTS_CONF=ON``: Bundle fonts.conf *(If not using Natron and on Windows/macOS)*
  * ``-DOLD_POPPLER=ON``: poppler < 0.83
  * ``-DBUILD_TESTING=ON``: ``ctest`` loads the bundles and renders the plug-ins (the tests of ``tests/``); ``ctest -L functional`` and ``ctest -L regression`` run the tests of ``tests/functional`` and ``tests/regression``

### Tests

A test of a contract (every plug-in loads and renders, the readers' render windows, the ReadPSD layers) goes in ``tests/functional/<suite>/``; a test that reproduces a past bug goes in ``tests/regression/<suite>/``. Most tests are cases in a list: a line of the hostDemo lists (``hostdemo/*.txt``) or of a ``cases.cmake`` file. Each regression case names its issue in a comment; a functional list names the feature it tests, and its header gives the link.
The drivers that run the cases (``hostdemo.cmake``, ``reader_window.cmake``, ``reader_malformed.cmake``, ...) and the sample generator ``make_samples.cpp`` are in ``tests/common/``; the header of each driver describes its format and options.
A new test needs the label of its directory, set with ``set_tests_properties(<test> PROPERTIES LABELS functional)`` (or ``regression``) in ``CMakeLists.txt``, and the configure fails on a test without one: CI runs ``ctest -L functional`` and ``ctest -L regression`` as two steps, and both must pass.

### Natron's testing bundles

Natron's CI can test Natron with the ``Arena.ofx`` bundles of openfx-arena's [``natron_testing``](https://github.com/NatronGitHub/openfx-arena/releases/tag/natron_testing) pre-release, as it does with openfx-io's and openfx-misc's. They are built by [``natron-testing.yml``](.github/workflows/natron-testing.yml) every Saturday and on demand (not for pull requests), with Natron's prebuilt SDKs, as Natron's own packages are ([NatronGitHub/Natron#2156](https://github.com/NatronGitHub/Natron/issues/2156)). Only runs of master publish, and only the bundles whose tests passed:

| Stable asset | Platform | Built with |
|--------------|----------|------------|
| ``openfx-arena-build-rocky9-testing.zip`` | Linux x86_64 | Natron's Linux SDK, in a ``rockylinux/rockylinux:9`` container |
| ``openfx-arena-build-rocky9_aarch64-testing.zip`` | Linux aarch64 | the same |
| ``openfx-arena-build-windows_ucrt64-testing.zip`` | Windows x86-64 | MSYS2 UCRT64 and Natron's package repository |
| ``openfx-arena-build-macos-testing.zip`` | macOS arm64, 14.0 and later | Natron's macOS SDK |
| ``openfx-arena-build-macos_x86_64-testing.zip`` | macOS x86_64, 14.0 and later | the same |

Each build is also published as ``openfx-arena-master-<OS>-<arch>-<YYYYMMDD>-<sha>.zip``, with its tests log and build key, for 30 days (the two newest of each platform are kept). Each zip holds ``Arena.ofx.bundle``, with the libraries it needs and their licences in ``Contents/Resources/Licenses`` (``LIBRARIES.txt`` gives the package of each library), and a ``README.txt``. The macOS bundle has no OpenMP runtime: it uses the host's (Natron.app's ``Contents/Frameworks/libomp.dylib``, or MacPorts' ``/opt/local/lib/libomp/libomp.dylib``), so that all the plug-ins of a process share one, as on Linux with the system's libgomp. Unlike libgomp on Linux, libomp is not a macOS system library: a host without either can't load the bundle.

The workflow depends on these names and paths of Natron's, which it checks (a missing Linux or macOS SDK skips that build, with a notice):
- Linux: the newest ``natron-sdk-linux-<arch>-<hash>.tar.zst`` of the [``linux-sdk``](https://github.com/NatronGitHub/Natron/releases/tag/linux-sdk) release, unpacked to ``/opt/Natron-sdk``, with ``natron-sdk-setup.sh``, ``natron-sdk-env.sh``, ``natron-sdk.txt`` and ImageMagick 7 Q32 HDRI in ``magick7``; ``SYSTEM_LIBS_RE`` in ``tools/jenkins/build-Linux-installer.sh`` (the libraries left to the system);
- Windows: ``natron_package_repo-<version>.zip`` of the [``windows-mingw-package-repo``](https://github.com/NatronGitHub/Natron/releases/tag/windows-mingw-package-repo) release, at the version of ``tools/MINGW-packages/windows_pacman_repo_version.txt``, installed by ``install_natron_pacman_repo.sh``, and its ``natron_imagemagick`` package;
- macOS: the newest ``natron-sdk-macos-<arch>-<key>.tar.zst`` of the [``macos-sdk``](https://github.com/NatronGitHub/Natron/releases/tag/macos-sdk) release, restored into ``/opt/local`` by ``macos_sdk.sh``, with ImageMagick 7 in ``/opt/local/lib/ImageMagick7``.

On every platform, the licences of the bundled libraries are collected by Natron's ``collect_bundled_licenses.sh``, with its lists in ``tools/license`` (``bundled-libraries.txt`` and the texts of ``components``, shipped for the libraries that have no licence file of their own, such as those of Natron's Linux SDK). It runs with ``-s``: any warning fails the build (a library without any licence text, two copies of a library found by the lookup by name, a failed SPDX download, several installed versions of a package). The licence lists are pinned with ``NATRON_CI``, while the SDKs and MSYS2 packages roll forward: a new bundled library that has no licence file and isn't in Natron's ``bundled-libraries.txt`` fails its build until Natron lists it and ``NATRON_CI`` is bumped.

Natron's scripts (``sdk_release.sh``, ``macos_sdk.sh``, ``install_natron_pacman_repo.sh``, ``collect_bundled_licenses.sh``, the reusable ``weekly_key.yml`` that computes and records the build key and ``weekly_release.yml`` that publishes) are used at one Natron commit: when Natron changes one of the above, bump ``NATRON_CI`` and the ``uses:`` lines and ``script_ref``s of the ``key`` and ``publish`` jobs together.

## License

openfx-arena is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License version 2 (or later) as published by the Free Software Foundation.

Some plug-ins and functions are licensed under the GNU Lesser General Public License 2.1 (or later):

 * Audio/*
 * Text/RichText.h
 * Text/RichText.cpp
 * Text/RichTextOFX.cpp

The CorelDRAW sample of the tests, `tests/functional/readcdr/fdo65220-2.cdr`, comes from LibreOffice and is licensed under the Mozilla Public License 2.0 (`tests/functional/readcdr/MPL-2.0.txt`; its origin is in `PROVENANCE.md` there). It is test data only, not part of the plug-ins.
