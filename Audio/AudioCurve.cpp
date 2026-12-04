/*
####################################################################
#
# OpenFX Audio Curve Generator
#
# Copyright (C) 2019 Ole-André Rodlie <ole.andre.rodlie@gmail.com>
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
####################################################################
*/

#include "sox.h"
#include "ofxsImageEffect.h"
#include "ofxsFileOpen.h"
#include "PackedImage.h"

#include <stdint.h>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <climits>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX // std::min and std::max, not windows.h's macros
#endif
#include <windows.h>
#endif

#define kPluginName "AudioCurveOFX"
#define kPluginIdentifier "net.fxarena.openfx.AudioCurve"
#define kPluginVersionMajor 1
#define kPluginVersionMinor 0
#define kPluginGrouping "Other"
#define kPluginDescription "Generate curve data from (stereo) audio files."

#define kSupportsTiles 0
#define kSupportsMultiResolution 0
#define kSupportsRenderScale 0
#define kRenderThreadSafety eRenderFullySafe

#define kParamFile "audio"
#define kParamFileLabel "Audio File"
#define kParamFileHint "Audio file used to generate curve data."

#define kParamFPS "fps"
#define kParamFPSLabel "Frame Rate"
#define kParamFPSHint "The frame rate of the project."
#define kParamFPSDefault 24.0
#define kParamFPSMin 1.
#define kParamFPSMax 1000.

#define kParamFrames "frames"
#define kParamFramesLabel "Frame Range"
#define kParamFramesHint "The desired frame range."
#define kParamFramesDefault 250

#define kParamFactor "factor"
#define kParamFactorLabel "Curve Height"
#define kParamFactorHint "Adjust the curve height."
#define kParamFactorDefault 100

#define kParamZero "zero"
#define kParamZeroLabel "Curve start at 0"
#define kParamZeroHint "Curve start at 0, no negative values."
#define kParamZeroDefault false

#define kParamGenerate "generate"
#define kParamGenerateLabel "Generate"
#define kParamGenerateHint "Generate curve data."

#define kParamCurve "curve"
#define kParamCurveLabel "Curve Data"
#define kParamCurveHint "Generated curve data."

using namespace OFX;

namespace {
// closes the file (if any) and calls sox_quit() on every exit, including exceptions
struct SoxGuard
{
    sox_format_t* audio;
    ~SoxGuard() { if (audio) { sox_close(audio); } sox_quit(); }
};

// The path to give sox_open_read() for the UTF-8 path of the Audio File param (#352). libsox opens
// files with the narrow fopen, which on Windows takes the ANSI code page unless the host set a
// UTF-8 locale (Natron does), and has no wide or FILE* open. On Windows, a path that isn't ASCII
// is replaced by its 8.3 short name if that is ASCII (the same bytes in every code page and
// locale), else by a temporary copy of the file, deleted with this object (after the SoxGuard
// declared later), if the copy's path is ASCII with the short names of its directories (%TEMP%
// is under the user's profile, which may have a non-ASCII name). Otherwise libsox gets the path
// as it is, and may not open it. Elsewhere it is the path itself.
class SoxPath
{
public:
    explicit SoxPath(const std::string& path)
    : _path(path)
    {
#ifdef _WIN32
        const std::wstring wpath = OFX::utf8_to_utf16(path);
        if (isAscii(wpath)) {
            return;
        }
        if (shortAsciiPath(wpath, &_path)) {
            return;
        }
        // no ASCII short name (8.3 names off on the volume, or a non-ASCII short name): copy
        // the file to a temporary file with an ASCII name and the same extension, from which
        // libsox may guess the format
        wchar_t dir[MAX_PATH + 1];
        wchar_t name[MAX_PATH + 1];
        const DWORD n = GetTempPathW(MAX_PATH + 1, dir);
        if (n == 0 || n > MAX_PATH || GetTempFileNameW(dir, L"arn", 0, name) == 0) {
            return;
        }
        _reserved = name; // GetTempFileNameW created it, so that the name stays ours
        std::wstring copy = _reserved;
        const std::wstring::size_type dot = wpath.find_last_of(L"./\\");
        if (dot != std::wstring::npos && wpath[dot] == L'.' && isAscii(wpath.substr(dot))) {
            copy += wpath.substr(dot);
        }
        if (CopyFileW(wpath.c_str(), copy.c_str(), FALSE)) {
            _copy = copy;
            // GetShortPathNameW keeps the long name of the components that have no short name:
            // ASCII if %TEMP% is ASCII or has an ASCII short name
            shortAsciiPath(_copy, &_path);
        }
#endif
    }

