/*
 * transform_overlay: when a plug-in whose transform has its own tab shows the transform's handles.
 *
 *   transform_overlay natron|group <file.svg>
 *
 * A small OFX host built on openfx's HostSupport and hostDemo's host classes, with a viewer, which
 * hostDemo doesn't have. It checks net.fxarena.openfx.ReadSVG 4, which reads <file.svg>, and
 * net.fxarena.openfx.Text 7:
 * - natron: the transform is on a page, and its handles are shown while the page is enabled, as
 *   Natron does for the page whose tab is open. Opening a tab sets no param;
 * - group (the other hosts): the transform is in a group, folded at first. Its handles follow the
 *   folds that the host tells of, and Show Interact, for a host that tells of none.
 * In both, a tab or a fold doesn't clear the plug-in's message, and one that closes ends a drag. Text 7 has an interact of its own,
 * for a position relative to the frame.
 * Its Auto size, which doesn't use the transform, hides the handles.
 * Text 6, for old projects, has no such page or group, and always shows its handles.
 * SupportExt's own tests cover the overlay itself (interrupted drags, missed folds, loaded projects).
 *
 * OFX_PLUGIN_PATH must contain the bundle (no standard paths, no plug-in cache). Prints one line
 * per check. Exit status: 0 if all passed, 1 if one failed, 2 for a usage error.
 */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "ofxCore.h"
#include "ofxDrawSuite.h"
#include "ofxImageEffect.h"
#include "ofxInteract.h"
#include "ofxNatron.h"

#include "ofxhParam.h"
#include "ofxhImageEffect.h"
#include "ofxhImageEffectAPI.h"
#include "ofxhInteract.h"

#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoParamInstance.h"

#include "test_host.h"

namespace {

const char* const kPage = "transformPage";
const char* const kGroup = "transformGroup";
const char* const kShowInteract = "transformInteractOpen";

int gFailed = 0;
std::string gPlugin; // the plug-in that is checked, for the messages

// what differs between the plug-ins
struct Plugin {
    const char* id;
    int major;
    const char* center; // the handles are around center + translate (if any), and a drag there sets moved
    const char* translate;
    const char* moved;
    std::vector<const char*> transform; // some of the params with the transform, from the first one
    const char* other; // a param that isn't
};

const Plugin kReadSVG = { "net.fxarena.openfx.ReadSVG", 4, "transformCenter", "transformTranslate", "transformTranslate",
                          { "transformTranslate", "transformCenter", "autoCenter" }, "dpi" };
const Plugin kText7 = { "net.fxarena.openfx.Text", 7, "center", nullptr, "center",
                        { "transform", "centerInteract", "positionRelative", "rotate", "center" }, "autoSize" };
const Plugin kText6 = { "net.fxarena.openfx.Text", 6, "center", nullptr, "center", {}, "autoSize" };

void
check(bool ok, const std::string& what)
{
    std::printf("%s %s: %s\n", ok ? "ok  " : "FAIL", gPlugin.c_str(), what.c_str());
    gFailed += !ok;
}

// counts the params that the plug-in sets, and the messages that it clears
class EffectInstance : public MyHost::MyEffectInstance {
public:
    using MyHost::MyEffectInstance::MyEffectInstance;
    void paramChangedByPlugin(OFX::Host::Param::Instance* param) override
    {
        ++changes;
        MyHost::MyEffectInstance::paramChangedByPlugin(param);
    }
    OfxStatus clearPersistentMessage() override
    {
        ++clears;
        return MyHost::MyEffectInstance::clearPersistentMessage();
    }
    int changes = 0;
    int clears = 0;
};

class Host : public MyHost::Host {
public:
    explicit Host(bool natron)
    {
        _properties.setIntProperty(kOfxImageEffectPropSupportsOverlays, 1);
        if (natron) {
            _properties.setIntProperty(kNatronOfxHostIsNatron, 1);
        }
    }
    bool supportsDrawSuite() const override { return true; }
    OFX::Host::ImageEffect::Instance* newInstance(void* /*clientData*/,
                                                  OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                                  OFX::Host::ImageEffect::Descriptor& desc,
                                                  const std::string& context) override
    {
        return new EffectInstance(plugin, desc, context);
    }
};

// a viewer that counts what the overlay draws
class Viewer : public OFX::Host::ImageEffect::OverlayInteract {
public:
    explicit Viewer(OFX::Host::ImageEffect::Instance& effect)
        : OFX::Host::ImageEffect::OverlayInteract(effect) {}
#ifdef kOfxInteractPropViewportSize // removed in OFX 1.4
    void getViewportSize(double& width, double& height) const override { width = height = 1000.; }
#endif
    void getPixelScale(double& x, double& y) const override { x = y = 1.; }
    double getScreenPixelRatio() const override { return 1.; }
    void getBackgroundColour(double& r, double& g, double& b) const override { r = g = b = 0.; }
    bool getSuggestedColour(double& /*r*/, double& /*g*/, double& /*b*/) const override { return false; }
    OfxStatus swapBuffers() override { return kOfxStatOK; }
    OfxStatus redraw() override { return kOfxStatOK; }
    OfxStatus drawGetColour(OfxStandardColour /*c*/, OfxRGBAColourF* colour) override
    {
        *colour = { 1.f, 1.f, 1.f, 1.f };
        return kOfxStatOK;
    }
    OfxStatus drawSetColour(const OfxRGBAColourF* /*colour*/) override { return kOfxStatOK; }
    OfxStatus drawSetLineWidth(float /*width*/) override { return kOfxStatOK; }
    OfxStatus drawSetLineStipple(OfxDrawLineStipplePattern /*pattern*/) override { return kOfxStatOK; }
    OfxStatus drawText(const char* /*text*/, const OfxPointD* /*pos*/, int /*alignment*/) override { return kOfxStatOK; }
    OfxStatus drawPrimitive(OfxDrawPrimitive /*type*/, const OfxPointD* /*points*/, int /*count*/) override
    {
        ++_primitives;
        return kOfxStatOK;
    }

