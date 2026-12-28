/*
 * test_host: what the small OFX hosts of the tests share (test_host.h).
 */

#include "test_host.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <list>
#include <map>
#include <string>

#ifdef OFX_EXTENSIONS_NUKE
#include "nuke/fnOfxExtensions.h"
#endif

#include "ofxhParam.h"
#include "ofxhPluginCache.h"

namespace TestHost {

void
scanPlugins(OFX::Host::ImageEffect::PluginCache& cache, const std::string& cacheVersion)
{
    OFX::Host::PluginCache::useStdOFXPluginsLocation(false);
    OFX::Host::PluginCache::getPluginCache()->setCacheVersion(cacheVersion);
    cache.registerInCache(*OFX::Host::PluginCache::getPluginCache());
    OFX::Host::PluginCache::getPluginCache()->scanPluginFiles();
}

bool
parseInt(const std::string& s, int* v)
{
    char* end = nullptr;
    errno = 0;
    const long l = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || *end != '\0' || errno == ERANGE || l < std::numeric_limits<int>::min() || l > std::numeric_limits<int>::max()) {
        return false;
    }
    *v = static_cast<int>(l);
    return true;
}

bool
setParamValue(OFX::Host::ImageEffect::Instance* instance, const std::string& assignment)
{
    const std::string::size_type eq = assignment.find('=');
    if (eq == std::string::npos || eq == 0) {
        std::fprintf(stderr, "Error: expected name=value, got \"%s\"\n", assignment.c_str());
        return false;
    }
    const std::string name = assignment.substr(0, eq);
    const std::string value = assignment.substr(eq + 1);
    OFX::Host::Param::Instance* p = instance->getParam(name);
    if (!p) {
        std::fprintf(stderr, "Error: no parameter \"%s\"\n", name.c_str());
        return false;
    }
    OfxStatus st = kOfxStatErrUnsupported;
    int iv = 0;
    if (OFX::Host::Param::StringInstance* s = dynamic_cast<OFX::Host::Param::StringInstance*>(p)) {
        st = s->set(value.c_str());
    } else if (OFX::Host::Param::IntegerInstance* i = dynamic_cast<OFX::Host::Param::IntegerInstance*>(p)) {
        st = parseInt(value, &iv) ? i->set(iv) : kOfxStatErrValue;
    } else if (OFX::Host::Param::ChoiceInstance* c = dynamic_cast<OFX::Host::Param::ChoiceInstance*>(p)) {
        st = parseInt(value, &iv) ? c->set(iv) : kOfxStatErrValue;
    } else if (OFX::Host::Param::BooleanInstance* b = dynamic_cast<OFX::Host::Param::BooleanInstance*>(p)) {
        st = (value == "1" || value == "true") ? b->set(true) : (value == "0" || value == "false") ? b->set(false) : kOfxStatErrValue;
    } else if (OFX::Host::Param::DoubleInstance* d = dynamic_cast<OFX::Host::Param::DoubleInstance*>(p)) {
        char* end = nullptr;
        const double v = std::strtod(value.c_str(), &end);
        st = (!value.empty() && *end == '\0') ? d->set(v) : kOfxStatErrValue;
    }
    if (st != kOfxStatOK) {
        std::fprintf(stderr, "Error: could not set %s (status %d)\n", assignment.c_str(), (int)st);
        return false;
    }
    return true;
}

bool
instanceChanged(OFX::Host::ImageEffect::Instance* instance, const std::string& name, const char* reason)
{
    OfxPointD scale;
    scale.x = scale.y = 1.;
    instance->beginInstanceChangedAction(reason);
    const OfxStatus st = instance->paramInstanceChangedAction(name, reason, 0., scale);
    instance->endInstanceChangedAction(reason);
    if (st != kOfxStatOK && st != kOfxStatReplyDefault) {
        std::fprintf(stderr, "Error: instance changed action failed for %s (status %d)\n", name.c_str(), (int)st);
        return false;
    }
    return true;
}

bool
setParam(OFX::Host::ImageEffect::Instance* instance, const std::string& assignment, const char* reason)
{
    return setParamValue(instance, assignment) && instanceChanged(instance, assignment.substr(0, assignment.find('=')), reason);
}

OfxStatus
getRegionOfDefinition(OFX::Host::ImageEffect::Instance* instance, OfxTime t, const OfxPointD& scale, OfxRectD* rod)
{
    return instance->getRegionOfDefinitionAction(t, scale,
#ifdef OFX_EXTENSIONS_NUKE
                                                 0,
#endif
                                                 *rod);
}

OfxStatus
beginRender(OFX::Host::ImageEffect::Instance* instance, OfxTime first, OfxTime last, const OfxPointD& scale,
            bool sequential, bool interactive)
{
    return instance->beginRenderAction(first, last, 1., false, scale, sequential, interactive,
#ifdef OFX_SUPPORTS_OPENGLRENDER
                                       /*openGLRender=*/false,
#  ifdef OFX_EXTENSIONS_NATRON
                                       /*contextData=*/nullptr,
#  endif
#endif
                                       /*draftRender=*/false
#ifdef OFX_EXTENSIONS_NUKE
                                       , 0 /* view*/
#endif
                                       );
}

OfxStatus
endRender(OFX::Host::ImageEffect::Instance* instance, OfxTime first, OfxTime last, const OfxPointD& scale,
          bool sequential, bool interactive)
{
    return instance->endRenderAction(first, last, 1., false, scale, sequential, interactive,
#ifdef OFX_SUPPORTS_OPENGLRENDER
                                     /*openGLRender=*/false,
#  ifdef OFX_EXTENSIONS_NATRON
                                     /*contextData=*/nullptr,
#  endif
#endif
                                     /*draftRender=*/false
#ifdef OFX_EXTENSIONS_NUKE
                                     , 0 /* view*/
#endif
                                     );
}

bool
render(MyHost::MyEffectInstance* instance, MyHost::MyClipInstance* output, OfxTime t, const OfxPointD& scale,
       const OfxRectI& imageWindow, const OfxRectI& renderWindow, bool sequential, bool interactive,
       OfxStatus* status)
{
    std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> rois;
    instance->setRenderState(scale, imageWindow, rois);
    output->releaseOutputImage();
    const int imageErrors = MyHost::gImageErrors;
#ifdef OFX_EXTENSIONS_NUKE
    std::list<std::string> planes;
    planes.push_back(kFnOfxImagePlaneColour);
#endif
    *status = instance->renderAction(t, kOfxImageFieldNone, renderWindow, scale,
                                     /*sequentialRender=*/sequential, /*interactiveRender=*/interactive,
#ifdef OFX_SUPPORTS_OPENGLRENDER
                                     /*openGLRender=*/false,
#  ifdef OFX_EXTENSIONS_NATRON
                                     /*contextData=*/nullptr,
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
    return *status == kOfxStatOK && output->getOutputImage() && MyHost::gImageErrors == imageErrors;
}

} // namespace TestHost
