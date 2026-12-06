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

#include "MagickPlugin.h"
#include <cmath>

using namespace OFX;
OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "RollOFX"
#define kPluginGrouping "Extra/Transform"
#define kPluginIdentifier "net.fxarena.openfx.Roll"
#define kPluginDescription "Roll effect using ImageMagick."
#define kPluginVersionMajor 3 // 3: unpremultiply the source before ImageMagick (see PackedImage::PackedSrc)
#define kPluginVersionMinor 0

#define kSupportsTiles 0
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe
#define kHostFrameThreading false
#define kHostMasking true
#define kHostMixing true

#define kParamRollX "x"
#define kParamRollXLabel "X"
#define kParamRollXHint "Adjust roll X"
#define kParamRollXDefault 0

#define kParamRollY "y"
#define kParamRollYLabel "Y"
#define kParamRollYHint "Adjust roll Y"
#define kParamRollYDefault 0

class RollPlugin
    : public MagickPluginHelper<kSupportsRenderScale>
{
public:
    RollPlugin(OfxImageEffectHandle handle, bool unpremultSrc)
        : MagickPluginHelper<kSupportsRenderScale>(handle, unpremultSrc)
        , _x(NULL)
        , _y(NULL)
    {
        _x = fetchDoubleParam(kParamRollX);
        _y = fetchDoubleParam(kParamRollY);
        assert(_x && _y);
    }

    virtual void render(const OFX::RenderArguments &args, Magick::Image &image) OVERRIDE FINAL
    {
        double x,y;
        _x->getValueAtTime(args.time, x);
        _y->getValueAtTime(args.time, y);
        image.roll(std::floor(x * args.renderScale.x + 0.5), std::floor(y * args.renderScale.y + 0.5));
    }
private:
    DoubleParam *_x;
    DoubleParam *_y;
};

mDeclarePluginFactoryVersioned(RollPluginFactory, {}, {});

template<unsigned int majorVersion>
void RollPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedBitDepth(eBitDepthFloat);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setHostMaskingEnabled(kHostMasking);
    desc.setHostMixingEnabled(kHostMixing);
}

template<unsigned int majorVersion>
void RollPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc, ContextEnum context)
{
    OFX::PageParamDescriptor *page = RollPlugin::describeInContextBegin(desc, context);
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamRollX);
        param->setLabel(kParamRollXLabel);
        param->setHint(kParamRollXHint);
        param->setRange(-100000, 100000);
        param->setDisplayRange(-2000, 2000);
        param->setDefault(kParamRollXDefault);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamRollY);
        param->setLabel(kParamRollYLabel);
        param->setHint(kParamRollYHint);
        param->setRange(-100000, 100000);
        param->setDisplayRange(-2000, 2000);
        param->setDefault(kParamRollYDefault);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        if (page) {
            page->addChild(*param);
        }
    }
    RollPlugin::describeInContextEnd(desc, context, page);
}

template<unsigned int majorVersion>
OFX::ImageEffect*
RollPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle, ContextEnum /*context*/)
{
    // versions before 3 fed premultiplied pixels to ImageMagick: keep their output
    return new RollPlugin(handle, majorVersion >= 3);
}

static RollPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
// version 2, kept for old projects: it feeds premultiplied pixels to ImageMagick (see createInstance())
static RollPluginFactory<2> p2(kPluginIdentifier, 10);
mRegisterPluginFactoryInstance(p2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
