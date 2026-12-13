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
#include "CascadeMenu.h"

#include "ofxsMacros.h"
#include "ofxsImageEffect.h"
#include <iostream>
#include <stdint.h>
#include <cmath>
#include "ofxNatron.h"
#include <cstring>
#include <memory>

#define kPluginName "PolaroidOFX"
#define kPluginGrouping "Extra/Misc"
#define kPluginIdentifier "net.fxarena.openfx.Polaroid"
#define kPluginVersionMajor 2 // 2: unpremultiply the source before ImageMagick (see PackedImage::PackedSrc)
#define kPluginVersionMinor 0

#define kParamText "caption"
#define kParamTextLabel "Caption"
#define kParamTextHint "Add caption to polaroid"

#define kParamAngle "angle"
#define kParamAngleLabel "Angle"
#define kParamAngleHint "Adjust polaroid angle"
#define kParamAngleDefault 5

#define kParamFontSize "size"
#define kParamFontSizeLabel "Font size"
#define kParamFontSizeHint "The height of the characters to render in pixels"
#define kParamFontSizeDefault 64

#define kParamFontName "font"
#define kParamFontNameLabel "Font family"
#define kParamFontNameHint "The name of the font to be used"
#define kParamFontNameDefault "Arial"

#if MagickLibVersion >= 0x700
#define kParamFontNameAltDefault "DejaVu-Sans-Book" // failsafe on Linux/BSD
#else
#define kParamFontNameAltDefault "DejaVu-Sans" // failsafe on Linux/BSD
#endif

#define kParamFont "selectedFont"
#define kParamFontLabel "Font"
#define kParamFontHint "Selected font"

#define kSupportsTiles 0
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe
#define kHostFrameThreading false

#define kParamOpenMPDefault false

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

static bool gHostIsNatron = false;

class PolaroidPlugin : public MagickFilterEffect
{
public:
    PolaroidPlugin(OfxImageEffectHandle handle, bool unpremultSrc);
    virtual ~PolaroidPlugin();
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;
    virtual void changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
private:
    bool unpremultSrc_; // false in versions released before the premultiplication fix
    OFX::Clip *dstClip_;
    OFX::Clip *srcClip_;
    OFX::StringParam *text_;
    OFX::DoubleParam *angle_;
    OFX::IntParam *fontSize_;
    OFX::ChoiceParam *_fontName;
    OFX::StringParam *_font;
    bool has_freetype;
};

PolaroidPlugin::PolaroidPlugin(OfxImageEffectHandle handle, bool unpremultSrc)
: MagickFilterEffect(handle)
, unpremultSrc_(unpremultSrc)
, dstClip_(NULL)
, srcClip_(NULL)
, text_(NULL)
, angle_(NULL)
, fontSize_(NULL)
, _fontName(NULL)
, _font(NULL)
, has_freetype(false)
{
    std::string delegates = MagickCore::GetMagickDelegates();
    if (delegates.find("freetype") != std::string::npos)
        has_freetype = true;

    dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
    assert(dstClip_ && dstClip_->getPixelComponents() == OFX::ePixelComponentRGBA);
    srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
    assert(magickSourceIsRGBA(srcClip_));

    text_ = fetchStringParam(kParamText);
    angle_ = fetchDoubleParam(kParamAngle);
    fontSize_ = fetchIntParam(kParamFontSize);
    _fontName = fetchChoiceParam(kParamFontName);
    _font = fetchStringParam(kParamFont);

    assert(text_ && angle_ && fontSize_ && _fontName && _font);

    // Setup selected font
    std::string font, fontName;
    _font->getValue(font);
    int fontCount = _fontName->getNOptions();
    if (fontCount > 0) {
        int fontID;
        _fontName->getValue(fontID);
        if (fontID >= 0 && fontID < fontCount) {
            _fontName->getOption(fontID, fontName);
            // cascade menu
            if (gHostIsNatron) {
                stripCascadePrefix(fontName);
            }
        }
        if (font.empty() && !fontName.empty()) {
            _font->setValue(fontName);
        } else if (fontName != font) { // always prefer font
            for (int x = 0; x < fontCount; ++x) {
                std::string fontFound;
                _fontName->getOption(x, fontFound);
                // cascade menu
                if (gHostIsNatron) {
                    stripCascadePrefix(fontFound);
                }
               if (fontFound == font) {
                    _fontName->setValue(x);
                    break;
                }
            }
        }
    }
}

