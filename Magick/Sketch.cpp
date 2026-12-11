/*
 * This file is part of openfx-arena <https://github.com/olear/openfx-arena>,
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

#include "ofxsMacros.h"
#include "ofxsImageEffect.h"
#include <iostream>
#include <stdint.h>
#include <cmath>

#define kPluginName "SketchOFX"
#define kPluginGrouping "Extra/Filter"
#define kPluginIdentifier "net.fxarena.openfx.Sketch"
#define kPluginVersionMajor 3 // 3: unpremultiply the source before ImageMagick (see PackedImage::PackedSrc)
#define kPluginVersionMinor 0

// the seed of the sketch's noise at frame 0 (see render())
#define kSketchSeed 1u

#define kParamRadius "radius"
#define kParamRadiusLabel "Radius"
#define kParamRadiusHint "Adjust radius"
#define kParamRadiusDefault 1

#define kParamSigma "sigma"
#define kParamSigmaLabel "Sigma"
#define kParamSigmaHint "Adjust sigma"
#define kParamSigmaDefault 0

#define kParamAngle "angle"
#define kParamAngleLabel "Angle"
#define kParamAngleHint "Adjust angle"
#define kParamAngleDefault 0

#define kSupportsTiles 0
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe
#define kHostFrameThreading false

#define kParamOpenMPDefault false
#define kParamOpenMPHintSketch "Kept for old projects, and ignored: Sketch never raises ImageMagick's thread limit (usually one thread), since its seeded noise depends on the thread count, unless the MAGICK_THREAD_LIMIT environment variable is set."

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

class SketchPlugin : public MagickFilterEffect
{
public:
    SketchPlugin(OfxImageEffectHandle handle, bool unpremultSrc);
    virtual ~SketchPlugin();
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
private:
    bool unpremultSrc_; // false in versions released before the premultiplication fix
    OFX::Clip *dstClip_;
    OFX::Clip *srcClip_;
    OFX::DoubleParam *radius_;
    OFX::DoubleParam *sigma_;
    OFX::DoubleParam *angle_;
};

SketchPlugin::SketchPlugin(OfxImageEffectHandle handle, bool unpremultSrc)
: MagickFilterEffect(handle)
, unpremultSrc_(unpremultSrc)
, dstClip_(NULL)
, srcClip_(NULL)
, radius_(NULL)
, sigma_(NULL)
, angle_(NULL)
{
    dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
    assert(dstClip_ && dstClip_->getPixelComponents() == OFX::ePixelComponentRGBA);
    srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
    assert(magickSourceIsRGBA(srcClip_));

    radius_ = fetchDoubleParam(kParamRadius);
    sigma_ = fetchDoubleParam(kParamSigma);
    angle_ = fetchDoubleParam(kParamAngle);

    assert(radius_ && sigma_ && angle_);
}

SketchPlugin::~SketchPlugin()
{
}

void SketchPlugin::render(const OFX::RenderArguments &args)
{
    // never raise the limit (as Texture): with a seed, IM7 makes the sketch's noise on up to the
    // thread limit (one thread per 512K pixels; IM6 on one thread), and every thread restarts the
    // same random sequence, so the noise depends on the thread count. At the default limit of one
    // thread, a frame renders the same every time; not with MAGICK_THREAD_LIMIT above 1, or while
    // another ImageMagick call holds a raised limit (see MagickThreads).
    MagickThreads threads;
    // render scale
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    // get src clip
    if (!srcClip_) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }
    assert(srcClip_);
    OFX::auto_ptr<const OFX::Image> srcImg(srcClip_->fetchImage(args.time));
    OfxRectI srcRod,srcBounds;
    if (srcImg.get()) {
        srcRod = srcImg->getRegionOfDefinition();
        srcBounds = srcImg->getBounds();
        checkBadRenderScaleOrField(srcImg, args);
    } else {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }

    // get dest clip
    if (!dstClip_) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }
    assert(dstClip_);
    OFX::auto_ptr<OFX::Image> dstImg(dstClip_->fetchImage(args.time));
    if (!dstImg.get()) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }
    checkBadRenderScaleOrField(dstImg, args);

    // get bit depth
    OFX::BitDepthEnum dstBitDepth = dstImg->getPixelDepth();
    if (dstBitDepth != OFX::eBitDepthFloat || (srcImg.get() && (dstBitDepth != srcImg->getPixelDepth()))) {
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
        return;
    }

    // get pixel component
    OFX::PixelComponentEnum dstComponents  = dstImg->getPixelComponents();
    if (dstComponents != OFX::ePixelComponentRGBA) {
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
        return;
    }

    // are we in the image bounds?
    OfxRectI dstBounds = dstImg->getBounds();
    if(args.renderWindow.x1 < dstBounds.x1 || args.renderWindow.x1 >= dstBounds.x2 || args.renderWindow.y1 < dstBounds.y1 || args.renderWindow.y1 >= dstBounds.y2 ||
       args.renderWindow.x2 <= dstBounds.x1 || args.renderWindow.x2 > dstBounds.x2 || args.renderWindow.y2 <= dstBounds.y1 || args.renderWindow.y2 > dstBounds.y2) {
        OFX::throwSuiteStatusException(kOfxStatErrValue);
        return;
    }

    // get params
    double radius, sigma, angle;
    radius_->getValueAtTime(args.time, radius);
    sigma_->getValueAtTime(args.time, sigma);
    angle_->getValueAtTime(args.time, angle);

    // setup
    int width = srcRod.x2-srcRod.x1;
    int height = srcRod.y2-srcRod.y1;

    // read image
    Magick::Image image(Magick::Geometry(width,height),Magick::Color("rgba(0,0,0,0)"));
    Magick::Image output(Magick::Geometry(width,height),Magick::Color("rgba(0,0,0,1)"));
    if (srcClip_ && srcClip_->isConnected()) {
        // ImageMagick expects straight colour
        PackedImage::PackedSrc srcPixels(srcImg.get(), srcRod,
                                         unpremultSrc_ && srcImg->getPreMultiplication() == OFX::eImagePreMultiplied);
        image.read(width,height,"RGBA",Magick::FloatPixel,srcPixels.data());
    }

    // sketch
#if MagickLibVersion >= 0x700
    // IM7's sketch blends with the source alpha (darkening where it is transparent) and leaves a noisy
    // alpha, which CopyAlphaCompositeOp passes on: sketch the opaque colour, as IM6 did
    image.alpha(false);
#endif
    {
#ifndef NOMAGICKSEED
        // ImageMagick seeds the sketch's noise at random on each call, so a frame rendered
        // differently every time. Seed it from the frame instead: each frame renders the same, and
        // a sequence still varies (also at negative frames, and the same on every platform).
        const MagickRandomSeed randomSeed(magickFrameSeed(args.time, kSketchSeed));
#endif
        image.sketch(std::floor(radius * args.renderScale.x + 0.5),std::floor(sigma * args.renderScale.x + 0.5),angle);
    }
#if MagickLibVersion >= 0x700
    // the IM6 result is opaque
    image.alpha(false);
    image.alpha(true);
#endif

    // return image
    if (dstClip_ && dstClip_->isConnected()) {
        output.composite(image, 0, 0, Magick::OverCompositeOp);
#if MagickLibVersion >= 0x700
        output.composite(image, 0, 0, Magick::CopyAlphaCompositeOp);
#else
        output.composite(image, 0, 0, Magick::CopyOpacityCompositeOp);
#endif
        PackedImage::PackedDst dstPixels(dstImg.get(), args.renderWindow);
        output.write(0,0,args.renderWindow.x2 - args.renderWindow.x1,args.renderWindow.y2 - args.renderWindow.y1,"RGBA",Magick::FloatPixel,dstPixels.data());
        dstPixels.commit();
    }
}

bool SketchPlugin::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod)
{
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return false;
    }
    if (srcClip_ && srcClip_->isConnected()) {
        rod = srcClip_->getRegionOfDefinition(args.time);
    } else {
        rod.x1 = rod.y1 = kOfxFlagInfiniteMin;
        rod.x2 = rod.y2 = kOfxFlagInfiniteMax;
    }
    return true;
}

mDeclarePluginFactoryVersioned(SketchPluginFactory, {}, {});

/** @brief The basic describe function, passed a plugin descriptor */
template<unsigned int majorVersion>
void SketchPluginFactory<majorVersion>::describe(OFX::ImageEffectDescriptor &desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription("Sketch effect node.");

    // add the supported contexts
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSupportsTiles(kSupportsTiles);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setHostMaskingEnabled(true);
    desc.setHostMixingEnabled(true);
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
template<unsigned int majorVersion>
void SketchPluginFactory<majorVersion>::describeInContext(OFX::ImageEffectDescriptor &desc, ContextEnum /*context*/)
{
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages
    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamRadius);
        param->setLabel(kParamRadiusLabel);
        param->setHint(kParamRadiusHint);
        param->setRange(0, 1000);
        param->setDisplayRange(0, 50);
        param->setDefault(kParamRadiusDefault);
        page->addChild(*param);
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSigma);
        param->setLabel(kParamSigmaLabel);
        param->setHint(kParamSigmaHint);
        param->setRange(0, 1000);
        param->setDisplayRange(0, 50);
        param->setDefault(kParamSigmaDefault);
        page->addChild(*param);
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAngle);
        param->setLabel(kParamAngleLabel);
        param->setHint(kParamAngleHint);
        param->setRange(-360, 360);
        param->setDisplayRange(-360, 360);
        param->setDefault(kParamAngleDefault);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        page->addChild(*param);
    }
    magickDefineOpenMPParam(desc, page, kParamOpenMPDefault, OFX::eLayoutHintDivider, kParamOpenMPHintSketch);
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
template<unsigned int majorVersion>
ImageEffect* SketchPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle, ContextEnum /*context*/)
{
    // versions before 3 fed premultiplied pixels to ImageMagick: keep their output
    return new SketchPlugin(handle, majorVersion >= 3);
}

static SketchPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
// version 2, kept for old projects: it feeds premultiplied pixels to ImageMagick (see createInstance())
static SketchPluginFactory<2> p2(kPluginIdentifier, 3);
mRegisterPluginFactoryInstance(p2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
