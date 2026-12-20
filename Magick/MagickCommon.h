#ifndef MagickCommon_h
#define MagickCommon_h

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <Magick++.h>
#ifdef __MINGW32__
// CMakeLists.txt defines _FILE_OFFSET_BITS=64 for MinGW: a 32-bit off_t means a struct stat smaller
// than what stat() fills
static_assert(sizeof(off_t) == 8, "build with -D_FILE_OFFSET_BITS=64, as ImageMagick does");
#endif
#ifdef IsNaN
#undef IsNaN
#endif
#include "ofxsImageEffect.h"
#include "ofxsParamHelpers.h"
#include "ofxsMacros.h"
#include "ofxsMultiThread.h"
#include "ofxsThreadSuite.h"
#include "CascadeMenu.h" // cascadeOption, stripCascadePrefix

// Destroys an ExceptionInfo of MagickCore::AcquireExceptionInfo(), as the deleter of a std::unique_ptr.
struct MagickExceptionInfoDeleter
{
    void operator()(MagickCore::ExceptionInfo* p) const { MagickCore::DestroyExceptionInfo(p); }
};
using MagickExceptionInfoPtr = std::unique_ptr<MagickCore::ExceptionInfo, MagickExceptionInfoDeleter>;

// The openmp param of the ImageMagick plug-ins: secret and ignored (#261, #266), kept so that old
// projects load. Each plug-in defines its own kParamOpenMPDefault
// and passes it to magickDefineOpenMPParam().
#define kParamOpenMP "openmp"
#define kParamOpenMPLabel "OpenMP"
#define kParamOpenMPHint "Kept for old projects, and ignored: ImageMagick runs on several threads for interactive renders and usually on one thread otherwise, unless the MAGICK_THREAD_LIMIT environment variable is set."

// Define the openmp param. Keep each plug-in's default: saved projects store only the values that
// differ from it.
inline void magickDefineOpenMPParam(OFX::ImageEffectDescriptor& desc,
                                    OFX::PageParamDescriptor* page,
                                    bool defaultValue,
                                    OFX::ELayoutHint layoutHint = OFX::eLayoutHintNormal,
                                    const char* hint = kParamOpenMPHint)
{
    OFX::BooleanParamDescriptor* param = desc.defineBooleanParam(kParamOpenMP);
    param->setLabel(kParamOpenMPLabel);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setIsSecret(true);
    param->setAnimates(false);
    if (layoutHint != OFX::eLayoutHintNormal) {
        param->setLayoutHint(layoutHint);
    }
    if (page) {
        page->addChild(*param);
    }
}

// Initialize ImageMagick once in the process, before the first render, and set its process-wide
// limits: no disk cache (an image over the memory limit fails to render), and one thread until a
// MagickThreads guard (below) changes it. ImageMagick reads MAGICK_DISK_LIMIT and
// MAGICK_THREAD_LIMIT itself: leave each limit to it when its variable is set.
// On ELF systems, it also keeps the OpenMP runtime loaded once the host unloads the bundle (#315):
// ImageMagick's idle pool threads stay in it, and a runtime that isn't NODELETE (Rocky 9's
// libgomp) would be unmapped under them, unless the host links it itself (as Natron does).
// Not on Windows: there it would pin Arena itself and fail mt_unload's "really unloaded" check
// (#284).
inline void magickInitialize()
{
    static const bool initialized = [] {
#ifdef __ELF__
        (void)OFX::ofxsPinOpenMPRuntime();
#endif
        Magick::InitializeMagick(nullptr);
        if (std::getenv("MAGICK_DISK_LIMIT") == nullptr) {
            Magick::ResourceLimits::disk(0);
        }
        if (std::getenv("MAGICK_THREAD_LIMIT") == nullptr) {
            Magick::ResourceLimits::thread(1);
        }
        return true;
    }();
    (void)initialized;
}

// ImageMagick's thread limit during a render, or during a reader's ImageMagick call (#265).
// ImageMagick sizes its per-thread arrays from the limit, then its parallel loops and the frees
// read it again: raising it during another call overflows them, and lowering it leaks their extra
// entries (whole images, for distort()'s resample filters). So the limit only changes when no other
// call in the bundle is active: to the host's thread count for an interactive render, to one
// thread otherwise, and back to one when the last call ends; a call that overlaps others keeps the
// current limit. The default constructor (readers, Texture, Sketch) never raises it. With
// MAGICK_THREAD_LIMIT set, the limit is the user's: nothing changes.
class MagickThreads
{
public:
    MagickThreads()
        : MagickThreads(false)
    {
    }

    explicit MagickThreads(const OFX::RenderArguments& args)
        : MagickThreads(args.interactiveRenderStatus && !args.sequentialRenderStatus)
    {
    }

