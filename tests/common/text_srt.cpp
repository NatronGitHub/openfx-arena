/*
 * text_srt: the keys that TextOFX's Subtitle File sets on its Text param.
 *
 *   text_srt <major> <file.srt> <fps>
 *
 * A small OFX host built on openfx's HostSupport and hostDemo's host classes, whose string params
 * keep their keys (hostDemo's have a single value, so it can't show them). It creates
 * net.fxarena.openfx.Text <major> in the general context, sets the Frame Rate, then the Subtitle
 * File with the instance changed action, as a user does, and prints the keys of the Text param in
 * time order, one per line: "key <time> <text>" (the plug-in's own messages may go to stdout too).
 * OFX_PLUGIN_PATH must contain the bundle (no standard paths, no plug-in cache). Exit status: 0
 * unless an action fails.
 */

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#include "ofxCore.h"
#include "ofxImageEffect.h"

#include "ofxhParam.h"
#include "ofxhImageEffect.h"
#include "ofxhImageEffectAPI.h"

#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoParamInstance.h"

#include "test_host.h"

namespace {

// a string param that keeps the keys the plug-in sets (only what the test reads)
class KeyedStringInstance : public MyHost::MyStringInstance {
public:
    KeyedStringInstance(MyHost::MyEffectInstance* effect, const std::string& name, OFX::Host::Param::Descriptor& descriptor)
        : MyHost::MyStringInstance(effect, name, descriptor) {}
    OfxStatus set(OfxTime time, const char* s) override
    {
        _keys[time] = s ? s : "";
        return kOfxStatOK;
    }
    OfxStatus deleteAllKeys() override
    {
        _keys.clear();
        return kOfxStatOK;
    }
    const std::map<OfxTime, std::string>& keys() const { return _keys; }

private:
    std::map<OfxTime, std::string> _keys;
};

class EffectInstance : public MyHost::MyEffectInstance {
public:
    using MyHost::MyEffectInstance::MyEffectInstance;
    OFX::Host::Param::Instance* newParam(const std::string& name, OFX::Host::Param::Descriptor& descriptor) override
    {
        if (descriptor.getType() == kOfxParamTypeString) {
            return new KeyedStringInstance(this, name, descriptor);
        }
        return MyHost::MyEffectInstance::newParam(name, descriptor);
    }
};

class Host : public MyHost::Host {
public:
    OFX::Host::ImageEffect::Instance* newInstance(void* /*clientData*/,
                                                  OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                                  OFX::Host::ImageEffect::Descriptor& desc,
                                                  const std::string& context) override
    {
        return new EffectInstance(plugin, desc, context);
    }
};

} // namespace

int
main(int argc, char** argv)
{
    if (argc != 4) {
        std::fprintf(stderr, "Usage: %s <major> <file.srt> <fps>\n", argv[0]);
        return 2;
    }
    const int major = std::atoi(argv[1]);

    Host host;
    OFX::Host::ImageEffect::PluginCache imageEffectPluginCache(&host);
    TestHost::scanPlugins(imageEffectPluginCache, "textSrtV1");
    OFX::Host::ImageEffect::ImageEffectPlugin* plugin = imageEffectPluginCache.getPluginById("net.fxarena.openfx.Text", major);
    if (!plugin) {
        std::fprintf(stderr, "Error: net.fxarena.openfx.Text v%d not found in OFX_PLUGIN_PATH\n", major);
        return 1;
    }

    OFX::Host::auto_ptr<OFX::Host::ImageEffect::Instance> instance(plugin->createInstance(kOfxImageEffectContextGeneral, nullptr));
    if (!instance.get()) {
        std::fprintf(stderr, "Error: could not create an instance\n");
        return 1;
    }
    const TestHost::DestroyInstanceGuard destroyInstanceGuard(instance.get());
    OfxStatus stat = instance->createInstanceAction();
    if (stat != kOfxStatOK && stat != kOfxStatReplyDefault) {
        std::fprintf(stderr, "Error: create instance action failed (status %d)\n", stat);
        return 1;
    }
    OFX::Host::Param::DoubleInstance* fps = dynamic_cast<OFX::Host::Param::DoubleInstance*>(instance->getParam("fps"));
    if (!fps || fps->set(std::atof(argv[3])) != kOfxStatOK || !TestHost::instanceChanged(instance.get(), "fps")) {
        std::fprintf(stderr, "Error: could not set fps\n");
        return 1;
    }
    OFX::Host::Param::StringInstance* subtitle = dynamic_cast<OFX::Host::Param::StringInstance*>(instance->getParam("subtitle"));
    const KeyedStringInstance* text = dynamic_cast<const KeyedStringInstance*>(instance->getParam("text"));
    if (!subtitle || !text) {
        std::fprintf(stderr, "Error: no subtitle or text param\n");
        return 1;
    }
    if (subtitle->set(argv[2]) != kOfxStatOK || !TestHost::instanceChanged(instance.get(), "subtitle")) {
        return 1;
    }
    for (const auto& key : text->keys()) {
        std::printf("key %g %s\n", key.first, key.second.c_str());
    }
    return 0;
}