    ~SoxPath()
    {
#ifdef _WIN32
        if (!_copy.empty() && _copy != _reserved) {
            DeleteFileW(_copy.c_str());
        }
        if (!_reserved.empty()) {
            DeleteFileW(_reserved.c_str());
        }
#endif
    }

    SoxPath(const SoxPath&) = delete;
    SoxPath& operator=(const SoxPath&) = delete;

    const char* c_str() const { return _path.c_str(); }

private:
#ifdef _WIN32
    static bool isAscii(const std::wstring& s)
    {
        return std::all_of(s.begin(), s.end(), [](wchar_t c) { return c < 0x80; });
    }

    // the 8.3 short name of an existing file, as a narrow string, if it is ASCII
    static bool shortAsciiPath(const std::wstring& wpath, std::string* path)
    {
        const DWORD n = GetShortPathNameW(wpath.c_str(), nullptr, 0);
        if (n == 0) {
            return false;
        }
        std::wstring s(n, L'\0');
        const DWORD m = GetShortPathNameW(wpath.c_str(), &s[0], n);
        if (m == 0 || m >= n) {
            return false;
        }
        s.resize(m);
        if (!isAscii(s)) {
            return false;
        }
        *path = std::string(s.begin(), s.end()); // ASCII: the same in the ANSI code page
        return true;
    }

    std::wstring _reserved; // the temporary file that GetTempFileNameW created
    std::wstring _copy; // the copy of the file, if any
#endif
    std::string _path;
};
} // namespace

class AudioCurvePlugin : public ImageEffect
{
public:
    struct CurveData
    {
        int frame;
        double x;
        double y;
    };
    AudioCurvePlugin(OfxImageEffectHandle handle);
    virtual void render(const RenderArguments &args) override final;
    virtual void changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName) override final;
    void generateCurves();
    void setCurveLength();
    bool fileExists(const std::string &str);
    static bool fpsIsValid(double fps) { return fps >= kParamFPSMin && fps <= kParamFPSMax; }

private:
    Clip *_dstClip;
    StringParam *_srcFile;
    DoubleParam *_srcFps;
    Int2DParam *_srcFrames;
    PushButtonParam *_srcGen;
    Double2DParam *_srcCurve;
    Double2DParam *_srcFactor;
    BooleanParam *_srcZero;
};

AudioCurvePlugin::AudioCurvePlugin(OfxImageEffectHandle handle)
: ImageEffect(handle)
 , _dstClip(nullptr)
 , _srcFile(nullptr)
 , _srcFps(nullptr)
 , _srcFrames(nullptr)
 , _srcGen(nullptr)
 , _srcCurve(nullptr)
 , _srcFactor(nullptr)
 , _srcZero(nullptr)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    assert(_dstClip && _dstClip->getPixelComponents() == ePixelComponentRGBA);

    _srcFile = fetchStringParam(kParamFile);
    _srcFps = fetchDoubleParam(kParamFPS);
    _srcFrames = fetchInt2DParam(kParamFrames);
    _srcGen = fetchPushButtonParam(kParamGenerate);
    _srcCurve = fetchDouble2DParam(kParamCurve);
    _srcFactor = fetchDouble2DParam(kParamFactor);
    _srcZero = fetchBooleanParam(kParamZero);

    assert(_srcFile && _srcFps && _srcFrames &&
           _srcGen && _srcCurve && _srcFactor &&
           _srcZero);
}

