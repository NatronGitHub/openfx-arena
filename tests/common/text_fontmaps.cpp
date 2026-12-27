/*
 * text_fontmaps: TextOFX's fontmaps, used by several threads at once and across a custom font change.
 *
 *   text_fontmaps [--threads N] [--passes N]
 *
 * TextOFX keeps the pango fontmaps of an instance and gives each one to one render or
 * region-of-definition (RoD) call at a time; a change of the Custom font replaces the fontconfig
 * config, and with it the fontmaps. hostDemo calls everything on one thread and sets the params
 * before the first render, so it never runs two of these calls at once, nor a config change
 * between renders. This host is hostDemo's host classes. It creates net.fxarena.openfx.Text 7
 * (general context, auto size, so that the RoD makes a layout), takes two installed font files of
 * different families from fontconfig, and:
 *   1. renders --passes frames on the main thread while N-1 threads call the RoD action until
 *      the renders are done (at least --passes times each): every call must succeed and every RoD
 *      must be the first one;
 *   2. the same RoD calls while the main thread sets the Custom font --passes times, alternating
 *      the two files (the Font family string stays set, so the RoD reads no param that changes:
 *      the Font menu, which a Custom font change rebuilds, is read only when that string is empty);
 *   3. after these changes, on the main thread, with each file as the Custom font and its family
 *      as the Font family: a render and a RoD succeed, and the RoDs follow the family (both
 *      families are installed fonts, so this doesn't show that the custom file itself is used).
 * hostDemo's params are not thread-safe for writes, so a param is never written while another
 * thread reads it. OFX_PLUGIN_PATH must contain the bundle. Exit status: 0 if everything succeeds.
 */

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <fontconfig/fontconfig.h>

#include "ofxCore.h"
#include "ofxImageEffect.h"
#ifdef OFX_EXTENSIONS_NUKE
#include "nuke/fnOfxExtensions.h"
#endif

#include "ofxhPropertySuite.h"
#include "ofxhClip.h"
#include "ofxhParam.h"
#include "ofxhImageEffect.h"
#include "ofxhPluginAPICache.h"
#include "ofxhPluginCache.h"
#include "ofxhHost.h"
#include "ofxhImageEffectAPI.h"

#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"

