/*
 * This file is part of openfx-arena <https://github.com/rodlie/openfx-arena>,
 * Copyright (C) 2015, 2016 FxArena DA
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

#include <cmath>

#include "OCLPlugin.h"
#include "ofxsMatrix2D.h"
#include "ofxsTransformInteractCustom.h"

using namespace OFX;
OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "Twirl"
#define kPluginGrouping "Transform"
#define kPluginIdentifier "net.fxarena.opencl.Twirl"
#define kPluginDescription "Twirl (Swirl) transform effect using OpenCL."
// 2.0: the centre is relative to the render window origin, so it is right when
// the RoD does not start at (0,0). 1.0 is kept, unchanged, for old projects.
#define kPluginVersionMajor 2
#define kPluginVersionMinor 0
#define kPluginVersionMajorV1 1
#define kPluginVersionMinorV1 0

#define kSupportsTiles 0
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe
#define kHostFrameThreading false
#define kHostMasking true
#define kHostMixing true

#define kParamTwirlDefault 15
// the effect's (and the overlay's) radius at scale 1, in canonical coordinates
#define kRadiusScale 100

class TwirlCLPlugin
    : public OCLPluginHelper<kSupportsRenderScale>
{
public:
    TwirlCLPlugin(OfxImageEffectHandle handle, bool centerFromRenderWindow)
        : OCLPluginHelper<kSupportsRenderScale>(handle, "", kPluginIdentifier)
        , _position(NULL)
        , _radius(NULL)
        , _uniform(NULL)
        , _strength(NULL)
        , _centerFromRenderWindow(centerFromRenderWindow)
    {
        _position = fetchDouble2DParam(kParamTransformCenterOld);
        _radius = fetchDouble2DParam(kParamTransformScaleOld);
        _uniform = fetchBooleanParam(kParamTransformScaleUniformOld);
        _strength = fetchDoubleParam(kParamTransformRotateOld);
        assert(_position && _radius && _uniform && _strength);
        // hosts that ignore normalised defaults (e.g. Resolve, VEGAS): the default center is the
        // project centre
        ofxsDenormaliseUntouchedDefault(*this, *_position, /*isPosition=*/true);
    }

    virtual void render(const OFX::RenderArguments &args, cl::Kernel kernel) OVERRIDE FINAL
    {
        double x, y, s;
        OfxPointD scaleParam, scale;
        bool uniform;
        _position->getValueAtTime(args.time, x, y);
        _radius->getValueAtTime(args.time, scaleParam.x, scaleParam.y);
        _uniform->getValueAtTime(args.time, uniform);
        _strength->getValueAtTime(args.time, s);
        // canonical to pixel coordinates (OFX spec: X' = X * SX / PAR, Y' = Y * SY)
        const double par = _dstClip->getPixelAspectRatio();
        double ypos = y*args.renderScale.y;
        double xpos = x*args.renderScale.x / par;
        if (_centerFromRenderWindow) {
            // the kernel works in coordinates relative to the render window origin
            // (v1 ignored it, which is wrong when the RoD does not start at (0,0))
            ypos -= args.renderWindow.y1;
            xpos -= args.renderWindow.x1;
        }
        // the overlay's ellipse (drawOverlay): radii kRadiusScale * the effective scale, rotated
        // by the Rotate param (which also sets the twirl amount), in degrees counter-clockwise.
        // The kernel works in canonical units times SY: it multiplies a pixel offset by kernelPar
        // in X (X * SX / PAR pixels is X * SY units), so the radii are in the same units.
        ofxsTransformGetScale(scaleParam, uniform, &scale);
        const double kernelPar = par * args.renderScale.y / args.renderScale.x;
        const double rX = std::fabs(scale.x) * kRadiusScale * args.renderScale.y;
        const double rY = std::fabs(scale.y) * kRadiusScale * args.renderScale.y;
        const double angle = OFX::ofxsToRadians(s);
        const double amount = s / 10.;
        // the kernel takes float args: double needs cl_khr_fp64, which many devices lack
        setKernelArg(kernel, 2, (cl_float)xpos);
        setKernelArg(kernel, 3, (cl_float)ypos);
        setKernelArg(kernel, 4, (cl_float)amount);
        setKernelArg(kernel, 5, (cl_float)rX);
        setKernelArg(kernel, 6, (cl_float)rY);
        setKernelArg(kernel, 7, (cl_float)angle);
        setKernelArg(kernel, 8, (cl_float)kernelPar);
    }
    virtual void changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    void resetCenter(double time);
private:
    Double2DParam *_position;
    Double2DParam *_radius;
    BooleanParam *_uniform;
    DoubleParam *_strength;
    bool _centerFromRenderWindow; // true from v2
};

void TwirlCLPlugin::resetCenter(double time) {
    if (!_dstClip) {
        return;
    }
    OfxRectD rod = _dstClip->getRegionOfDefinition(time);
    if ( (rod.x1 <= kOfxFlagInfiniteMin) || (kOfxFlagInfiniteMax <= rod.x2) ||
         ( rod.y1 <= kOfxFlagInfiniteMin) || ( kOfxFlagInfiniteMax <= rod.y2) ) {
        return;
    }
    OfxPointD newCenter;
    newCenter.x = (rod.x1 + rod.x2) / 2;
    newCenter.y = (rod.y1 + rod.y2) / 2;
    if (_position) {
        _position->setValue(newCenter.x, newCenter.y);
    }
}

void TwirlCLPlugin::changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName)
{
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    // clear first: setupContext() may set a new error message
    clearPersistentMessage();
    if (paramName == kParamOCLDevice) {
        setupContext(true, "");
    }
    else if (paramName == kParamTransformResetCenterOld) {
        resetCenter(args.time);
    }
}

mDeclarePluginFactoryVersioned(TwirlCLPluginFactory, {}, {});

template<unsigned int majorVersion>
void
TwirlCLPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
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

    // as Transform3x3Describe(), without its byte/short depths, Paint context and tiles
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
#ifdef OFX_EXTENSIONS_NUKE
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelRenderAllRequestedPlanes);
#endif
    // OFX 1.5: V2 (DrawSuite) overlay on hosts that have it, also keeping the OpenGL (V1) one;
    // overlays don't change what renders, so both major versions get it.
    // The ellipse is the kernel's, radii kRadiusScale * scale (see render()): the twirl angle is 1/e of its maximum there
    ofxsSetOverlayInteractDescriptorV2(desc, new TransformCustomOverlayDescriptorOldParamsV2<kRadiusScale>);
}

template<unsigned int majorVersion>
void
TwirlCLPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc, ContextEnum context)
{
    OFX::PageParamDescriptor *page = TwirlCLPlugin::describeInContextBegin(desc, context);
    ofxsTransformDescribeParams(desc, page, NULL, /*isOpen=*/ true, /*oldParams=*/ true, /*noTranslate=*/ true, /*uniform=*/ true, /*rotateDefault*/ kParamTwirlDefault);
    TwirlCLPlugin::describeInContextEnd(desc, context, page);
}

template<unsigned int majorVersion>
OFX::ImageEffect*
TwirlCLPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle, ContextEnum /*context*/)
{
    return new TwirlCLPlugin(handle, /*centerFromRenderWindow=*/ majorVersion >= 2);
}

static TwirlCLPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
static TwirlCLPluginFactory<kPluginVersionMajorV1> p1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
