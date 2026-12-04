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

#include "ofxsMacros.h"
#include "ofxsImageEffect.h"
#include <stdint.h>
#include <algorithm>
#include <cmath>
#include <iostream>

#define kPluginName "ReflectionOFX"
#define kPluginGrouping "Extra/Transform"
#define kPluginIdentifier "net.fxarena.openfx.Reflection"
#define kPluginVersionMajor 4 // 4: unpremultiply the source before ImageMagick (see PackedImage::PackedSrc)
#define kPluginVersionMinor 0

#define kParamSpace "spacing"
#define kParamSpaceLabel "Reflection spacing"
#define kParamSpaceHint "Space between image and reflection"
#define kParamSpaceDefault 0

#define kParamOffset "offset"
#define kParamOffsetLabel "Reflection offset"
#define kParamOffsetHint "Reflection offset"
#define kParamOffsetDefault 0

#define kParamMatte "matte"
#define kParamMatteLabel "Matte"
#define kParamMatteHint "Merge Alpha before applying effect"
#define kParamMatteDefault false

#define kParamReflection "reflection"
#define kParamReflectionLabel "Reflection"
#define kParamReflectionHint "Apply reflection"
#define kParamReflectionDefault true

#define kParamMirror "mirror"
#define kParamMirrorLabel "Mirror"
#define kParamMirrorHint "Select mirror type"
#define kParamMirrorDefault 0

#define kSupportsTiles 0
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe
#define kHostFrameThreading false

#define kParamOpenMPDefault false

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

class ReflectionPlugin : public MagickFilterEffect
{
public:
    ReflectionPlugin(OfxImageEffectHandle handle, bool unpremultSrc);
    virtual ~ReflectionPlugin();
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
private:
    bool unpremultSrc_; // false in versions released before the premultiplication fix
    OFX::Clip *dstClip_;
    OFX::Clip *srcClip_;
    OFX::IntParam *spacing_;
    OFX::IntParam *offset_;
    OFX::BooleanParam *matte_;
    OFX::BooleanParam *reflection_;
    OFX::ChoiceParam *mirror_;
};

ReflectionPlugin::ReflectionPlugin(OfxImageEffectHandle handle, bool unpremultSrc)
: MagickFilterEffect(handle)
, unpremultSrc_(unpremultSrc)
, dstClip_(NULL)
, srcClip_(NULL)
, spacing_(NULL)
, offset_(NULL)
, matte_(NULL)
, reflection_(NULL)
, mirror_(NULL)
{
    magickInitialize();
    dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
    assert(dstClip_ && dstClip_->getPixelComponents() == OFX::ePixelComponentRGBA);
    srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
    // unconnected outside render, even if mandatory: its components are then None
    assert(srcClip_ && (!srcClip_->isConnected() || srcClip_->getPixelComponents() == OFX::ePixelComponentRGBA));

    spacing_ = fetchIntParam(kParamSpace);
    offset_ = fetchIntParam(kParamOffset);
    matte_ = fetchBooleanParam(kParamMatte);
    reflection_ = fetchBooleanParam(kParamReflection);
    mirror_ = fetchChoiceParam(kParamMirror);

    assert(spacing_ && offset_ && matte_ && mirror_ && reflection_);
}

ReflectionPlugin::~ReflectionPlugin()
{
}