namespace {

const char* const kTestText = "Hamburgefonstiv";
const OfxPointD kScaleOne = {1., 1.};

// set a string or boolean param, then send the instance changed action, at time 0
bool
setParam(OFX::Host::ImageEffect::Instance* instance, const std::string& name, const std::string& value)
{
    OFX::Host::Param::Instance* p = instance->getParam(name);
    OfxStatus st = kOfxStatErrUnsupported;
    if (OFX::Host::Param::StringInstance* s = dynamic_cast<OFX::Host::Param::StringInstance*>(p)) {
        st = s->set(value.c_str());
    } else if (OFX::Host::Param::BooleanInstance* b = dynamic_cast<OFX::Host::Param::BooleanInstance*>(p)) {
        st = b->set(value == "1");
    }
    if (st != kOfxStatOK) {
        std::fprintf(stderr, "Error: could not set %s (status %d)\n", name.c_str(), (int)st);
        return false;
    }
    instance->beginInstanceChangedAction(kOfxChangeUserEdited);
    st = instance->paramInstanceChangedAction(name, kOfxChangeUserEdited, 0., kScaleOne);
    instance->endInstanceChangedAction(kOfxChangeUserEdited);
    if (st != kOfxStatOK && st != kOfxStatReplyDefault) {
        std::fprintf(stderr, "Error: instance changed action failed for %s (status %d)\n", name.c_str(), (int)st);
        return false;
    }
    return true;
}

bool
getRoD(OFX::Host::ImageEffect::Instance* instance, double t, OfxRectD* rod)
{
    const OfxStatus st = instance->getRegionOfDefinitionAction(t, kScaleOne,
#ifdef OFX_EXTENSIONS_NUKE
                                                               0,
#endif
                                                               *rod);
    return st == kOfxStatOK || st == kOfxStatReplyDefault;
}

bool
sameRect(const OfxRectD& a, const OfxRectD& b)
{
    return a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
}

// render frames 0..n-1 sequentially, each on its RoD (as mt_unload.cpp, without the project clip)
bool
renderFrames(MyHost::MyEffectInstance* instance, int n)
{
    MyHost::MyClipInstance* output = dynamic_cast<MyHost::MyClipInstance*>(instance->getClip(kOfxImageEffectOutputClipName));
    if (!output) {
        std::fprintf(stderr, "Error: no output clip\n");
        return false;
    }
    OfxStatus st = instance->beginRenderAction(0., n - 1, 1., false, kScaleOne, /*sequential=*/true, /*interactive=*/false,
#ifdef OFX_SUPPORTS_OPENGLRENDER
                                               /*openGLRender=*/false,
#  ifdef OFX_EXTENSIONS_NATRON
                                               /*contextData=*/NULL,
#  endif
#endif
                                               /*draftRender=*/false
#ifdef OFX_EXTENSIONS_NUKE
                                               , 0 /* view*/
#endif
                                               );
    bool ok = st == kOfxStatOK || st == kOfxStatReplyDefault;
    for (int t = 0; t < n && ok; ++t) {
        OfxRectD rod;
        if (!getRoD(instance, t, &rod)) {
            std::fprintf(stderr, "Error: the RoD action failed at t=%d\n", t);
            ok = false;
            break;
        }
        const OfxRectI window = MyHost::canonicalToPixelEnclosing(rod, kScaleOne, instance->getProjectPixelAspectRatio());
        std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> rois;
        instance->setRenderState(kScaleOne, window, rois);
        output->releaseOutputImage();
        const int imageErrors = MyHost::gImageErrors;
#ifdef OFX_EXTENSIONS_NUKE
        std::list<std::string> planes;
        planes.push_back(kFnOfxImagePlaneColour);
#endif
        st = instance->renderAction(t, kOfxImageFieldNone, window, kScaleOne, /*sequentialRender=*/true, /*interactiveRender=*/false,
#ifdef OFX_SUPPORTS_OPENGLRENDER
                                    /*openGLRender=*/false,
#  ifdef OFX_EXTENSIONS_NATRON
                                    /*contextData=*/NULL,
#  endif
#endif
                                    /*draftRender=*/false
#if defined(OFX_EXTENSIONS_VEGAS) || defined(OFX_EXTENSIONS_NUKE)
                                    , /*view=*/0
#endif
#ifdef OFX_EXTENSIONS_VEGAS
                                    , /*nViews=*/1
#endif
#ifdef OFX_EXTENSIONS_NUKE
                                    , planes
#endif
                                    );
        instance->clearRenderState();
        if (st != kOfxStatOK || !output->getOutputImage() || MyHost::gImageErrors != imageErrors) {
            std::fprintf(stderr, "Error: the render failed at t=%d (status %d)\n", t, (int)st);
            ok = false;
        }
        output->releaseOutputImage();
    }
    instance->endRenderAction(0., n - 1, 1., false, kScaleOne, /*sequential=*/true, /*interactive=*/false,
#ifdef OFX_SUPPORTS_OPENGLRENDER
                              /*openGLRender=*/false,
#  ifdef OFX_EXTENSIONS_NATRON
                              /*contextData=*/NULL,
#  endif
#endif
                              /*draftRender=*/false
#ifdef OFX_EXTENSIONS_NUKE
                              , 0 /* view*/
#endif
                              );
    return ok;
}

// the RoD calls of the other threads: each one calls the action until the main thread sets
// gDone, and at least n times, and counts the calls, the failures and the RoDs that differ from
// expected
std::atomic<int> gBadRoDs(0);
std::atomic<int> gRoDCalls(0);
std::atomic<bool> gDone(false);

void
rodLoop(OFX::Host::ImageEffect::Instance* instance, int n, OfxRectD expected)
{
    for (int k = 0; k < n || !gDone.load(); ++k) {
        OfxRectD rod;
        if (!getRoD(instance, 0., &rod) || !sameRect(rod, expected)) {
            ++gBadRoDs;
        }
        ++gRoDCalls;
    }
}

// two installed TrueType or OpenType font files of different families that cover the test
// text (by family name, the first two in alphabetical order, leaving out the hidden families whose
// name starts with '.', such as macOS's .LastResort); false if there aren't two
bool
twoFonts(std::string files[2], std::string families[2])
{
    FcConfig* config = FcInitLoadConfigAndFonts();
    FcPattern* pattern = FcPatternCreate();
    FcObjectSet* os = FcObjectSetBuild(FC_FAMILY, FC_FILE, FC_CHARSET, NULL);
    FcFontSet* fs = config ? FcFontList(config, pattern, os) : NULL;
    std::map<std::string, std::string> byFamily; // family -> its first file in file order
    for (int i = 0; fs && i < fs->nfont; ++i) {
        FcChar8* family = NULL;
        FcChar8* file = NULL;
        FcCharSet* charset = NULL;
        if (FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &family) != FcResultMatch ||
            FcPatternGetString(fs->fonts[i], FC_FILE, 0, &file) != FcResultMatch ||
            FcPatternGetCharSet(fs->fonts[i], FC_CHARSET, 0, &charset) != FcResultMatch ||
            family[0] == '.') {
            continue;
        }
        bool covers = true;
        for (const char* c = kTestText; *c && covers; ++c) {
            covers = FcCharSetHasChar(charset, static_cast<FcChar32>(static_cast<unsigned char>(*c)));
        }
        if (!covers) {
            continue;
        }
        const std::string f(reinterpret_cast<const char*>(file));
        const std::string::size_type dot = f.find_last_of('.');
        const std::string ext = dot == std::string::npos ? "" : f.substr(dot);
        if (ext != ".ttf" && ext != ".otf" && ext != ".TTF" && ext != ".OTF") {
            continue;
        }
        std::string& kept = byFamily[reinterpret_cast<const char*>(family)];
        if (kept.empty() || f < kept) {
            kept = f;
        }
    }
    if (fs) {
        FcFontSetDestroy(fs);
    }
    FcObjectSetDestroy(os);
    FcPatternDestroy(pattern);
    if (config) {
        FcConfigDestroy(config);
    }
    int k = 0;
    for (std::map<std::string, std::string>::const_iterator it = byFamily.begin(); it != byFamily.end() && k < 2; ++it) {
        if (!it->first.empty()) {
            families[k] = it->first;
            files[k] = it->second;
            ++k;
        }
    }
    return k == 2;
}

} // namespace