    bool draws()
    {
        _primitives = 0;
        drawAction(0., _scale, 0, &_picker);
        return _primitives > 0;
    }
    bool penDown(const OfxPointD& p) { return penDownAction(0., _scale, 0, &_picker, p, { 0, 0 }, 1.) == kOfxStatOK; }
    void penMotion(const OfxPointD& p) { penMotionAction(0., _scale, 0, &_picker, p, { 0, 0 }, 1.); }
    void penUp(const OfxPointD& p) { penUpAction(0., _scale, 0, &_picker, p, { 0, 0 }, 0.); }
    // whether a drag from p is trapped
    bool drags(const OfxPointD& p)
    {
        const bool down = penDown(p);
        penMotion({ p.x + 20., p.y + 10. });
        penUp({ p.x + 20., p.y + 10. });
        return down;
    }

private:
    const OfxPointD _scale = { 1., 1. };
    OfxRGBAColourD _picker = { -1., -1., -1., -1. };
    int _primitives = 0;
};

OfxPointD
getPoint(EffectInstance& effect, const char* name)
{
    OfxPointD p = { 0., 0. };
    OFX::Host::Param::Double2DInstance* param = dynamic_cast<OFX::Host::Param::Double2DInstance*>(effect.getParam(name));
    if (!param || param->get(p.x, p.y) != kOfxStatOK) {
        check(false, std::string("read ") + name);
    }
    return p;
}

int
getProperty(EffectInstance& effect, const char* param, const char* property)
{
    return effect.getParam(param)->getProperties().getIntProperty(property);
}

// the handles are drawn, and a drag of the center moves the image, only if shown
void
checkHandles(EffectInstance& effect, Viewer& viewer, const Plugin& plugin, bool shown, const std::string& when)
{
    const std::string what = when + (shown ? ": the handles are " : ": no handle is ");
    check(viewer.draws() == shown, what + "drawn");
    OfxPointD p = getPoint(effect, plugin.center);
    if (plugin.translate) {
        const OfxPointD translate = getPoint(effect, plugin.translate);
        p = { p.x + translate.x, p.y + translate.y };
    }
    const OfxPointD before = getPoint(effect, plugin.moved);
    const bool trapped = viewer.drags(p);
    check(trapped == shown && (getPoint(effect, plugin.moved).x != before.x) == shown, what + "dragged");
}

// whether the page lists the param
bool
isOnPage(EffectInstance& effect, const char* page, const std::string& param)
{
    const OFX::Host::Property::Set& props = effect.getParam(page)->getProperties();
    for (int i = 0; i < props.getDimension(kOfxParamPropPageChild); ++i) {
        if (props.getStringProperty(kOfxParamPropPageChild, i) == param) {
            return true;
        }
    }
    return false;
}

// the param after the given one on the page, or its first param for ""
std::string
nextOnPage(EffectInstance& effect, const char* page, const std::string& param)
{
    const OFX::Host::Property::Set& props = effect.getParam(page)->getProperties();
    bool found = param.empty();
    for (int i = 0; i < props.getDimension(kOfxParamPropPageChild); ++i) {
        const std::string child = props.getStringProperty(kOfxParamPropPageChild, i);
        if (found) {
            return child;
        }
        found = (child == param);
    }
    return "";
}

// as Natron does when a tab is opened, and another host when the group is unfolded or folded
void
openTransform(EffectInstance& effect, bool open)
{
    if (effect.getParam(kPage)) {
        effect.getParam(kPage)->getProperties().setIntProperty(kOfxParamPropEnabled, open);
        check(TestHost::instanceChanged(&effect, kPage), "change the tab");
    } else {
        check(TestHost::instanceChanged(&effect, kGroup), "fold or unfold the group");
    }
}

// a drag from p, which would set the param moved, sets nothing if the transform is closed before the pen moves, or,
// without Interactive Update, before it is released
void
checkInterruptedDrags(EffectInstance& effect, Viewer& viewer, const char* moved, const OfxPointD& p, bool interactive, const std::string& what)
{
    const OfxPointD start = getPoint(effect, moved);
    const auto isUnchanged = [&effect, moved, start]() {
        const OfxPointD now = getPoint(effect, moved);
        return now.x == start.x && now.y == start.y;
    };
    for (const bool reopened : { false, true }) { // before the pen is released
        check(viewer.penDown(p), what + "a drag starts");
        openTransform(effect, false);
        viewer.penMotion({ p.x + 20., p.y + 10. });
        if (reopened) {
            openTransform(effect, true);
            viewer.penMotion({ p.x + 40., p.y + 30. });
        }
        viewer.penUp({ p.x + 40., p.y + 30. });
        check(isUnchanged(), what + (reopened ? "it doesn't go on when the transform is opened again" : "it sets nothing once the transform is closed"));
        if (!reopened) {
            openTransform(effect, true);
            viewer.penMotion({ p.x + 60., p.y + 50. });
            check(isUnchanged(), what + "nor when it is opened again");
        }
    }
    if (!interactive) {
        viewer.penDown(p);
        viewer.penMotion({ p.x + 20., p.y + 10. });
        openTransform(effect, false);
        viewer.penUp({ p.x + 20., p.y + 10. });
        check(isUnchanged(), what + "a drag sets nothing if the transform is closed when the pen is released");
        openTransform(effect, true);
    }
}

void
testPage(EffectInstance& effect, Viewer& viewer, const Plugin& plugin)
{
    check(!effect.getParam(kGroup), "no group");
    if (!effect.getParam(kPage)) {
        check(false, "a page");
        return;
    }
    for (const char* param : plugin.transform) {
        check(isOnPage(effect, kPage, param) && !isOnPage(effect, "Controls", param), std::string(param) + " is on the page");
    }
    check(nextOnPage(effect, kPage, "") == plugin.transform[0], std::string(plugin.transform[0]) + " is the first");
    check(!isOnPage(effect, kPage, plugin.other) && isOnPage(effect, "Controls", plugin.other), std::string(plugin.other) + " isn't");
    check(getProperty(effect, kShowInteract, kOfxParamPropSecret) == 1, "Show Interact is hidden");
    openTransform(effect, false);
    checkHandles(effect, viewer, plugin, false, "first tab");
    effect.changes = effect.clears = 0;
    openTransform(effect, true);
    check(effect.changes == 0, "opening the tab sets no param");
    check(effect.clears == 0, "and clears no message");
    checkHandles(effect, viewer, plugin, true, "Transform tab");
    openTransform(effect, false);
    checkHandles(effect, viewer, plugin, false, "first tab again");
}

void
testGroup(EffectInstance& effect, Viewer& viewer, const Plugin& plugin)
{
    check(!effect.getParam(kPage), "no page");
    if (!effect.getParam(kGroup)) {
        check(false, "a group");
        return;
    }
    check(getProperty(effect, kGroup, kOfxParamPropGroupOpen) == 0, "the group is folded at first");
    std::vector<const char*> params = plugin.transform;
    params.push_back(kShowInteract);
    for (const char* param : params) {
        check(effect.getParam(param)->getProperties().getStringProperty(kOfxParamPropParent) == kGroup, std::string(param) + " is in the group");
    }
    check(nextOnPage(effect, "Controls", kGroup) == plugin.transform[0], std::string(plugin.transform[0]) + " is the first");
    check(effect.getParam(plugin.other)->getProperties().getStringProperty(kOfxParamPropParent) != kGroup, std::string(plugin.other) + " isn't");
    check(getProperty(effect, kShowInteract, kOfxParamPropSecret) == 0, "Show Interact is visible");
    check(getProperty(effect, kShowInteract, kOfxParamPropEvaluateOnChange) == 0, "and renders nothing");
    checkHandles(effect, viewer, plugin, false, "created");
    effect.clears = 0;
    openTransform(effect, true);
    check(effect.clears == 0, "a fold clears no message");
    checkHandles(effect, viewer, plugin, true, "unfolded");
    openTransform(effect, false);
    checkHandles(effect, viewer, plugin, false, "folded");
    // a host that doesn't tell of the folds
    for (const bool show : { true, false }) {
        effect.clears = 0;
        TestHost::setParam(&effect, std::string(kShowInteract) + (show ? "=1" : "=0"));
        check(effect.clears == 0, "Show Interact clears no message");
        checkHandles(effect, viewer, plugin, show, std::string("Show Interact ") + (show ? "checked" : "unchecked"));
    }
    openTransform(effect, false); // the user who checked it had unfolded the group
    checkHandles(effect, viewer, plugin, false, "folded again");
}

// ReadSVG's drags. The transform is closed.
void
testReadSVGDrags(EffectInstance& effect, Viewer& viewer)
{
    openTransform(effect, true);
    for (const bool interactive : { false, true }) {
        check(TestHost::setParam(&effect, std::string("transformInteractive=") + (interactive ? "1" : "0")), "set Interactive Update");
        const OfxPointD center = getPoint(effect, "transformCenter");
        const OfxPointD translate = getPoint(effect, "transformTranslate");
        checkInterruptedDrags(effect, viewer, "transformTranslate", { center.x + translate.x, center.y + translate.y },
                              interactive, interactive ? "interactive: " : "");
    }
    openTransform(effect, false);
}

// Text 7's interact, which converts the Center if it is relative to the frame. The transform is closed.
void
testRelative(EffectInstance& effect, Viewer& viewer)
{
    openTransform(effect, true);
    const OfxPointD canonical = getPoint(effect, "center");
    for (const bool relative : { false, true }) {
        check(TestHost::setParam(&effect, std::string("positionRelative=") + (relative ? "1" : "0")), "set Relative position");
        for (const bool interactive : { false, true }) {
            check(TestHost::setParam(&effect, std::string("interactive=") + (interactive ? "1" : "0")), "set Interactive Update");
            const std::string what = std::string(relative ? "relative" : "absolute") + (interactive ? ", interactive" : "") + ": ";
            const OfxPointD start = getPoint(effect, "center");
            check((start.x < 1.) == relative, what + "the Center is in its unit");
            checkInterruptedDrags(effect, viewer, "center", canonical, interactive, what);

            // the handle follows the pen, there and back
            check(viewer.drags(canonical) && getPoint(effect, "center").x != start.x, what + "a whole drag moves the Center");
            check(viewer.penDown({ canonical.x + 20., canonical.y + 10. }), what + "to the pen");
            viewer.penMotion(canonical);
            viewer.penUp(canonical);
            const OfxPointD end = getPoint(effect, "center");
            check(std::fabs(end.x - start.x) < 1e-3 && std::fabs(end.y - start.y) < 1e-3, what + "and back");
        }
    }
    // an interrupted relative drag leaves nothing behind for the next drag, which isn't relative
    viewer.penDown(canonical);
    openTransform(effect, false);
    viewer.penMotion({ canonical.x + 20., canonical.y + 10. });
    viewer.penUp({ canonical.x + 20., canonical.y + 10. });
    check(TestHost::setParam(&effect, "positionRelative=0"), "unset Relative position");
    openTransform(effect, true);
    checkHandles(effect, viewer, kText7, true, "absolute after an interrupted relative drag");
    openTransform(effect, false);
}

// Text 7's Auto size, which doesn't use the transform. The transform is closed.
void
testAutoSize(EffectInstance& effect, Viewer& viewer)
{
    openTransform(effect, true);
    for (const char* transform : { "1", "0" }) {
        // with Transform unchecked, the Center is still the pivot of Rotate, Scale and Skew
        const std::string what = std::string("Transform=") + transform;
        check(TestHost::setParam(&effect, std::string("transform=") + transform), "set Transform");
        checkHandles(effect, viewer, kText7, true, what);
        check(TestHost::setParam(&effect, "autoSize=1"), "set Auto size");
        checkHandles(effect, viewer, kText7, false, what + " and Auto size");
        check(getProperty(effect, kShowInteract, kOfxParamPropEnabled) == 0, "Show Interact is disabled");
        check(TestHost::setParam(&effect, "autoSize=0"), "unset Auto size");
        checkHandles(effect, viewer, kText7, true, what + " again");
    }
    std::vector<std::string> redrawing;
    viewer.getSlaveToParam(redrawing);
    check(std::find(redrawing.begin(), redrawing.end(), "autoSize") != redrawing.end(), "Auto size redraws the overlay");
    const OfxPointD start = getPoint(effect, "center");
    viewer.penDown(start);
    check(TestHost::setParam(&effect, "autoSize=1"), "set Auto size");
    viewer.penMotion({ start.x + 20., start.y + 10. });
    check(TestHost::setParam(&effect, "autoSize=0"), "unset Auto size");
    viewer.penUp({ start.x + 20., start.y + 10. });
    check(getPoint(effect, "center").x == start.x, "Auto size checked during a drag ends it");
    openTransform(effect, false);
}

// Text 7's pages in Natron, in their order
void
testPageOrder(EffectInstance& effect)
{
    std::string pages;
    for (const OFX::Host::Param::Instance* param : effect.getParamList()) {
        if (param->getType() == kOfxParamTypePage) {
            pages += " " + param->getName();
        }
    }
    check(pages == " Controls fontPage transformPage", "the pages are" + pages);
}

void
testText6(EffectInstance& effect, Viewer& viewer)
{
    check(!effect.getParam(kPage) && !effect.getParam(kGroup), "no page or group");
    checkHandles(effect, viewer, kText6, true, "created");
    check(TestHost::setParam(&effect, "autoSize=1"), "set Auto size");
    checkHandles(effect, viewer, kText6, true, "Auto size");
}

// creates an instance and its overlay, and checks them; svg is the file of ReadSVG
void
testPlugin(OFX::Host::ImageEffect::PluginCache& cache, const Plugin& plugin, bool natron, const std::string& svg)
{
    gPlugin = std::string(plugin.id).substr(std::string("net.fxarena.openfx.").size()) + " " + std::to_string(plugin.major);
    OFX::Host::ImageEffect::ImageEffectPlugin* p = cache.getPluginById(plugin.id, plugin.major);
    OFX::Host::auto_ptr<OFX::Host::ImageEffect::Instance> instance(p ? p->createInstance(kOfxImageEffectContextGeneral, nullptr) : nullptr);
    EffectInstance* effect = dynamic_cast<EffectInstance*>(instance.get());
    if (!effect) {
        check(false, "create an instance (is the plug-in in OFX_PLUGIN_PATH?)");
        return;
    }
    const TestHost::DestroyInstanceGuard destroyInstanceGuard(effect);
    const OfxStatus stat = effect->createInstanceAction();
    if ((stat != kOfxStatOK && stat != kOfxStatReplyDefault) ||
        (plugin.id == kReadSVG.id && !TestHost::setParam(effect, "filename=" + svg))) {
        check(false, "create the instance (status " + std::to_string(stat) + ") and set its file");
        return;
    }
    Viewer viewer(*effect); // deleted before the instance
    check(viewer.createInstanceAction() == kOfxStatOK, "create the overlay");
    if (plugin.transform.empty()) {
        testText6(*effect, viewer);
        return;
    }
    if (natron) {
        testPage(*effect, viewer, plugin);
    } else {
        testGroup(*effect, viewer, plugin);
    }
    if (plugin.id == kReadSVG.id) {
        testReadSVGDrags(*effect, viewer);
    }
    if (plugin.id == kText7.id && (effect->getParam(kPage) || effect->getParam(kGroup))) {
        if (natron) {
            testPageOrder(*effect);
        }
        testRelative(*effect, viewer);
        testAutoSize(*effect, viewer);
    }
}

} // namespace

int
main(int argc, char** argv)
{
    const std::string mode = (argc == 3) ? argv[1] : "";
    if (mode != "natron" && mode != "group") {
        std::fprintf(stderr, "Usage: %s natron|group <file.svg>\n", argv[0]);
        return 2;
    }

    Host host(mode == "natron");
    OFX::Host::ImageEffect::PluginCache imageEffectPluginCache(&host);
    TestHost::scanPlugins(imageEffectPluginCache, "transformOverlayV1");
    for (const Plugin* plugin : { &kReadSVG, &kText7, &kText6 }) {
        testPlugin(imageEffectPluginCache, *plugin, mode == "natron", argv[2]);
    }
    std::printf("transform_overlay %s: %d failed\n", mode.c_str(), gFailed);
    return gFailed ? 1 : 0;
}
