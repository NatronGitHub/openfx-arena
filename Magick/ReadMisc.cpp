/*
 * openfx-arena <https://github.com/rodlie/openfx-arena>,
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

#include "MagickCommon.h"
#include "PackedImage.h"

#include <iostream>
#include <stdint.h>
#include "GenericReader.h"
#include "GenericOCIO.h"
#include "ofxsMacros.h"
#include "ofxsImageEffect.h"

#define kPluginName "ReadMisc"
#define kPluginGrouping "Image/Readers"
#define kPluginIdentifier "fr.inria.openfx.ReadMisc"
#define kPluginVersionMajor 1
#define kPluginVersionMinor 3
#define kPluginEvaluation 80 // less than ReadOIIO (91), more than ReadFFmpeg (0)

#define kSupportsRGBA true
#define kSupportsRGB false
#define kSupportsXY false
#define kSupportsAlpha false
#define kSupportsTiles false
#define kIsMultiPlanar false

using namespace OFX;
using namespace OFX::IO;

#ifdef OFX_IO_USING_OCIO
namespace OCIO = OCIO_NAMESPACE;
#endif

OFXS_NAMESPACE_ANONYMOUS_ENTER

class ReadMiscPlugin : public GenericReaderPlugin
{
public:
    ReadMiscPlugin(OfxImageEffectHandle handle, const std::vector<std::string>& extensions);
    virtual ~ReadMiscPlugin();
private:
    virtual bool isVideoStream(const std::string& /*filename*/) OVERRIDE FINAL { return false; }
    virtual void decode(const std::string& filename, OfxTime time, int view, const OfxRectI& renderWindow, const OfxPointD& renderScale, float *pixelData, const OfxRectI& bounds, OFX::PixelComponentEnum pixelComponents, int pixelComponentCount, int rowBytes) OVERRIDE FINAL;
    virtual bool getFrameBounds(const std::string& filename, OfxTime time, int view, OfxRectI *bounds, OfxRectI* format, double *par, std::string *error, int *tile_width, int *tile_height) OVERRIDE FINAL;
    virtual bool guessParamsFromFilename(const std::string& filename, std::string *colorspace, OFX::PreMultiplicationEnum *filePremult, OFX::PixelComponentEnum *components, int *componentCount) OVERRIDE FINAL;
};

// Read (or ping) the file into image. Return false, with the message in *error, on an
// ImageMagick error (#276), and for no file or an empty image (#129). Magick++ throws warnings
// after the image was read: keep it (#280).
static bool
magickReadImage(Magick::Image& image, const std::string& filename, bool ping, std::string* error)
{
    assert(error);
    if (!filename.empty()) {
        try {
            if (ping) {
                image.ping(filename);
            } else {
                image.read(filename);
            }
        }
        catch(const Magick::Warning &warning) {
            #ifdef DEBUG
            std::cout << warning.what() << std::endl;
            #endif
        }
        catch(const Magick::Exception &e) {
            *error = std::string("Unable to read image: ") + e.what();
            return false;
        }
    }
    if (image.columns() == 0 || image.rows() == 0) {
        *error = "Unable to read image";
        return false;
    }
    return true;
}

ReadMiscPlugin::ReadMiscPlugin(OfxImageEffectHandle handle, const std::vector<std::string>& extensions)
: GenericReaderPlugin(handle, extensions, kSupportsRGBA, kSupportsRGB, kSupportsXY, kSupportsAlpha, kSupportsTiles, kIsMultiPlanar)
{
    magickInitialize();
}

ReadMiscPlugin::~ReadMiscPlugin()
{
}

void
ReadMiscPlugin::decode(const std::string& filename,
                      OfxTime /*time*/,
                      int /*view*/,
                      const OfxRectI& renderWindow,
                      const OfxPointD& renderScale,
                      float *pixelData,
                      const OfxRectI& bounds,
                      OFX::PixelComponentEnum /*pixelComponents*/,
                      int /*pixelComponentCount*/,
                      int rowBytes)
{
    assert(renderScale.x == 1. && renderScale.y == 1.);
    unused(renderScale);
    #ifdef DEBUG
    std::cout << "decode ..." << std::endl;
    #endif

    MagickThreads threads;
    Magick::Image image;
    try {
        image.backgroundColor("none"); // must be set to avoid bg
    }
    catch(Magick::Warning &warning) { // ignore since warns interupt render
        #ifdef DEBUG
        std::cout << warning.what() << std::endl;
        #endif
        image.backgroundColor("none"); // must be set to avoid bg
    }
    std::string error;
    if (!magickReadImage(image, filename, false, &error)) {
        setPersistentMessage(OFX::Message::eMessageError, "", error);
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
    }
    // No alpha in the file: force an opaque alpha channel. Some coders
    // (e.g. PCX in ImageMagick 6) fill the canvas with backgroundColor
    // ("none", transparent) and do not write alpha when the image has none,
    // so exporting "A" gave 0 and GenericReader's premultiplication made the
    // image black (#14).
#if MagickLibVersion >= 0x700
    if (!image.alpha()) {
        image.alpha(true);
    }
#else
    if (!image.matte()) {
        image.matte(true);
    }
#endif
    image.flip();
    // the frame bounds are (0,0,columns,rows), so after flip() the pixel (x,y) of the
    // Magick image is the OFX pixel (x,y). pixelData has the given bounds and rowBytes.
    PackedImage::PackedDst dstPixels(pixelData, bounds, rowBytes, 4, renderWindow);
    image.write(renderWindow.x1,renderWindow.y1,renderWindow.x2 - renderWindow.x1,renderWindow.y2 - renderWindow.y1,"RGBA",Magick::FloatPixel,dstPixels.data());
    dstPixels.commit();
}

