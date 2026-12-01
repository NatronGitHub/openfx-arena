#!/bin/bash
# Copy the licences of the libraries of a testing bundle into it (natron-testing.yml), in the
# layout of openfx-io's testing bundles (its copy_bundled_licenses.sh, openfx-io#272): one
# directory per package in <licence directory>, and <licence directory>/LIBRARIES.txt,
# "<library> <package> <version>" lines.
#
#   natron_testing_licenses.sh <sources> <licence directory>
#
# <sources>: "<bundled library> <path it was copied from>" lines. The package of each library:
# - an RPM (Rocky Linux): its licence files (rpm -qL);
# - an MSYS2 package (pacman): PACKAGE-INFO.txt (pacman -Qi) and its share/licenses files, or, for
#   the packages that have none, the SPDX texts of the licences that pacman lists (spdx/<id>.txt);
# - a MacPorts port (Natron's macOS SDK): the licence files among its files (port contents), or,
#   for the ports that install none, PORT-INFO.txt (port info) and the SPDX texts of the licences
#   that port info lists;
# - a library of Natron's Linux SDK (below NATRON_SDK_HOME, e.g. /opt/Natron-sdk), which has no
#   licence file per library: "natron-sdk", with the licence texts of the components of Natron and
#   its SDK (the directory NATRON_SDK_LICENCES: Natron's tools/license/components) and the SDK's
#   natron-sdk.txt (its hash is the version), as openfx-io's copy_bundled_licenses.sh does.
# A library of no known package, or an RPM without licence files, is listed as "none", with a
# warning; an MSYS2 package or MacPorts port without any licence text keeps its name (and its
# PACKAGE-INFO.txt or PORT-INFO.txt), with a warning; one whose licences have SPDX texts gets a
# notice. Nothing fails.
set -euo pipefail

sources=$1
licdir=$2
# the licence texts of https://github.com/spdx/license-list-data, at a pinned release (as openfx-io)
SPDX_LICENSE_LIST=v3.29.0
spdx_url=https://raw.githubusercontent.com/spdx/license-list-data/$SPDX_LICENSE_LIST/text
# Natron's Linux SDK (see above): both or neither
NATRON_SDK_HOME=${NATRON_SDK_HOME:-}
NATRON_SDK_LICENCES=${NATRON_SDK_LICENCES:-}
# (bash 3.2, macOS' /bin/bash: no associative arrays, no ${x,,})
# pacman's legacy licence names (as openfx-io's copy_bundled_licenses.sh)
legacy_spdx() {
    case $1 in
    Apache) echo Apache-2.0 ;;
    LGPL3) echo LGPL-3.0-or-later ;;
    LGPL) echo LGPL-2.0-or-later ;;
    GPL) echo GPL-2.0-or-later ;;
    esac
}
# the SPDX ids of the licences in pacman -Qi's output $1 (pacman separates them with two spaces)
pacman_spdx_ids() {
    sed -n 's/^Licenses *: //p' <<< "$1" | awk -F'  ' '{for (i = 1; i <= NF; i++) print $i}' |
        while IFS= read -r entry; do
            case $entry in
            spdx:*)
                grep -oE '[A-Za-z0-9.+-]+' <<< "${entry#spdx:}" | grep -vxE 'AND|OR|WITH' || true
                ;;
            *) legacy_spdx "$entry" ;;
            esac
        done | sort -u
}
# the SPDX ids of MacPorts' licence names $1 ("port info --line --license": "MIT", "GPL-2+",
# "{LGPL-2.1+ MPL-1.1}"...); spdx_texts skips the names that SPDX doesn't have
port_spdx_ids() {
    tr -d '{}' <<< "$1" | tr ' ' '\n' | while read -r name; do
        case $name in
        '') ;;
        AGPL-* | GPL-* | LGPL-* | GFDL-*)
            v=${name#*-} later=-only
            case $v in *+) v=${v%+} later=-or-later ;; esac
            case $v in *.*) ;; *) v=$v.0 ;; esac
            echo "${name%%-*}-$v$later"
            ;;
        # (no version: as pacman's legacy names)
        GPL | LGPL) legacy_spdx "$name" ;;
        Apache-2 | Apache-2+) echo Apache-2.0 ;;
        MPL-2 | MPL-2+) echo MPL-2.0 ;;
        Boost-1) echo BSL-1.0 ;;
        BSD) echo BSD-3-Clause ;;
        zlib) echo Zlib ;;
        libpng) echo Libpng ;;
        PSF) echo PSF-2.0 ;;
        *) echo "${name%+}" ;;
        esac
    done | sort -u
}
# copy the SPDX texts of the ids $1 into $licdir/spdx; print the paths of those that SPDX has
spdx_texts() {
    local id
    for id in $1; do
        mkdir -p "$licdir/spdx"
        [ -f "$licdir/spdx/$id.txt" ] ||
            curl -fsSL --retry 3 -o "$licdir/spdx/$id.txt" "$spdx_url/$id.txt" ||
            rm -f "$licdir/spdx/$id.txt"
        [ ! -f "$licdir/spdx/$id.txt" ] || printf 'spdx/%s.txt ' "$id"
    done
}
# copy the files $2 (one per line) into $licdir/$1, but those that are not on disk
copy_files() {
    local f
    mkdir -p "$licdir/$1"
    while IFS= read -r f; do [ ! -f "$f" ] || cp "$f" "$licdir/$1/"; done <<< "$2"
}