void ReflectionPlugin::render(const OFX::RenderArguments &args)
{
    MagickThreads threads(args);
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
    if (dstComponents != OFX::ePixelComponentRGBA || (srcImg.get() && (dstComponents != srcImg->getPixelComponents()))) {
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
    int spacing = 0;
    int offset = 0;
    int mirror = 0;
    bool matte = false;
    bool reflection = false;
    mirror_->getValueAtTime(args.time, mirror);
    spacing_->getValueAtTime(args.time, spacing);
    offset_->getValueAtTime(args.time, offset);
    matte_->getValueAtTime(args.time, matte);
    reflection_->getValueAtTime(args.time, reflection);

    // setup
    int srcWidth = srcRod.x2-srcRod.x1;
    int srcHeight = srcRod.y2-srcRod.y1;
    int mirrorWidth = srcWidth/2;
    int mirrorHeight = srcHeight/2;
    Magick::Image image;
    Magick::Image image0;

    // read source image
    Magick::Image container(Magick::Geometry(srcWidth,srcHeight),Magick::Color("rgba(0,0,0,0)"));
    Magick::Image output(Magick::Geometry(srcWidth,srcHeight),Magick::Color("rgba(0,0,0,1)"));
    if (srcClip_ && srcClip_->isConnected()) {
        // ImageMagick expects straight colour. With Matte, alpha is discarded and the
        // premultiplied colour is the intended "flattened over black" input.
        PackedImage::PackedSrc srcPixels(srcImg.get(), srcRod,
                                         unpremultSrc_ && !matte && srcImg->getPreMultiplication() == OFX::eImagePreMultiplied);
        image.read(srcWidth,srcHeight,"RGBA",Magick::FloatPixel,srcPixels.data());
    }

    if (matte) {
#if MagickLibVersion >= 0x700
        image.alpha(false);
        image.alpha(true);
#else
        image.matte(false);
        image.matte(true);
#endif
    }

    // proc mirror
    Magick::Image mirrorContainer(Magick::Geometry(srcWidth,srcHeight),Magick::Color("rgba(0,0,0,0)"));
    if (mirror>0&&mirror<9) {
        // Modes 1 to 8 keep one half (in ImageMagick's coordinates: the first or the last columns
        // or rows, or none for no mirror along that axis) and mirror it onto the other half. Each
        // quadrant (the columns before or from mirrorWidth, the rows before or from mirrorHeight)
        // is cut from the source, flopped if the kept columns are on the other side, flipped if
        // the kept rows are: with an odd size, the middle row or column belongs to the kept half,
        // and the quadrants cover the whole image (the last row or column was left out, #324)
        enum KeptHalf { eKeptNone, eKeptFirst, eKeptLast };
        static constexpr KeptHalf keptColumns[8] = { eKeptNone, eKeptNone, eKeptLast, eKeptFirst,
                                                     eKeptFirst, eKeptLast, eKeptFirst, eKeptLast }; // North to SouthEast
        static constexpr KeptHalf keptRows[8] = { eKeptLast, eKeptFirst, eKeptNone, eKeptNone,
                                                  eKeptLast, eKeptLast, eKeptFirst, eKeptFirst };
        // the quadrant 0 (first) or 1 (last) is mirrored if the other half is kept
        static constexpr KeptHalf otherHalf[2] = { eKeptLast, eKeptFirst };
        const KeptHalf kept[2] = { keptColumns[mirror - 1], keptRows[mirror - 1] };
        const int start[2][2] = { { 0, mirrorWidth }, { 0, mirrorHeight } };
        const int size[2][2] = { { mirrorWidth, srcWidth - mirrorWidth }, { mirrorHeight, srcHeight - mirrorHeight } };
        for (int x = 0; x < 2; ++x) {
            for (int y = 0; y < 2; ++y) {
                if (size[0][x] == 0 || size[1][y] == 0) {
                    continue; // an empty quadrant (a crop of size 0 is the whole image)
                }
                Magick::Image quadrant = image;
                if (kept[0] == otherHalf[x]) {
                    quadrant.flop();
                }
                if (kept[1] == otherHalf[y]) {
                    quadrant.flip();
                }
                quadrant.crop(Magick::Geometry(size[0][x], size[1][y], start[0][x], start[1][y]));
                mirrorContainer.composite(quadrant, start[0][x], start[1][y], Magick::OverCompositeOp);
            }
        }
    }
    switch(mirror) {
    case 9: // flip
        image.flip();
        break;
    case 10: // flop
        image.flop();
        break;
    case 11: //flip+flop
        image.flip();
        image.flop();
        break;
    default:
        // none, or done above
        break;
    }
    if (mirror>0&&mirror<9)
        image=mirrorContainer;
    if (reflection) {
        image0 = image;
        image0.flip();
        spacing = std::floor(spacing * args.renderScale.x + 0.5);
        offset = std::floor(offset * args.renderScale.x + 0.5);
        // |offset| < mirrorHeight, so that the reflection and the image each keep at least one row;
        // a one-row input (mirrorHeight 0) has no reflection: offset 0 (#335: the two clamps ended
        // at +1 whatever the offset, the second undoing the first's -1, which made the reflection's
        // crop height -1)
        const int maxOffset = std::max(0, mirrorHeight - 1);
        offset = std::max(-maxOffset, std::min(offset, maxOffset));
        // the reflection fills the first reflectionHeight rows, the image (from its row imageY) the
        // others, and the reflection mirrors the image across the row between them: with an odd
        // height, srcHeight - reflectionHeight rows of image, not mirrorHeight + offset (#324)
        const int reflectionHeight = mirrorHeight - offset;
        const int imageY = offset < 0 ? mirrorHeight + offset : reflectionHeight;
        if (reflectionHeight > 0) { // a crop of height 0 is the whole image
            image0.crop(Magick::Geometry(srcWidth,reflectionHeight,0,srcHeight-imageY-reflectionHeight));
            image.crop(Magick::Geometry(srcWidth,srcHeight-reflectionHeight,0,imageY));
            container.composite(image0,0,-spacing,Magick::OverCompositeOp);
            container.composite(image,0,reflectionHeight,Magick::OverCompositeOp);
        } else {
            container=image;
        }
    }
    else
        container=image;

    // return image
    if (dstClip_ && dstClip_->isConnected()) {
        output.composite(container, 0, 0, Magick::OverCompositeOp);
#if MagickLibVersion >= 0x700
        output.composite(container, 0, 0, Magick::CopyAlphaCompositeOp);
#else
        output.composite(container, 0, 0, Magick::CopyOpacityCompositeOp);
#endif
        PackedImage::PackedDst dstPixels(dstImg.get(), args.renderWindow);
        output.write(0,0,args.renderWindow.x2 - args.renderWindow.x1,args.renderWindow.y2 - args.renderWindow.y1,"RGBA",Magick::FloatPixel,dstPixels.data());
        dstPixels.commit();
    }
}

bool ReflectionPlugin::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod)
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