    ~MagickThreads()
    {
        if (!_counted) {
            return;
        }
        State& state = getState();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (--state.active == 0) {
            Magick::ResourceLimits::thread(1);
        }
    }

    MagickThreads(const MagickThreads&) = delete;
    MagickThreads& operator=(const MagickThreads&) = delete;

private:
    explicit MagickThreads(bool severalThreads)
        : _counted(std::getenv("MAGICK_THREAD_LIMIT") == nullptr)
    {
        if (!_counted) {
            return;
        }
        // ask the host before locking: no host call under the lock
        const unsigned threads = severalThreads ? OFX::MultiThread::getNumCPUs() : 1;
        State& state = getState();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.active == 0) {
            // ImageMagick caps it at omp_get_max_threads() and its policy's resource:thread
            Magick::ResourceLimits::thread(threads);
        }
        ++state.active;
    }

    struct State
    {
        std::mutex mutex;
        int active = 0; // the renders and reader calls using ImageMagick
    };

    static State& getState()
    {
        static State state;
        return state;
    }

    const bool _counted;
};

#ifndef NOMAGICKSEED
// A seed from the frame at time, for MagickRandomSeed: floor(time) + offset, modulo 2^32 - 1, so in
// [0, 2^32 - 2] and the same on every platform. The seeds reach ImageMagick as an unsigned long,
// 32 bits on Windows and 64 elsewhere: a seed of 2^32 or more, or the frame's wrap through a
// negative long, gave different numbers on Windows, and 2^32 - 1 is ~0UL there, "seed at random".
// The modulo (rather than 2^32) keeps consecutive frames distinct across 0. The frames 0 to
// 2^32 - 2 - offset give floor(time) + offset, as before. Computed in double: fmod is exact, and
// time is never cast to an integer out of range (ES.46, ES.49 of the C++ Core Guidelines).
inline std::uint32_t
magickFrameSeed(double time, std::uint32_t offset)
{
    const double modulus = 4294967295.; // 2^32 - 1
    double seed = std::isfinite(time) ? std::fmod(std::floor(time), modulus) : 0.; // in (-modulus, modulus)
    seed = std::fmod(seed + offset, modulus); // exact: |seed + offset| < 2^33
    if (seed < 0.) {
        seed += modulus;
    }
    return static_cast<std::uint32_t>(seed);
}

// Seed ImageMagick's random numbers for the calls made while it exists. The seed
// (Magick::SetRandomSeed(), i.e. SetRandomSecretKey()) is process-wide: the plug-ins that seed it
// (Texture, Sketch) hold one from the seeding to the end of the calls that use it, under one lock,
// so that concurrent renders don't reseed each other. Its destructor, also when a call throws,
// resets the seed to ~0UL, which is ImageMagick's "seed at random": the other ImageMagick calls
// keep random numbers. The seed is 32 bits, the size of an unsigned long on Windows, so that it is
// the same on every platform; 2^32 - 1 (~0UL on Windows, "at random") is replaced by 0 everywhere.
class MagickRandomSeed
{
public:
    explicit MagickRandomSeed(std::uint32_t seed)
        : _lock(getMutex())
    {
        Magick::SetRandomSeed(seed == UINT32_MAX ? 0UL : static_cast<unsigned long>(seed));
    }

    ~MagickRandomSeed()
    {
        Magick::SetRandomSeed(~0UL);
    }

    MagickRandomSeed(const MagickRandomSeed&) = delete;
    MagickRandomSeed& operator=(const MagickRandomSeed&) = delete;

private:
    static std::mutex& getMutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    std::lock_guard<std::mutex> _lock;
};
#endif

// The base of the ImageMagick filters (MagickPluginHelperBase and the filters that render by
// themselves): their output is premultiplied, since they composite ImageMagick's straight colour
// over black and copy its alpha back, whatever the source's premultiplication. Say so in the clip
// preferences (#321): by default the output takes the label of the inputs ("unpremultiplied if
// any of the inputs are unpremultiplied", OFX 1.5.1, ofxClipPreferences.rst), so that the nodes
// that follow (the (Un)premult checkbox of a colour node, a writer) took it as unpremultiplied.
// A filter that overrides getClipPreferences must call MagickFilterEffect::getClipPreferences.
// The constructor initializes ImageMagick for the filter.
class MagickFilterEffect
    : public OFX::ImageEffect
{
public:
    explicit MagickFilterEffect(OfxImageEffectHandle handle)
        : OFX::ImageEffect(handle)
    {
        magickInitialize();
    }

    virtual void getClipPreferences(OFX::ClipPreferencesSetter &clipPreferences) OVERRIDE
    {
        clipPreferences.setOutputPremultiplication(OFX::eImagePreMultiplied);
    }

    // A render fails with a persistent message on a Choice value that is not an option
    // (ofxsRenderFailsUnless): a change clears it, since Nuke doesn't render again after an error.
    // A filter that overrides changedParam clears it too.
    virtual void changedParam(const OFX::InstanceChangedArgs &/*args*/, const std::string &/*paramName*/) OVERRIDE
    {
        clearPersistentMessage();
    }
};