sdk_version=
if [ -n "$NATRON_SDK_HOME$NATRON_SDK_LICENCES" ]; then
    [ -f "$NATRON_SDK_HOME/natron-sdk.txt" ] ||
        { echo "Error: NATRON_SDK_HOME ($NATRON_SDK_HOME) has no natron-sdk.txt"; exit 1; }
    [ -n "$(find "$NATRON_SDK_LICENCES" -type f 2> /dev/null | head -1)" ] ||
        { echo "Error: NATRON_SDK_LICENCES ($NATRON_SDK_LICENCES) has no licence file"; exit 1; }
    sdk_version=$(sed -n 's/^hash //p' "$NATRON_SDK_HOME/natron-sdk.txt")
    sdk_version=${sdk_version:--}
fi

mkdir -p "$licdir"
index=$licdir/LIBRARIES.txt
: > "$index"
missing=''

while read -r lib src; do
    if command -v rpm > /dev/null && pkg=$(rpm -qf --qf '%{NAME}\n' "$src" 2> /dev/null); then
        version=$(rpm -q --qf '%{VERSION}-%{RELEASE}\n' "$pkg" | head -1)
        if [ ! -d "$licdir/$pkg" ]; then
            # (the files of a package's rpm -qL that are on disk)
            files=$(rpm -qL "$pkg" | while IFS= read -r f; do [ ! -f "$f" ] || echo "$f"; done)
            if [ -n "$files" ]; then
                copy_files "$pkg" "$files"
            else
                pkg=none
                missing="$missing $lib"
            fi
        fi
    elif command -v pacman > /dev/null && owner=$(pacman -Qo "$src" 2> /dev/null); then
        read -r pkg version <<< "${owner##* is owned by }"
        if [ ! -d "$licdir/$pkg" ]; then
            mkdir "$licdir/$pkg"
            info=$(pacman -Qi "$pkg")
            echo "$info" > "$licdir/$pkg/PACKAGE-INFO.txt"
            files=$(pacman -Qlq "$pkg" | grep '/share/licenses/.*[^/]$' || true)
            if [ -n "$files" ]; then
                while read -r f; do
                    rel=${f#*/share/licenses/}
                    mkdir -p "$licdir/$pkg/$(dirname "$rel")"
                    [ ! -f "$f" ] || cp "$f" "$licdir/$pkg/$rel"
                done <<< "$files"
            else
                # (a "custom" licence, e.g. libvorbis's, has no SPDX text)
                texts=$(spdx_texts "$(pacman_spdx_ids "$info")")
                # (a notice when the SPDX texts stand in for the licence files, a warning when
                # there is no licence text at all)
                level=notice
                [ -n "$texts" ] || level=warning
                printf '::%s::MSYS2 package %s (%s) has no licence file: the SPDX texts %s\n' \
                    "$level" "$pkg" "$lib" "${texts:-(none)}"
                echo "Licence texts (SPDX): ${texts:-none}" >> "$licdir/$pkg/PACKAGE-INFO.txt"
            fi
        fi
    # (the port of the file, not of a symlink to it: /opt/local/lib/libcrypto.3.dylib belongs to
    # the openssl stub, its target in /opt/local/libexec/openssl3 to openssl3; readlink -f: macOS
    # 12.3 and later)
    elif command -v port > /dev/null &&
        pkg=$(port provides "$(readlink -f "$src" 2> /dev/null || echo "$src")" 2> /dev/null |
            sed -n 's/.* is provided by: *//p') &&
        [ -n "$pkg" ]; then
        version=$(port -q installed "$pkg" | awk '/(active)/ {print $2}' | head -1)
        if [ ! -d "$licdir/$pkg" ]; then
            files=$(port -q contents "$pkg" | sed 's/^ *//' |
                grep -iE '/(COPYING|LICEN[CS]E)[^/]*$' || true)
            if [ -n "$files" ]; then
                copy_files "$pkg" "$files"
            else
                mkdir "$licdir/$pkg"
                licences=$(port -q info --line --license "$pkg")
                port info "$pkg" > "$licdir/$pkg/PORT-INFO.txt"
                texts=$(spdx_texts "$(port_spdx_ids "$licences")")
                level=notice
                [ -n "$texts" ] || level=warning
                printf '::%s::MacPorts port %s (%s) installs no licence file (%s): %s\n' \
                    "$level" "$pkg" "$lib" "$licences" "the SPDX texts ${texts:-(none)}"
                echo "Licence texts (SPDX): ${texts:-none}" >> "$licdir/$pkg/PORT-INFO.txt"
            fi
        fi
    elif [ -n "$NATRON_SDK_HOME" ] && [[ $src == "$NATRON_SDK_HOME"/* ]]; then
        pkg=natron-sdk
        version=$sdk_version
        if [ ! -d "$licdir/$pkg" ]; then
            mkdir "$licdir/$pkg"
            cp -R "$NATRON_SDK_LICENCES/." "$licdir/$pkg/"
            cp "$NATRON_SDK_HOME/natron-sdk.txt" "$licdir/$pkg/"
        fi
    else
        pkg=none
        version=-
        missing="$missing $lib"
    fi
    echo "$lib $pkg $version" >> "$index"
    echo "$lib: $src, from $pkg $version"
done < "$sources"
if [ -n "$missing" ]; then
    echo "::warning::no licence file for:$missing (LIBRARIES.txt: none)"
fi