mDeclarePluginFactoryVersioned(ReflectionPluginFactory, {}, {});

/** @brief The basic describe function, passed a plugin descriptor */
template<unsigned int majorVersion>
void ReflectionPluginFactory<majorVersion>::describe(OFX::ImageEffectDescriptor &desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription("Mirror/Reflection transform node.");

    // add the supported contexts
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthFloat);

    // other
    desc.setSupportsTiles(kSupportsTiles);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setHostMaskingEnabled(true);
    desc.setHostMixingEnabled(true);
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
template<unsigned int majorVersion>
void ReflectionPluginFactory<majorVersion>::describeInContext(OFX::ImageEffectDescriptor &desc, ContextEnum /*context*/)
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

    // make pages and params
    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamOffset);
        param->setLabel(kParamOffsetLabel);
        param->setHint(kParamOffsetHint);
        param->setRange(-2000, 2000);
        param->setDisplayRange(-500, 500);
        param->setDefault(kParamOffsetDefault);
        page->addChild(*param);
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamSpace);
        param->setLabel(kParamSpaceLabel);
        param->setHint(kParamSpaceHint);
        param->setRange(0, 100);
        param->setDisplayRange(0, 10);
        param->setDefault(kParamSpaceDefault);
        page->addChild(*param);
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamReflection);
        param->setLabel(kParamReflectionLabel);
        param->setHint(kParamReflectionHint);
        param->setDefault(kParamReflectionDefault);
        param->setAnimates(true);
        page->addChild(*param);
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamMatte);
        param->setLabel(kParamMatteLabel);
        param->setHint(kParamMatteHint);
        param->setDefault(kParamMatteDefault);
        param->setAnimates(true);
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamMirror);
        param->setLabel(kParamMirrorLabel);
        param->setHint(kParamMirrorHint);
        param->appendOption("Undefined");
        param->appendOption("North");
        param->appendOption("South");
        param->appendOption("East");
        param->appendOption("West");
        param->appendOption("NorthWest");
        param->appendOption("NorthEast");
        param->appendOption("SouthWest");
        param->appendOption("SouthEast");
        param->appendOption("Flip");
        param->appendOption("Flop");
        param->appendOption("Flip+Flop");
        param->setDefault(kParamMirrorDefault);
        param->setAnimates(true);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        page->addChild(*param);
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamOpenMP);
        param->setLabel(kParamOpenMPLabel);
        param->setHint(kParamOpenMPHint);
        param->setDefault(kParamOpenMPDefault);
        param->setIsSecret(true);
        param->setAnimates(false);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        page->addChild(*param);
    }
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
template<unsigned int majorVersion>
ImageEffect* ReflectionPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle, ContextEnum /*context*/)
{
    // versions before 4 fed premultiplied pixels to ImageMagick: keep their output
    return new ReflectionPlugin(handle, majorVersion >= 4);
}

static ReflectionPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
// version 3, kept so that existing projects render as before
static ReflectionPluginFactory<3> p3(kPluginIdentifier, 3);
mRegisterPluginFactoryInstance(p3)

OFXS_NAMESPACE_ANONYMOUS_EXIT