// For the filters' constructors: their mandatory Source is RGBA. It is unconnected outside render,
// even if mandatory, and its components are then None. Each filter asserts it in its own
// constructor, so that a failure reports the filter's file and line.
inline bool magickSourceIsRGBA(const OFX::Clip* srcClip)
{
    return srcClip && (!srcClip->isConnected() || srcClip->getPixelComponents() == OFX::ePixelComponentRGBA);
}

// Describes the Font family menu of Text and Polaroid: a cascading menu in Natron (cascadeOption()),
// with an option per font of ImageMagick, in the order of MagickQueryFonts(). Its default is the
// option of defaultFont, else of the fallback DejaVu Sans (named DejaVu-Sans-Book or DejaVu-Sans,
// depending on the system, with ImageMagick 6 and 7 alike), else the first option.
inline void
describeMagickFontMenu(OFX::ChoiceParamDescriptor& param,
                       bool hostIsNatron,
                       const char* defaultFont)
{
    if (hostIsNatron) {
        param.setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
    }

    int defaultIndex = -1;
    int bookIndex = -1;
    int sansIndex = -1;
    std::size_t nFonts = 0;
    char** fonts = MagickCore::MagickQueryFonts("*", &nFonts);
    for (std::size_t i = 0; i < nFonts; ++i) {
        const std::string fontName = fonts[i];
        param.appendOption(hostIsNatron ? cascadeOption(fontName) : fontName);
        if (fontName == defaultFont) {
            defaultIndex = static_cast<int>(i);
        } else if (fontName == "DejaVu-Sans-Book") {
            bookIndex = static_cast<int>(i);
        } else if (fontName == "DejaVu-Sans") {
            sansIndex = static_cast<int>(i);
        }
    }
    for (std::size_t i = 0; i < nFonts; ++i) {
        MagickCore::MagickRelinquishMemory(fonts[i]);
    }
    MagickCore::MagickRelinquishMemory(fonts);

    const int index = (defaultIndex >= 0) ? defaultIndex : (bookIndex >= 0) ? bookIndex : sansIndex;
    if (index >= 0) {
        param.setDefault(index);
    }
}

// The font that Text and Polaroid render at time: the Font string, or, if it is empty, the option of
// the Font family menu, without the prefix of Natron's cascading menu ("A/Arial"), or defaultFont if
// there is neither (no font installed). For render only: it fails the render (ofxsRenderFailsUnless)
// if the menu's value is not one of its options while the Font string is empty (the render reads the
// menu only then), or if the font is not the name of a font of ImageMagick's type list (a project saved
// on another machine). ImageMagick's draw looks a font up by that name only (not by its family) and
// substitutes nothing: for any other name, a generic family (sans-serif) or defaultFont included, it
// fails with the warning UnableToReadFont.
inline std::string
magickFontForRender(OFX::ImageEffect& effect,
                    const OFX::ChoiceParam& fontMenu,
                    const OFX::StringParam& fontString,
                    double time,
                    bool hostIsNatron,
                    const char* defaultFont)
{
    std::string font = fontString.getValueAtTime(time);
    if ( font.empty() ) {
        const int nOptions = fontMenu.getNOptions();
        const int option = fontMenu.getValueAtTime(time);
        const bool known = (option >= 0) && (option < nOptions);
        // (a menu without options, if no font is installed, selects nothing)
        OFX::ofxsRenderFailsUnless(effect, known || (nOptions == 0), "Unknown font family option");
        if (known) {
            fontMenu.getOption(option, font);
        }
    }
    if (hostIsNatron) {
        stripCascadePrefix(font);
    }
    if ( font.empty() ) {
        font = defaultFont;
    }
    bool installed = false;
    MagickExceptionInfoPtr exception(MagickCore::AcquireExceptionInfo());
    std::size_t n = 0;
    const MagickCore::TypeInfo** types = MagickCore::GetTypeInfoList("*", &n, exception.get());
    for (std::size_t i = 0; types && (i < n) && !installed; ++i) {
        // as ImageMagick compares the names, regardless of case
        installed = types[i]->name && ( MagickCore::LocaleCompare( types[i]->name, font.c_str() ) == 0 );
    }
    if (types) {
        MagickCore::RelinquishMagickMemory( static_cast<void*>(types) );
    }
    OFX::ofxsRenderFailsUnless(effect, installed, ("Font family '" + font + "' is not installed").c_str());

    return font;
}

#endif // MagickCommon_h
