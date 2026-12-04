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

// Owning handles for the C objects of the readers (#132, #185), so that they are released on every
// path, including the throws of the OFX Support library. The deleters accept NULL. Also the size
// conversion and the cairo surface copy of the vector readers, and the read of a file at a UTF-8
// path.

#ifndef Arena_ReadHandles_h
#define Arena_ReadHandles_h

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include <cairo.h>
#include <glib-object.h>
#include <zip.h>

#include "IOUtility.h" // OFX::IO::intToFloat
#include "ofxsFileOpen.h" // OFX::fopen_utf8
#include "PackedImage.h"

namespace Arena {

// malloc'ed memory, e.g. lodepng's output (ReadKrita, OpenRaster)
struct FreeDeleter { void operator()(void* p) const { std::free(p); } };
template<typename T> using MallocPtr = std::unique_ptr<T, FreeDeleter>;

// ReadSVG, ReadCDR, ReadPDF
struct CairoDeleter
{
    void operator()(cairo_t* p) const { if (p) { cairo_destroy(p); } }
    void operator()(cairo_surface_t* p) const { if (p) { cairo_surface_destroy(p); } }
};
using CairoPtr = std::unique_ptr<cairo_t, CairoDeleter>;
using CairoSurfacePtr = std::unique_ptr<cairo_surface_t, CairoDeleter>;

// a GObject with a reference that we own, e.g. GObjectPtr<RsvgHandle>; the GError that a failed
// call sets (ReadSVG, ReadCDR, ReadPDF)
struct GObjectDeleter { void operator()(gpointer p) const { if (p) { g_object_unref(p); } } };
template<typename T> using GObjectPtr = std::unique_ptr<T, GObjectDeleter>;
struct GErrorDeleter { void operator()(GError* p) const { if (p) { g_error_free(p); } } };
using GErrorPtr = std::unique_ptr<GError, GErrorDeleter>;

// a zip archive opened ZIP_RDONLY (discarded: there is nothing to write back), and an entry of it
// (ReadKrita, OpenRaster)
struct ZipDeleter
{
    void operator()(zip_t* p) const { if (p) { zip_discard(p); } }
    void operator()(zip_file_t* p) const { if (p) { zip_fclose(p); } }
};
using ZipPtr = std::unique_ptr<zip_t, ZipDeleter>;
using ZipFilePtr = std::unique_ptr<zip_file_t, ZipDeleter>;

// a FILE opened with OFX::fopen_utf8 (ReadPSD, readFileUtf8())
struct FileDeleter { void operator()(std::FILE* p) const { if (p) { std::fclose(p); } } };
using FilePtr = std::unique_ptr<std::FILE, FileDeleter>;

// The contents of the file at path, in mode "rb", or "r" for a text file (Windows then converts
// CRLF to LF, as std::ifstream did). OFX file params are UTF-8, and on Windows the narrow C and C++
// file APIs take the ANSI code page unless the host set a UTF-8 locale: fopen_utf8 opens the
// UTF-8 path on every platform (#352) (Text's files, ReadCDR). False if it can't be opened or read.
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

// A size in pixels computed in double from the file (ReadSVG, ReadPDF, ReadCDR), as an int,
// truncated; 0, which the readers report as an error, if it is NaN or outside [0, 32767] (cairo's
// limit): the conversion of a double outside of the int range is undefined (#158).
inline int
toPixels(double v)
{
    return (v >= 0. && v <= 32767.) ? static_cast<int>(v) : 0;
}

// Copies the window copied of surface, a CAIRO_FORMAT_ARGB32 image surface that covers the image
// (0, 0, width, height) top-down, to the RGBA float pixelData (bounds, rowBytes) (ReadSVG, ReadCDR,
// ReadPDF): the OFX row y is the surface row height - 1 - y. copied is the window that
// GenericReaderPlugin::clipToFile() returned for that image, so it is inside the surface. The cairo
// data is premultiplied, and is copied as is.
inline void
copyCairoSurface(cairo_surface_t* surface, const OfxRectI& copied, float* pixelData, const OfxRectI& bounds, int rowBytes)
{
    assert(cairo_image_surface_get_format(surface) == CAIRO_FORMAT_ARGB32);
    cairo_surface_flush(surface);
    const unsigned char* const cdata = cairo_image_surface_get_data(surface);
    const int height = cairo_image_surface_get_height(surface);
    const int cstride = cairo_image_surface_get_stride(surface);
    for (int y = copied.y1; y < copied.y2; ++y) {
        // size_t: the offset may not fit in an int (#158)
        const unsigned char* src = cdata + static_cast<std::size_t>(height - 1 - y) * cstride + static_cast<std::size_t>(copied.x1) * 4;
        float* dst = PackedImage::pixelAddress(pixelData, bounds, rowBytes, 4, copied.x1, y);
        for (int x = copied.x1; x < copied.x2; ++x) {
            // each pixel is a native-endian 32-bit ARGB: B, G, R, A bytes on a little-endian CPU
            // v / 255.f, as GenericReader (and the old ReadSVG); v * (1.f / 255) differs by 1 ulp
            dst[0] = OFX::IO::intToFloat<256>(src[2]);
            dst[1] = OFX::IO::intToFloat<256>(src[1]);
            dst[2] = OFX::IO::intToFloat<256>(src[0]);
            dst[3] = OFX::IO::intToFloat<256>(src[3]);
            dst += 4;
            src += 4;
        }
    }
}

} // namespace Arena

#endif // Arena_ReadHandles_h