PolaroidPlugin::~PolaroidPlugin()
{
}

// Magick::Image::polaroid() always hands ImageMagick a caption, and PolaroidImage() fails on an empty
// or blank one: it sizes the caption from text metrics that it never measured for an empty text
// (uninitialised), usually with NegativeOrZeroImageSize. Call it without a caption.
// ImageMagick 7 takes a NULL caption; ImageMagick 6 reads the image's Caption property, which this
// image doesn't have. Without a caption, PolaroidImage() doesn't use the DrawInfo.
static void
polaroidWithoutCaption(Magick::Image& image,
                       double angle)
{
    struct DrawInfoDeleter {
        void operator()(MagickCore::DrawInfo* p) const { MagickCore::DestroyDrawInfo(p); }
    };
    struct ExceptionInfoDeleter {
        void operator()(MagickCore::ExceptionInfo* p) const { MagickCore::DestroyExceptionInfo(p); }
    };
    std::unique_ptr<MagickCore::DrawInfo, DrawInfoDeleter> drawInfo(MagickCore::AcquireDrawInfo());
    std::unique_ptr<MagickCore::ExceptionInfo, ExceptionInfoDeleter> exception(MagickCore::AcquireExceptionInfo());
#if MagickLibVersion >= 0x700
    MagickCore::Image* polaroid = MagickCore::PolaroidImage(image.constImage(), drawInfo.get(), nullptr, angle,
                                                            MagickCore::UndefinedInterpolatePixel, exception.get());
#else
    MagickCore::Image* polaroid = MagickCore::PolaroidImage(image.constImage(), drawInfo.get(), angle, exception.get());
#endif
    // as Magick++ does: replaceImage() takes the result (a null one only on an error), and
    // throwException() throws the error or warning, if any
    if (polaroid) {
        image.replaceImage(polaroid);
    }
    Magick::throwException(exception.get(), image.quiet());
}

void PolaroidPlugin::render(const OFX::RenderArguments &args)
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
    std::string text;
    double angle;
    int fontSize;
    text_->getValueAtTime(args.time, text);
    angle_->getValueAtTime(args.time, angle);
    fontSize_->getValueAtTime(args.time, fontSize);
    // an empty or blank caption: the frame alone, which needs no font (#391)
    const bool hasCaption = text.find_first_not_of(" \t\n\v\f\r") != std::string::npos;
    std::string font;
    if (hasCaption) {
        // font support?
        if (!has_freetype) {
            setPersistentMessage(OFX::Message::eMessageError, "", "Freetype missing");
            OFX::throwSuiteStatusException(kOfxStatFailed);
            return;
        }
        font = magickFontForRender(*this, *_fontName, *_font, args.time, gHostIsNatron, kParamFontNameDefault);
    } else {
        // as magickFontForRender() does on success: no font error left from another frame
        clearPersistentMessage();
    }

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
    //if (!image.alpha())
        //image.alpha(true);

    // polaroid
    image.flip();
    image.fontPointsize(std::floor(fontSize * args.renderScale.x + 0.5));
    image.borderColor("white"); // TODO param
    image.backgroundColor("black"); // TODO param
    if (hasCaption) {
        image.font(font);
#if MagickLibVersion >= 0x700
        image.polaroid(text,angle,MagickCore::UndefinedInterpolatePixel);
#else
        image.polaroid(text,angle);
#endif
    } else {
        polaroidWithoutCaption(image, angle);
    }
    image.backgroundColor("none");
    image.flip();
    std::ostringstream scaleW;
    scaleW << width << "x";
    std::ostringstream scaleH;
    scaleH << "x" << height;
    std::size_t columns = width;
    std::size_t rows = height;
    if (image.columns()>columns)
        image.scale(scaleW.str());
    if (image.rows()>rows)
        image.scale(scaleH.str());
    image.extent(Magick::Geometry(width,height),Magick::CenterGravity);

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