bool ReadMiscPlugin::getFrameBounds(const std::string& filename,
                                    OfxTime /*time*/,
                                    int /*view*/,
                                    OfxRectI *bounds,
                                    OfxRectI* format,
                                    double *par,
                                    std::string* error,int *tile_width, int *tile_height)
{
#ifdef DEBUG
    std::cout << "getFrameBounds ..." << std::endl;
    #endif

    MagickThreads threads;
    Magick::Image image;
    // GenericReader reports the error; on false, it doesn't use the bounds (#129)
    std::string message;
    if (!magickReadImage(image, filename, true, &message)) {
        if (error) {
            *error = message;
        }
        return false;
    }
    bounds->x1 = 0;
    bounds->x2 = image.columns();
    bounds->y1 = 0;
    bounds->y2 = image.rows();
    *format = *bounds;
    *par = 1.0;
    *tile_width = *tile_height = 0;
    return true;
}

bool ReadMiscPlugin::guessParamsFromFilename(const std::string& /*newFile*/,
                                       std::string *colorspace,
                                       OFX::PreMultiplicationEnum *filePremult,
                                       OFX::PixelComponentEnum *components,
                                       int *componentCount)
{
    assert(colorspace && filePremult && components && componentCount);
# ifdef OFX_IO_USING_OCIO
    // the name that a menu edit saves for sRGB (e.g. "sRGB D65" in Natron's config, color_picking in nuke-default);
    // the reader keeps its default if the config has none
    const std::string srgb = _ocio->colorspaceNameInConfig("sRGB");
    if ( _ocio->hasColorspace( srgb.c_str() ) ) {
        *colorspace = srgb;
    }
# endif
    int startingTime = getStartingTime();
    std::string filename;
    OfxStatus st = getFilenameAtTime(startingTime, &filename);
    if ( st != kOfxStatOK || filename.empty() ) {
        return false;
    }

    MagickThreads threads;
    Magick::Image image;
    std::string error;
    if (!magickReadImage(image, filename, true, &error)) {
        // GenericReader expects false "in case of error" (GenericReader.h), not an exception:
        // report the error, instead of failing the host's action without a message (#276)
        setPersistentMessage(OFX::Message::eMessageError, "", error);
        return false;
    }

    *components = OFX::ePixelComponentRGBA;
    *filePremult = OFX::eImageUnPreMultiplied;

    return true;
}

using namespace OFX;

mDeclareReaderPluginFactory(ReadMiscPluginFactory, {}, false);

void
ReadMiscPluginFactory::load()
{
    _extensions.clear();
    // bmp: ReadOIIO denies it (OpenImageIO misreads Natron-Tests' TestImageBMP) and ReadFFmpeg's
    // denylist removes it, so ReadMisc reads it
    _extensions.push_back("bmp");
    // PCX was disabled in 2021 (READMISC_LEGACY, #14) because it was read as
    // black; the cause (transparent alpha, see decode()) is fixed.
    _extensions.push_back("pcx");
    _extensions.push_back("xpm");
    //_extensions.push_back("gif"); // may be animated: ReadFFmpeg reads it (ReadOIIO denies it too)
    _extensions.push_back("miff");
}

/** @brief The basic describe function, passed a plugin descriptor */
void ReadMiscPluginFactory::describe(OFX::ImageEffectDescriptor &desc)
{
    GenericReaderDescribe(desc, _extensions, kPluginEvaluation, kSupportsTiles, false);
    desc.setLabel(kPluginName);

    desc.setPluginDescription("Read various image formats supported by ImageMagick.");
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
void ReadMiscPluginFactory::describeInContext(OFX::ImageEffectDescriptor &desc, ContextEnum context)
{
    PageParamDescriptor *page = GenericReaderDescribeInContextBegin(desc, context, isVideoStreamPlugin(), kSupportsRGBA, kSupportsRGB, kSupportsXY,kSupportsAlpha, kSupportsTiles, true);
    GenericReaderDescribeInContextEnd(desc, context, page, "reference", "scene_linear");
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
ImageEffect* ReadMiscPluginFactory::createInstance(OfxImageEffectHandle handle,
                                     ContextEnum /*context*/)
{
    ReadMiscPlugin* ret =  new ReadMiscPlugin(handle, _extensions);
    ret->restoreStateFromParams();
    return ret;
}

static ReadMiscPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
