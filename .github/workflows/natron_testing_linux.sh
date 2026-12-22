#!/bin/bash
# Build, test and bundle Arena.ofx with Natron's Linux SDK (natron-testing.yml), in a
# rockylinux/rockylinux:9 container where Natron's natron-sdk-setup.sh has installed the system
# packages of the SDK image, under ". /opt/Natron-sdk/natron-sdk-env.sh" and
# "scl enable gcc-toolset-14", from the source tree:
#
#   natron_testing_linux.sh <Natron checkout at NATRON_CI> <tests log>
#
# The bundle is self-contained: install/OFX/Plugins/Arena.ofx.bundle/Libraries gets every library
# that Arena.ofx needs, except the system libraries that Natron's Linux packages never bundle
# (SYSTEM_LIBS_RE, read from the single-quoted SYSTEM_LIBS_RE='...' line of the checkout's
# tools/jenkins/build-Linux-installer.sh: glibc, the GCC runtime, OpenGL, the desktop
# libraries...), as Natron's installPlugin does, and Contents/Resources/Licenses their licences
# (the checkout's collect_bundled_licenses.sh, strict) and Arena's; no LGPL library may be linked
# statically (the checkout's check-static-lgpl.sh, run before stripping).
# openfx's linuxCheckBundle.sh then checks it strictly (every other library bundled, rpaths, EL9
# symbol versions).
set -euo pipefail

natron=$1
log=$2

# Natron's ImageMagick 7 (Q32 HDRI) for openfx-arena, which natron-sdk-env.sh leaves out:
# $SDK_HOME/magick7 (common.sh, MAGICK7_PREFIX), as build-plugins.sh uses it
magick=/opt/Natron-sdk/magick7
export PKG_CONFIG_PATH="$magick/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export LD_LIBRARY_PATH="$magick/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
libname=$(pkg-config --variable=libname Magick++)
echo "Magick++ $(pkg-config --modversion Magick++) ($libname," \
    "$(pkg-config --variable=prefix Magick++))"
case $(pkg-config --modversion Magick++):$libname in
7.*:*Q32HDRI*) ;;
*) echo "Error: not Natron's ImageMagick 7 Q32 HDRI"; exit 1 ;;
esac
c++ --version | head -1
cmake --version | head -1
# the SDK's ninja ($SDK_HOME/bin)
ninja --version

# readpsd_layers: the system python3, which has NumPy (the SDK's python3, first on the PATH, has
# not), and the SDK's magick
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DIM=7 -DAUDIO=ON \
    -DARENA_PYTHON3=/usr/bin/python3 -DARENA_MAGICK_TOOL="$magick/bin/magick" \
    -DARENA_REQUIRE_READPSD_LAYERS=ON -DCMAKE_INSTALL_PREFIX="$PWD/install"
cmake --build build --parallel "$(nproc)"
cmake --install build

# both kinds of tests, each to the end, as in platforms.yml
rc=0
for label in functional regression; do
    ctest --test-dir build -V --output-on-failure --no-tests=error -L "$label" 2>&1 |
        tee -a "$log" || rc=1
done
[ "$rc" = 0 ] || { echo "Error: the tests failed"; exit 1; }

bundle=install/OFX/Plugins/Arena.ofx.bundle
ofx=$(echo "$bundle"/Contents/Linux-*/Arena.ofx)
test -f "$ofx"
installer=$natron/tools/jenkins/build-Linux-installer.sh
SYSTEM_LIBS_RE=$(sed -n "s/^SYSTEM_LIBS_RE='\(.*\)'$/\1/p" "$installer")
[ -n "$SYSTEM_LIBS_RE" ] || { echo "Error: no SYSTEM_LIBS_RE in $installer"; exit 1; }
mkdir -p "$bundle/Libraries"
: > sources.txt
system_libs=''
# "<soname> => <path> (<address>)": ldd lists the dependencies of the dependencies too
ldd "$ofx" > ldd.txt
cat ldd.txt
if grep 'not found' ldd.txt; then exit 1; fi
while read -r soname _ path _; do
    if [[ $soname =~ $SYSTEM_LIBS_RE ]]; then
        system_libs="$system_libs $soname"
    else
        cp -L "$path" "$bundle/Libraries/$soname"
        echo "$soname $path" >> sources.txt
    fi
done < <(awk '$2 == "=>" && $3 ~ /^\//' ldd.txt)
# the licences of the bundled libraries (-f: the SDK's ImageMagick 7 is in magick7/lib, where
# the lookup by name doesn't look; -s: any warning fails the job, see README.md), and Arena's
bash "$natron/.github/workflows/collect_bundled_licenses.sh" -s -f sources.txt linux "$bundle" /opt/Natron-sdk
licdir=$bundle/Contents/Resources/Licenses
mkdir -p "$licdir/openfx-arena"
cp COPYING "$licdir/openfx-arena/"
chmod 755 "$bundle"/Libraries/*
# no LGPL library linked statically (Natron's check-static-lgpl.sh, as its installers run it):
# before stripping, while the binaries still have their symbol tables
bash "$natron/tools/license/check-static-lgpl.sh" "$bundle"
strip -s "$bundle"/Libraries/*
# shellcheck disable=SC2016 # $ORIGIN is for the dynamic loader
for f in "$bundle"/Libraries/*; do patchelf --set-rpath '$ORIGIN' "$f"; done
# shellcheck disable=SC2016
patchelf --set-rpath '$ORIGIN/../../Libraries' "$ofx"
echo "Bundled: $(cd "$bundle/Libraries" && echo *)"
echo "From the system:$system_libs"
check=$(sed -n 's/^OFX_LINUX_CHECK_BUNDLE:FILEPATH=//p' build/CMakeCache.txt)
test -x "$check"
# the desktop libraries of SYSTEM_LIBS_RE are system libraries too (linuxCheckBundle.sh already
# knows the others)
OFX_ABI_SYSTEM_LIBS="$system_libs" "$check" -v install/OFX/Plugins