/* Override the render */
void AudioCurvePlugin::render(const RenderArguments &args)
{
    // dstclip
    if (!_dstClip) {
        throwSuiteStatusException(kOfxStatFailed);
        return;
    }
    assert(_dstClip);

    // get dstclip
    auto_ptr<Image> dstImg(_dstClip->fetchImage(args.time));
    if (!dstImg.get()) {
        throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    // renderscale
    checkBadRenderScaleOrField(dstImg, args);

    // get bitdepth
    BitDepthEnum dstBitDepth = dstImg->getPixelDepth();
    if (dstBitDepth != eBitDepthFloat) {
        throwSuiteStatusException(kOfxStatErrFormat);
        return;
    }

    // get channels
    PixelComponentEnum dstComponents  = dstImg->getPixelComponents();
    if (dstComponents != ePixelComponentRGBA) {
        throwSuiteStatusException(kOfxStatErrFormat);
        return;
    }

    // are we in the image bounds
    OfxRectI dstBounds = dstImg->getBounds();
    if (args.renderWindow.x1 < dstBounds.x1 ||
        args.renderWindow.x1 >= dstBounds.x2 ||
        args.renderWindow.y1 < dstBounds.y1 ||
        args.renderWindow.y1 >= dstBounds.y2 ||
        args.renderWindow.x2 <= dstBounds.x1 ||
        args.renderWindow.x2 > dstBounds.x2 ||
        args.renderWindow.y2 <= dstBounds.y1 ||
        args.renderWindow.y2 > dstBounds.y2) {
        throwSuiteStatusException(kOfxStatErrValue);
        return;
    }

    // write output: transparent black over the render window, addressing dstImg through
    // its bounds and rowBytes, which may differ from the RoD, include padding, or be
    // negative (kOfxImagePropRowBytes).
    for (int y = args.renderWindow.y1; y < args.renderWindow.y2; y++) {
        float* dst = PackedImage::pixelAddress(dstImg->getPixelData(), dstBounds, dstImg->getRowBytes(), 4, args.renderWindow.x1, y);
        for (int x = args.renderWindow.x1; x < args.renderWindow.x2; x++, dst += 4) {
            dst[0] = 0.f;
            dst[1] = 0.f;
            dst[2] = 0.f;
            dst[3] = 0.f;
        }
    }
}

void AudioCurvePlugin::changedParam(const InstanceChangedArgs &/*args*/,
                                    const std::string &paramName)
{
    clearPersistentMessage();
    if (paramName == kParamGenerate) {
        generateCurves();
    } else if (paramName == kParamFile || paramName == kParamFPS) {
        setCurveLength();
    }
}

void AudioCurvePlugin::generateCurves()
{
    std::string filename;
    double fps = 0.0;
    int endFrame = 0;
    int startFrame = 0;
    double factorX = 0.0;
    double factorY = 0.0;
    bool zero = false;
    bool success = false;
    std::vector<CurveData> result;
    double maxX = 0.0;
    double maxY = 0.0;

    _srcZero->getValue(zero);
    _srcFactor->getValue(factorX, factorY);
    _srcFrames->getValue(startFrame, endFrame);
    _srcFps->getValue(fps);
    _srcFile->getValue(filename);

    if (!fileExists(filename) || endFrame == 0 || startFrame == 0 || !fpsIsValid(fps)) {
        setPersistentMessage(Message::eMessageWarning, "", "Bad input");
        _srcCurve->deleteAllKeys();
        _srcCurve->setValue(0.0, 0.0);
        return;
    }

    // before sox_init() and the guard: the copy outlives the open file, and a throw from SoxPath
    // can't skip sox_quit()
    const SoxPath soxPath(filename);
    if (sox_init() != SOX_SUCCESS) {
        setPersistentMessage(Message::eMessageWarning, "", "SoX init failed");
        return;
    }

    sox_format_t *audio = sox_open_read(soxPath.c_str(),
                                        nullptr,
                                        nullptr,
                                        nullptr);
    const SoxGuard guard = { audio };
    // only stereo is supported; check the rate before using it
    if (audio && audio->signal.channels == 2 && audio->signal.rate >= 1 && audio->signal.rate <= 1e6) { // keeps the sample positions in range
        const double rate = audio->signal.rate;
        const unsigned channels = audio->signal.channels;
        // frame f covers [(f-1)/fps, f/fps): its first sample frame, counted from the start of the file
        // (f is a double so that frame + 1 can't overflow int when End Frame is INT_MAX)
        auto frameBegin = [rate, fps](double f) { return static_cast<uint64_t>(std::floor((f - 1) * rate / fps + 0.5)); };
        uint64_t begin = frameBegin(std::max(startFrame, 1));
        // no seek from the start, so that non-seekable formats work from frame 1
        if (begin == 0 || sox_seek(audio, begin * channels, SOX_SEEK_SET) == SOX_SUCCESS) {
            std::vector<sox_sample_t> buf(4096 * channels); // read 4096 sample frames at a time
            // one key per frame, from all the samples of the frame (#326)
            for (int frame = std::max(startFrame, 1); frame <= endFrame; ++frame) {
                const uint64_t end = frameBegin(frame + 1.);
                uint64_t remaining = (end - begin) * channels;
                begin = end;
                bool eof = false;
                bool gotSamples = false;
                double left = 0.0;
                double right = 0.0;
                while (remaining > 0) {
                    size_t nread = sox_read(audio, buf.data(), static_cast<size_t>(std::min<uint64_t>(remaining, buf.size())));
                    nread -= nread % channels; // whole sample frames only
                    if (nread == 0) {
                        eof = true;
                        break;
                    }
                    gotSamples = true;
                    remaining -= nread;
                    for (size_t i = 0; i < nread; ++i) {
                        SOX_SAMPLE_LOCALS;
                        double sample = SOX_SAMPLE_TO_FLOAT_64BIT(buf[i],);
                        // the frame's peak: max |sample| with zero, else the signed sample of largest magnitude
                        double& peak = (i & 1) ? right : left;
                        if (fabs(sample) > fabs(peak)) { peak = zero ? fabs(sample) : sample; }
                    }
                }
                if (eof && !gotSamples) {
                    break; // end of file: no samples left for this frame
                }

                if (fabs(left)>maxX) { maxX = fabs(left); }
                if (fabs(right)>maxY) { maxY = fabs(right); }
                result.push_back({frame, left, right});
                success = true;
                if (eof) {
                    break; // end of file within this frame
                }
            }
        }
    }

    if (!success) {
        setPersistentMessage(Message::eMessageWarning, "", "Failed to read the file");
    } else {
        _srcCurve->deleteAllKeys();
        for (size_t i=0;i<result.size();++i) {
            CurveData curve = result.at(i);
            // normalize by the max, unless it is zero (e.g. silent audio),
            // which would give NaN/inf keyframes
            _srcCurve->setValueAtTime(curve.frame,
                                      maxX > 0. ? curve.x*(factorX/maxX) : curve.x*factorX,
                                      maxY > 0. ? curve.y*(factorY/maxY) : curve.y*factorY);
        }
    }
}

void AudioCurvePlugin::setCurveLength()
{
    std::string filename;
    double fps = 0.0;
    int startFrame = 0;
    int endFrame = 0;

    _srcFps->getValue(fps);
    _srcFile->getValue(filename);
    _srcFrames->getValue(startFrame, endFrame);

    if (!fileExists(filename)) {
        setPersistentMessage(Message::eMessageWarning, "", "File does not exist");
        return;
    }
    if (!fpsIsValid(fps)) {
        setPersistentMessage(Message::eMessageWarning, "", "Bad frame rate");
        return;
    }

    // before sox_init() and the guard: the copy outlives the open file, and a throw from SoxPath
    // can't skip sox_quit()
    const SoxPath soxPath(filename);
    if (sox_init() != SOX_SUCCESS) {
        setPersistentMessage(Message::eMessageWarning, "", "SoX init failed");
        return;
    }

    sox_format_t *audio = sox_open_read(soxPath.c_str(),
                                        nullptr,
                                        nullptr,
                                        nullptr);
    const SoxGuard guard = { audio };
    if (audio) {
        // channels == 0 would divide by zero, and the length may be unknown (e.g. streams)
        if (audio->signal.channels == 0 || !(audio->signal.rate >= 1 && audio->signal.rate <= 1e6) ||
            audio->signal.length == SOX_UNKNOWN_LEN) {
            setPersistentMessage(Message::eMessageWarning, "", "Unknown audio length");
        } else {
            uint64_t ws = audio->signal.length/audio->signal.channels;
            // ws and rate come from the file header: clamp to int.
            // Multiply by fps before flooring, so the range is not rounded down to whole seconds.
            _srcFrames->setValue(startFrame, static_cast<int>(std::min(std::floor((double)ws * fps / audio->signal.rate), double(INT_MAX))));
        }
    } else {
        setPersistentMessage(Message::eMessageWarning, "", "Failed to read the file");
    }
}

// the param is UTF-8, which stat() doesn't take on Windows (#352)
bool AudioCurvePlugin::fileExists(const std::string &str)
{
    return OFX::exists_utf8(str.c_str());
}

mDeclarePluginFactory(AudioCurvePluginFactory, {}, {});

/** @brief The basic describe function, passed a plugin descriptor */
void AudioCurvePluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // add the supported contexts
    desc.addSupportedContext(eContextGenerator);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthFloat);

    // add other
    desc.setSupportsTiles(kSupportsTiles);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setRenderThreadSafety(kRenderThreadSafety);
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
void AudioCurvePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                                ContextEnum /*context*/)
{
    // there has to be an input clip, even for generators
    ClipDescriptor* srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    // unused, but a clip must support at least one component (kOfxImageEffectPropSupportedComponents)
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setOptional(true);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages
    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamFile);
        param->setLabel(kParamFileLabel);
        param->setHint(kParamFileHint);
        param->setStringType(eStringTypeFilePath);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamFPS);
        param->setLabel(kParamFPSLabel);
        param->setHint(kParamFPSHint);
        param->setDefault(kParamFPSDefault);
        param->setRange(kParamFPSMin, kParamFPSMax); // a negative fps gave a negative seek position
        param->setDisplayRange(kParamFPSMin, 120.); // setRange() also resets the display range
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Int2DParamDescriptor* param = desc.defineInt2DParam(kParamFrames);
        param->setLabel(kParamFramesLabel);
        param->setHint(kParamFramesHint);
        param->setDefault(1, kParamFramesDefault);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamZero);
        param->setLabel(kParamZeroLabel);
        param->setHint(kParamZeroHint);
        param->setDefault(kParamZeroDefault);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamFactor);
        param->setLabel(kParamFactorLabel);
        param->setHint(kParamFactorHint);
        param->setDefault(kParamFactorDefault, kParamFactorDefault);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamCurve);
        param->setLabel(kParamCurveLabel);
        param->setHint(kParamCurveHint);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamGenerate);
        param->setLabel(kParamGenerateLabel);
        param->setHint(kParamGenerateHint);
        if (page) {
            page->addChild(*param);
        }
    }
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
ImageEffect* AudioCurvePluginFactory::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    return new AudioCurvePlugin(handle);
}

static AudioCurvePluginFactory p(kPluginIdentifier,
                                 kPluginVersionMajor,
                                 kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
