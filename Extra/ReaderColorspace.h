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


// The name of the sRGB colorspace in the OCIO config, for the readers' guessParamsFromFilename()
// (the Extra and Magick readers).

#ifndef Arena_ReaderColorspace_h
#define Arena_ReaderColorspace_h

#include <string>

#include "GenericOCIO.h"

namespace Arena {

#ifdef OFX_IO_USING_OCIO
// The config's own name of the first of the colorspaces that IOSupport tries for a default of
// "sRGB" (GenericOCIO.cpp's colorSpaceName()) that the config has, or "" if it has none, and then
// the reader keeps the default it was given. A colorspace that the config lacks makes the reader
// fail ("Color space 'sRGB' could not be found"), and Natron 2.6's config has "sRGB D65", not
// "sRGB". OCIO's getColorSpace() also takes aliases and roles, in any case.
inline std::string
srgbColorspaceName(const OFX::IO::GenericOCIO& ocio)
{
    static constexpr const char* names[] = {
        "sRGB", // nuke-default, blender
        "sRGB D65", // natron, blender-cycles
        "sRGB (D60 sim.)", // aces 1.0.0
        "out_srgbd60sim", // aces 1.0.0
        "rrt_Gamma2.2", // aces 0.7.1
        "rrt_srgb", // aces 0.1.1
        "srgb8", // spi-vfx
        "vd16", // spi-anim
        "VD16", // blender
    };
    const OCIO_NAMESPACE::ConstConfigRcPtr config = ocio.getConfig();
    if (!config) {
        return std::string();
    }
    for (const char* name : names) {
        if (OCIO_NAMESPACE::ConstColorSpaceRcPtr cs = config->getColorSpace(name)) {
            return cs->getName();
        }
    }

    return std::string();
}
#endif

} // namespace Arena

#endif // Arena_ReaderColorspace_h
