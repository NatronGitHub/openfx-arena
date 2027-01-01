/*
 * test_host: what the small OFX hosts of the tests (mt_unload, reader_window, text_fontmaps,
 * text_srt, transform_overlay) share. Each one is openfx's HostSupport with hostDemo's host classes
 * (OpenFX/HostSupport/examples), built once with this file's test_host.cpp into the
 * arena_test_host library (CMakeLists.txt); each program keeps only its own checks.
 *
 * These are the hostDemo calls that every such host makes in the same way: the plug-in scan, the
 * destroy instance action, the parameter writes with the instance changed actions, and the
 * region-of-definition (RoD) and render actions, whose arguments depend on the OFX extensions
 * that HostSupport is built with. Every action is at render scale `scale`, view 0, and, for the
 * renders, the colour plane only, as hostDemo's.
 */

#ifndef ARENA_TESTS_TEST_HOST_H
#define ARENA_TESTS_TEST_HOST_H

#include <string>

#include "ofxCore.h"
#include "ofxImageEffect.h"

#include "ofxhImageEffect.h"
#include "ofxhImageEffectAPI.h"

#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"

namespace TestHost {

// scan the plug-ins of OFX_PLUGIN_PATH (not the standard paths) into cache, whose host must be
// alive, with the plug-in cache version cacheVersion; call it before any other use of
// OFX::Host::PluginCache::getPluginCache()
void scanPlugins(OFX::Host::ImageEffect::PluginCache& cache, const std::string& cacheVersion);

// sends kOfxActionDestroyInstance while the instance is still whole, before it is deleted, as
// hostDemo does (openfx#190): the HostSupport destructor only sends it as a safety net, once the
// overridden virtuals are gone. Declare it after the auto_ptr that owns the instance, so that it
// is destroyed first.
class DestroyInstanceGuard {
public:
    explicit DestroyInstanceGuard(OFX::Host::ImageEffect::Instance* instance)
        : _instance(instance) {}
    ~DestroyInstanceGuard()
    {
        if (_instance) {
            _instance->destroyInstanceAction();
        }
    }
    DestroyInstanceGuard(const DestroyInstanceGuard&) = delete;
    DestroyInstanceGuard& operator=(const DestroyInstanceGuard&) = delete;

private:
    OFX::Host::ImageEffect::Instance* _instance;
};

// parse a decimal integer, the whole of s; false if s isn't one, or if it is out of the int range
bool parseInt(const std::string& s, int* v);

// set a parameter from "name=value" (string, integer, choice index, double, boolean: 0, 1, false,
// true), without the instance changed actions; prints the error and returns false on failure
bool setParamValue(OFX::Host::ImageEffect::Instance* instance, const std::string& assignment);

// send the instance changed actions for the parameter name, at time 0, for a user edit
// (kOfxChangeUserEdited) or another reason; prints the error and returns false on failure
bool instanceChanged(OFX::Host::ImageEffect::Instance* instance, const std::string& name,
                     const char* reason = kOfxChangeUserEdited);

// setParamValue(), then instanceChanged()
bool setParam(OFX::Host::ImageEffect::Instance* instance, const std::string& assignment,
              const char* reason = kOfxChangeUserEdited);

// the region of definition action at time t
OfxStatus getRegionOfDefinition(OFX::Host::ImageEffect::Instance* instance, OfxTime t, const OfxPointD& scale, OfxRectD* rod);

// the begin and end render actions for the frames first..last
OfxStatus beginRender(OFX::Host::ImageEffect::Instance* instance, OfxTime first, OfxTime last, const OfxPointD& scale,
                      bool sequential, bool interactive);
OfxStatus endRender(OFX::Host::ImageEffect::Instance* instance, OfxTime first, OfxTime last, const OfxPointD& scale,
                    bool sequential, bool interactive);

// the render action at time t for renderWindow, into a new output image that covers imageWindow
// (the render state's window), between beginRender() and endRender(). Returns true if the
// action returned kOfxStatOK, left an output image, and no image error was counted
// (MyHost::gImageErrors); *status is the action's status. The output image stays in output until
// the next render or output->releaseOutputImage().
bool render(MyHost::MyEffectInstance* instance, MyHost::MyClipInstance* output, OfxTime t, const OfxPointD& scale,
            const OfxRectI& imageWindow, const OfxRectI& renderWindow, bool sequential, bool interactive,
            OfxStatus* status);

} // namespace TestHost

#endif // ARENA_TESTS_TEST_HOST_H