void PolaroidPlugin::changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName)
{
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    if (paramName == kParamFontName) {
        // set font from fontName
        int fontCount = _fontName->getNOptions();
        if (fontCount > 0) {
            int fontID;
            _fontName->getValueAtTime(args.time, fontID);
            if (fontID >= 0 && fontID < fontCount) {
                std::string fontName;
                _fontName->getOption(fontID, fontName);
                // cascade menu
                if (gHostIsNatron) {
                    stripCascadePrefix(fontName);
                }
                if ( !fontName.empty() ) {
                    _font->setValue(fontName);
                }
            }
        }
    }

    clearPersistentMessage();
}

bool PolaroidPlugin::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod)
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

mDeclarePluginFactoryVersioned(PolaroidPluginFactory, {}, {});

/** @brief The basic describe function, passed a plugin descriptor */
template<unsigned int majorVersion>
void PolaroidPluginFactory<majorVersion>::describe(OFX::ImageEffectDescriptor &desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription("Polaroid image effect node.");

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
void PolaroidPluginFactory<majorVersion>::describeInContext(OFX::ImageEffectDescriptor &desc, ContextEnum /*context*/)
{
    gHostIsNatron = (OFX::getImageEffectHostDescription()->isNatron);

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
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAngle);
        param->setLabel(kParamAngleLabel);
        param->setHint(kParamAngleHint);
        param->setRange(-360, 360);
        param->setDisplayRange(-60, 60);
        param->setDefault(kParamAngleDefault);
        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamText);
        param->setLabel(kParamTextLabel);
        param->setHint(kParamTextHint);
        param->setStringType(eStringTypeMultiLine);
        param->setAnimates(true);
        param->setDefault("Enter text");
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamFontName);
        param->setLabel(kParamFontNameLabel);
        param->setHint(kParamFontNameHint);
        if (gHostIsNatron)
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);

        // Get all fonts
        int defaultFont = 0;
        int altFont = 0;
        char **fonts;
        std::size_t fontList;
        fonts=MagickCore::MagickQueryFonts("*",&fontList);
        for (size_t i=0;i<fontList;i++) {
            std::string fontItem;
            std::string fontName = fonts[i];
            if (gHostIsNatron) {
                fontItem=cascadeOption(fontName);
            }
            else
                fontItem=fontName;

            param->appendOption(fontItem);

            std::string fontStr(fonts[i]);
            if (fontStr == kParamFontNameDefault) {
                defaultFont = i;
            } else if (fontStr == kParamFontNameAltDefault) {
                altFont = i;
            }
        }
        for (size_t i = 0; i < fontList; i++) {
            MagickCore::MagickRelinquishMemory(fonts[i]);
            fonts[i] = NULL;
        }
        MagickCore::MagickRelinquishMemory(fonts);

        if (defaultFont > 0) {
            param->setDefault(defaultFont);
        } else if (defaultFont == 0 && altFont > 0) {
            param->setDefault(altFont);
        }

        param->setAnimates(true);
        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamFont);
        param->setLabel(kParamFontLabel);
        param->setHint(kParamFontHint);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        #ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif

        page->addChild(*param);
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamFontSize);
        param->setLabel(kParamFontSizeLabel);
        param->setHint(kParamFontSizeHint);
        param->setRange(0, 10000);
        param->setDisplayRange(0, 500);
        param->setDefault(kParamFontSizeDefault);
        param->setAnimates(true);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        page->addChild(*param);
    }
    magickDefineOpenMPParam(desc, page, kParamOpenMPDefault, OFX::eLayoutHintDivider);
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
template<unsigned int majorVersion>
ImageEffect* PolaroidPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle, ContextEnum /*context*/)
{
    // versions before 2 fed premultiplied pixels to ImageMagick: keep their output
    return new PolaroidPlugin(handle, majorVersion >= 2);
}

static PolaroidPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
// version 1, kept for old projects: it feeds premultiplied pixels to ImageMagick (see createInstance())
static PolaroidPluginFactory<1> p1(kPluginIdentifier, 5);
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
