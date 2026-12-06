/*
 * openfx-arena <https://github.com/NatronGitHub/openfx-arena>,
 * Copyright (C) 2016 INRIA
 *
 * openfx-arena is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as published
 * by the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-arena is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-arena.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
*/

// Reading a file at a UTF-8 path (#352): an owning FILE handle and the read of a whole file. Only
// the C library and SupportExt's ofxsFileOpen (the FILEOPEN component), so that Text, ReadPSD and
// OCL can use it without the readers' libraries (ReadHandles.h).

#ifndef Arena_ReadFile_h
#define Arena_ReadFile_h

#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>

#include "ofxsFileOpen.h" // OFX::fopen_utf8

namespace Arena {

// a FILE opened with OFX::fopen_utf8 (ReadPSD, readFileUtf8())
struct FileDeleter { void operator()(std::FILE* p) const { if (p) { std::fclose(p); } } };
using FilePtr = std::unique_ptr<std::FILE, FileDeleter>;

// The contents of the file at path, in mode "rb", or "r" for a text file (Windows then converts
// CRLF to LF, as std::ifstream did). OFX file params are UTF-8, and on Windows the narrow C and C++
// file APIs take the ANSI code page unless the host set a UTF-8 locale: fopen_utf8 opens the
// UTF-8 path on every platform (#352) (Text's files, ReadCDR, OCL's kernels). False if it can't be
// opened or read.
inline bool
readFileUtf8(const std::string& path, const char* mode, std::string* contents)
{
    const FilePtr f(OFX::fopen_utf8(path.c_str(), mode));
    if (!f) {
        return false;
    }
    contents->clear();
    char buf[16384];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f.get())) > 0) {
        contents->append(buf, n);
    }
    return !std::ferror(f.get());
}

} // namespace Arena

#endif // Arena_ReadFile_h