int
main(int argc, char** argv)
{
    int nThreads = 4;
    int passes = 50;
    for (int i = 1; i < argc; i += 2) {
        if (i + 1 < argc && std::strcmp(argv[i], "--threads") == 0 && std::atoi(argv[i + 1]) >= 2) {
            nThreads = std::atoi(argv[i + 1]);
        } else if (i + 1 < argc && std::strcmp(argv[i], "--passes") == 0 && std::atoi(argv[i + 1]) >= 1) {
            passes = std::atoi(argv[i + 1]);
        } else {
            std::fprintf(stderr, "Usage: %s [--threads N (>= 2)] [--passes N]\n", argv[0]);
            return 2;
        }
    }
    std::string files[2], families[2];
    if (!twoFonts(files, families)) {
        std::fprintf(stderr, "Error: fontconfig lists fewer than two font families with a .ttf or .otf file that covers \"%s\"\n", kTestText);
        return 1;
    }
    std::printf("fonts: %s (%s), %s (%s)\n", families[0].c_str(), files[0].c_str(), families[1].c_str(), files[1].c_str());

    OFX::Host::PluginCache::useStdOFXPluginsLocation(false);
    OFX::Host::PluginCache::getPluginCache()->setCacheVersion("textFontmapsV1");
    int ret = 0;
    {
        MyHost::Host host;
        OFX::Host::ImageEffect::PluginCache imageEffectPluginCache(&host);
        imageEffectPluginCache.registerInCache(*OFX::Host::PluginCache::getPluginCache());
        OFX::Host::PluginCache::getPluginCache()->scanPluginFiles();
        OFX::Host::ImageEffect::ImageEffectPlugin* plugin = imageEffectPluginCache.getPluginById("net.fxarena.openfx.Text", 7);
        if (!plugin) {
            std::fprintf(stderr, "Error: net.fxarena.openfx.Text v7 not found in OFX_PLUGIN_PATH\n");
            return 1;
        }
        OFX::Host::auto_ptr<OFX::Host::ImageEffect::Instance> instance(plugin->createInstance(kOfxImageEffectContextGeneral, NULL));
        // send kOfxActionDestroyInstance while the instance is still whole, as hostDemo does
        struct DestroyInstanceGuard {
            OFX::Host::ImageEffect::Instance* instance;
            ~DestroyInstanceGuard() { if (instance) { instance->destroyInstanceAction(); } }
        } destroyInstanceGuard = { instance.get() };
        MyHost::MyEffectInstance* myInstance = dynamic_cast<MyHost::MyEffectInstance*>(instance.get());
        OfxStatus st = myInstance ? instance->createInstanceAction() : kOfxStatFailed;
        if ((st != kOfxStatOK && st != kOfxStatReplyDefault) || !instance->getClipPreferences()) {
            std::fprintf(stderr, "Error: could not create an instance of Text 7\n");
            return 1;
        }
        if (!setParam(instance.get(), "text", kTestText) || !setParam(instance.get(), "autoSize", "1") ||
            !setParam(instance.get(), "font", families[0])) {
            return 1;
        }
        OfxRectD expected;
        if (!getRoD(instance.get(), 0., &expected)) {
            std::fprintf(stderr, "Error: the RoD action failed\n");
            return 1;
        }

        // 1. renders on this thread, RoDs on the others
        gDone = false;
        {
            std::vector<std::thread> threads;
            for (int k = 1; k < nThreads; ++k) {
                threads.emplace_back(rodLoop, instance.get(), passes, expected);
            }
            if (!renderFrames(myInstance, passes)) {
                ret = 1;
            }
            gDone = true;
            for (std::thread& t : threads) {
                t.join();
            }
        }
        std::printf("1. %d renders with %d threads calling the RoD action %d times in all: %d failed or different RoDs\n",
                    passes, nThreads - 1, gRoDCalls.load(), gBadRoDs.load());
        if (gBadRoDs.load()) {
            ret = 1;
        }

        // 2. custom font changes on this thread, RoDs on the others
        gBadRoDs = 0;
        gRoDCalls = 0;
        gDone = false;
        {
            std::vector<std::thread> threads;
            for (int k = 1; k < nThreads; ++k) {
                threads.emplace_back(rodLoop, instance.get(), passes, expected);
            }
            for (int k = 0; k < passes; ++k) {
                if (!setParam(instance.get(), "custom", files[k % 2])) {
                    ret = 1;
                    break;
                }
            }
            gDone = true;
            for (std::thread& t : threads) {
                t.join();
            }
        }
        std::printf("2. %d custom font changes with %d threads calling the RoD action %d times in all: %d failed or different RoDs\n",
                    passes, nThreads - 1, gRoDCalls.load(), gBadRoDs.load());
        if (gBadRoDs.load()) {
            ret = 1;
        }

        // 3. each file as the custom font and its family as the Font family: a render, and RoDs that differ
        OfxRectD rods[2];
        for (int k = 0; k < 2 && ret == 0; ++k) {
            if (!setParam(instance.get(), "custom", files[k]) || !setParam(instance.get(), "font", families[k]) ||
                !renderFrames(myInstance, 1) || !getRoD(instance.get(), 0., &rods[k])) {
                std::fprintf(stderr, "Error: with the custom font %s\n", files[k].c_str());
                ret = 1;
            }
        }
        if (ret == 0) {
            std::printf("3. RoD width %g with %s, %g with %s\n", rods[0].x2 - rods[0].x1, families[0].c_str(),
                        rods[1].x2 - rods[1].x1, families[1].c_str());
            if (sameRect(rods[0], rods[1])) {
                std::fprintf(stderr, "Error: the two families give the same RoD\n");
                ret = 1;
            }
        }
    }
    std::printf("%s\n", ret ? "FAILED" : "ok");
    return ret;
}
