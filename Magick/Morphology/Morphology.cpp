#include "MagickPlugin.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

using namespace OFX;
OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "MorphologyOFX"
#define kPluginGrouping "Extra/Misc"
#define kPluginIdentifier "net.fxarena.openfx.Morphology"
#define kPluginDescription "Morphology modifies an image in various ways based on the nearby neighbourhood of the other pixels that surround it. This in turn can provide a huge range of effects, Shape expansion and contraction (dilate/erode), to distance from edge, to thining down to a skeleton, or mid-line axis. For more information read  https://imagemagick.org/Usage/morphology/#basic"
#define kPluginVersionMajor 2 // 2: unpremultiply the source before ImageMagick (see PackedImage::PackedSrc)
#define kPluginVersionMinor 0

#define kSupportsTiles 0
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe
#define kHostFrameThreading false
#define kHostMasking true
#define kHostMixing true

#define kParamIterations "iterations"
#define kParamIterationsLabel "Iterations"
#define kParamIterationsHint "Iterations used"
#define kParamIterationsDefault 1

#define kParamMethod "method"
#define kParamMethodLabel "Method"
#define kParamMethodHint "Method used for Morphology. https://imagemagick.org/Usage/morphology/#basic"
#define kParamMethodDefault 3 // Dilate

#define kParamKernel "kernel"
#define kParamKernelLabel "kernel"
#define kParamKernelHint "Kernel used for Morphology, see https://imagemagick.org/Usage/morphology/#basic.\nIn previews below full size (proxy, viewer zoom), the sizes of the named kernels (the radius in Octagon:3, the radius and sigma in Gaussian:0x2) are scaled so that the preview matches the final render. With the Distance and IterativeDistance methods, the distance per pixel of the Chebyshev, Manhattan, Octagonal and Euclidean kernels (the 50% in Euclidean:4x50%, or the default 100 when no scale is given) is scaled too. User-defined matrices, and the other named kernels given without sizes (their default size), are not scaled."
#define kParamKernelDefault "Octagon:3"

const char* const kSpaces = " \t\r\n";

// The name of a kernel of a kernel list: what precedes colon in item, without the spaces around
// it, in lower case; empty if there is none.
std::string
kernelName(const std::string& item, std::string::size_type colon)
{
    const std::string::size_type first = item.find_first_not_of(kSpaces);
    if (first >= colon) {
        return std::string();
    }
    const std::string::size_type last = item.find_last_not_of(kSpaces, colon - 1);
    std::string name = item.substr(first, last + 1 - first);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}

// The distance kernels (name in lower case): their values are the distance to the centre times
// their scale argument, the distance per pixel.
bool
isDistanceKernel(const std::string& name)
{
    return name == "chebyshev" || name == "manhattan" || name == "octagonal" || name == "euclidean";
}

// The leading arguments of the ImageMagick named kernel name (in lower case, as in "name:args",
// https://imagemagick.org/Usage/morphology/#kernel) that are sizes in pixels: first the radii (or
// width and height), then the sigmas. The scale and angle arguments that follow are not sizes. No
// sizes for the other kernels (the fixed 3x3 ones, unknown names), which keep their arguments.
// fractional: ImageMagick uses the radii as they are (Disk, Ring and Peaks compare the squared
// distance with them); the other kernels truncate them to an integer.
struct KernelSizes
{
    int radii;
    int sigmas;
    bool fractional;
};

KernelSizes
kernelSizeArgs(const std::string& name, const std::string& args)
{
    if (name == "square" || name == "diamond" || name == "octagon" || name == "plus" || name == "cross" ||
        isDistanceKernel(name) || name == "binomial") {
        return {1, 0, false}; // radius[,scale]
    }
    if (name == "disk") {
        return {1, 0, true}; // radius[,scale]
    }
    if (name == "gaussian" || name == "log" || name == "blur" || name == "comet") {
        return {1, 1, false}; // radius,sigma[,angle] (Comet's radius is its length)
    }
    if (name == "dog") {
        return {1, 2, false}; // radius,sigma1[,sigma2]
    }
    if (name == "ring" || name == "peaks") {
        return {2, 0, true}; // radius1,radius2[,scale], in either order
    }
    if (name == "rectangle") {
        // widthxheight; with an origin (+x+y), which must stay inside, leave it as it is
        return {args.find_first_of("+-") == std::string::npos ? 2 : 0, 0, false};
    }
    return {0, 0, false};
}

// One kernel of scaleKernel(): the sizes of a named kernel multiplied by scale.
std::string
scaleKernelItem(const std::string& item, double scale)
{
    // the name: what precedes the ':', without spaces around it
    const std::string::size_type colon = item.find(':');
    if (colon == std::string::npos) {
        return item;
    }
    const std::string name = kernelName(item, colon);
    if (name.empty()) {
        return item;
    }
    const KernelSizes sizes = kernelSizeArgs(name, item.substr(colon + 1));

    // the size arguments: digits, with at most one '.' (not strtod, which reads "0x1" as hex)
    struct Number
    {
        std::string::size_type begin, end;
        double value;
    };
    std::vector<Number> numbers;
    const auto isDigit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    std::string::size_type i = colon + 1;
    while (i < item.size() && static_cast<int>(numbers.size()) < sizes.radii + sizes.sigmas) {
        if (!isDigit(item[i]) && !(item[i] == '.' && i + 1 < item.size() && isDigit(item[i + 1]))) {
            ++i;
            continue;
        }
        std::string::size_type j = i;
        bool dot = false;
        while (j < item.size() && (isDigit(item[j]) || (item[j] == '.' && !dot))) {
            dot = dot || item[j] == '.';
            ++j;
        }
        std::istringstream in(item.substr(i, j - i));
        in.imbue(std::locale::classic());
        Number number = {i, j, 0.};
        in >> number.value;
        numbers.push_back(number);
        i = j;
    }
    if (numbers.empty()) {
        return item;
    }
    const int radii = std::min(sizes.radii, static_cast<int>(numbers.size()));
    // the largest radius (the outer one of Ring and Peaks)
    int largest = 0;
    for (int k = 1; k < radii; ++k) {
        if (numbers[k].value > numbers[largest].value) {
            largest = k;
        }
    }

    std::string scaled = item.substr(0, numbers[0].begin);
    for (std::size_t k = 0; k < numbers.size(); ++k) {
        const double value = numbers[k].value;
        double v = value * scale; // a sigma, or the inner radius of Ring and Peaks: not clamped
        if (static_cast<int>(k) < radii) {
            if (!sizes.fractional) {
                v = std::floor(v + 0.5); // rounded, not truncated by ImageMagick
            }
            if (!sizes.fractional || static_cast<int>(k) == largest) {
                v = value < 1. ? value : std::max(1., v);
            }
        }
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << v;
        scaled += out.str();
        scaled += item.substr(numbers[k].end, (k + 1 < numbers.size() ? numbers[k + 1].begin : item.size()) - numbers[k].end);
    }
    return scaled;
}

// ImageMagick's scale of the distance kernels when none is given (ParseKernelName())
const double kDistanceKernelDefaultScale = 100.;

// value as a decimal number, without an exponent: in a geometry, the '+' of "2e+06" also starts
// an offset
std::string
decimal(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(6) << value;
    std::string text = out.str();
    text.erase(text.find_last_not_of('0') + 1);
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    return text;
}

// One kernel of scaleKernel(), for the Distance and IterativeDistance methods (#334): the
// distance per pixel of a distance kernel ("name[:radius][{x|,}arg[%|!]]") is that of the final
// render (scale is the render scale, arg the kernel's scale argument), i.e. arg is:
// - a value (ImageMagick's units, kDistanceKernelDefaultScale if it is not given), or with '%' a
//   percentage of the range: divided by the render scale;
// - with '!', the distance in pixels at which the range is reached (QuantumRange/(arg+1) per
//   pixel): arg+1 is multiplied by the render scale.
// The radius is left to scaleKernelItem(). Without a radius, the radius 0 (ImageMagick's default)
// is inserted before arg, so that scaleKernelItem() doesn't take arg for the radius; with '%', arg
// as written, since ParseGeometry() then takes arg as the radius too. The other kernels are
// unchanged.
std::string
scaleDistanceKernelItem(const std::string& item, double scale)
{
    const std::string::size_type colon = std::min(item.find(':'), item.size());
    if (!isDistanceKernel(kernelName(item, colon))) {
        return item;
    }
    // as ImageMagick's ParseKernelName() and ParseGeometry() read the arguments: the spaces, ','
    // and ':' after the name are skipped, the radius ends at a separator, and the flags apply
    // wherever they are
    const std::string args = colon < item.size() ? item.substr(colon + 1) : std::string();
    const std::string::size_type begin = std::min(args.find_first_not_of(" \t\r\n,:"), args.size());
    const std::string::size_type separator = std::min(args.find_first_of("xX,/:", begin), args.size());
    std::string::size_type i = std::min(args.find_first_not_of(kSpaces, separator + 1), args.size());
    std::string::size_type j = i;
    while (j < args.size() && (std::isdigit(static_cast<unsigned char>(args[j])) || args[j] == '.')) {
        ++j;
    }
    const bool percent = args.find('%') != std::string::npos;
    std::string radius = args.substr(begin, separator - begin);
    if (radius.find_first_not_of(kSpaces) == std::string::npos) {
        radius = separator < args.size() && percent ? args.substr(i, j - i) : std::string("0");
    }
    double value = kDistanceKernelDefaultScale;
    if (separator < args.size()) {
        std::istringstream in(args.substr(i, j - i));
        in.imbue(std::locale::classic());
        if (!(in >> value)) {
            return item; // not a number (e.g. an offset): leave it to ImageMagick
        }
    } else if (percent || args.find('!') != std::string::npos) {
        return item; // a flag without a scale: ImageMagick ignores it, a scale added here would not
    }
    const std::string scaled = decimal(args.find('!') != std::string::npos ? std::max(0., (value + 1.) * scale - 1.)
                                       : value / scale);
    if (separator < args.size()) {
        return item.substr(0, colon + 1) + args.substr(0, begin) + radius + args.substr(separator, i - separator) +
               scaled + args.substr(j);
    }
    return item.substr(0, colon) + ':' + args.substr(0, begin) + radius + 'x' + scaled;
}

// kernel (a list separated by ';') at the render scale scale (#322): the sizes of its named
// kernels are multiplied by scale, so that a preview matches the final render. ImageMagick
// replaces a radius below 1 by its default (3 for Rectangle, about 4.3 for Disk, one computed
// from the sigma for Gaussian), so a radius of at least 1 stays at least 1, and a radius below 1
// (0 is "auto") is unchanged; the radii that ImageMagick truncates are rounded to the nearest
// integer, so that a Square stays centred. Ring and Peaks keep at least 1 for their outer radius
// only (their inner radius may be below 1, and equal radii make an empty ring). A sigma is not
// clamped. With distance (the Distance and IterativeDistance methods), the distance per pixel of
// the distance kernels is scaled too (scaleDistanceKernelItem()). The rest is unchanged.
std::string
scaleKernel(const std::string& kernel, double scale, bool distance)
{
    std::string scaled;
    std::string::size_type start = 0;
    std::string::size_type end;
    do {
        end = std::min(kernel.find(';', start), kernel.size());
        if (start > 0) {
            scaled += ';';
        }
        const std::string item = kernel.substr(start, end - start);
        scaled += scaleKernelItem(distance ? scaleDistanceKernelItem(item, scale) : item, scale);
        start = end + 1;
    } while (end < kernel.size());
    return scaled;
}

class MorphologyPlugin
    : public MagickPluginHelper<kSupportsRenderScale>
{
public:
    MorphologyPlugin(OfxImageEffectHandle handle, bool unpremultSrc)
        : MagickPluginHelper<kSupportsRenderScale>(handle, unpremultSrc)
        , _iterations(NULL)
        , _method(NULL)
        , _kernel(NULL)
    {
        _iterations = fetchIntParam(kParamIterations);
        _method = fetchChoiceParam(kParamMethod);
        _kernel = fetchStringParam(kParamKernel);
        assert(_iterations && _method && _kernel);
    }

    virtual void render(const OFX::RenderArguments &args,
                        Magick::Image &image) OVERRIDE FINAL
    {
        std::string kernel;
        int methodValue,iterations;
        _iterations->getValueAtTime(args.time, iterations);
        _method->getValueAtTime(args.time, methodValue);
        ofxsRenderFailsUnless(*this, (methodValue >= 0) && ( methodValue < _method->getNOptions() ), "Unknown method");
        _kernel->getValueAtTime(args.time, kernel);
        MagickCore::MorphologyMethod method = MagickCore::UndefinedMorphology;
        switch (methodValue) {
        case 0:
            method = MagickCore::ConvolveMorphology;
            break;
        case 1:
            method = MagickCore::CorrelateMorphology;
            break;
        case 2:
            method = MagickCore::ErodeMorphology;
            break;
        case 3:
            method = MagickCore::DilateMorphology;
            break;
        case 4:
            method = MagickCore::ErodeIntensityMorphology;
            break;
        case 5:
            method = MagickCore::DilateIntensityMorphology;
            break;
        case 6:
            method = MagickCore::DistanceMorphology;
            break;
        case 7:
            method = MagickCore::OpenMorphology;
            break;
        case 8:
            method = MagickCore::CloseMorphology;
            break;
        case 9:
            method = MagickCore::OpenIntensityMorphology;
            break;
        case 10:
            method = MagickCore::CloseIntensityMorphology;
            break;
        case 11:
            method = MagickCore::SmoothMorphology;
            break;
        case 12:
            method = MagickCore::EdgeInMorphology;
            break;
        case 13:
            method = MagickCore::EdgeOutMorphology;
            break;
        case 14:
            method = MagickCore::EdgeMorphology;
            break;
        case 15:
            method = MagickCore::TopHatMorphology;
            break;
        case 16:
            method = MagickCore::BottomHatMorphology;
            break;
        case 17:
            method = MagickCore::HitAndMissMorphology;
            break;
        case 18:
            method = MagickCore::ThinningMorphology;
            break;
        case 19:
            method = MagickCore::ThickenMorphology;
            break;
        case 20:
            method = MagickCore::VoronoiMorphology;
            break;
        case 21:
            method = MagickCore::IterativeDistanceMorphology;
            break;
        }
        if (args.renderScale.x != 1.) {
            kernel = scaleKernel(kernel, args.renderScale.x,
                                 method == MagickCore::DistanceMorphology || method == MagickCore::IterativeDistanceMorphology);
        }
#if MagickLibVersion >= 0x700
        // IM7 applies every method to alpha too (Distance made the output transparent). IM6 did
        // that only for the convolutions and the intensity methods, and applied the others to its
        // default channels, RGB: keep the IM6 behaviour
        switch (method) {
        case MagickCore::ConvolveMorphology:
        case MagickCore::CorrelateMorphology: {
            // IM6 convolved the opacity (1-alpha) and IM7 convolves alpha, so they differ unless
            // the kernel sums to 1 (with Sobel, the output was transparent). Convolve a negated
            // copy of alpha, as IM6 did, and put it back
            Magick::Image opacity(image);
            opacity.channel(Magick::AlphaChannel);
            opacity.negate();
            // opacity has no alpha channel: give its border the opacity IM6 read from the virtual
            // pixels (1 for Transparent, 0 for the opaque colours)
            switch (image.virtualPixelMethod()) {
            case Magick::TransparentVirtualPixelMethod:
                opacity.virtualPixelMethod(Magick::WhiteVirtualPixelMethod);
                break;
            case Magick::BlackVirtualPixelMethod:
            case Magick::GrayVirtualPixelMethod:
            case Magick::WhiteVirtualPixelMethod:
                opacity.virtualPixelMethod(Magick::BlackVirtualPixelMethod);
                break;
            case Magick::BackgroundVirtualPixelMethod:
            case Magick::CheckerTileVirtualPixelMethod:
            case Magick::HorizontalTileVirtualPixelMethod: // background above and below
            case Magick::VerticalTileVirtualPixelMethod: // background left and right
                opacity.backgroundColor(Magick::ColorGray(1. - Magick::ColorRGB(image.backgroundColor()).alpha()));
                opacity.virtualPixelMethod(image.virtualPixelMethod());
                break;
            default:
                // Random may differ from IM6: the two passes draw their virtual pixels independently
                opacity.virtualPixelMethod(image.virtualPixelMethod());
                break;
            }
            opacity.morphology(method, kernel, iterations);
            opacity.negate();
            image.morphology(method, kernel, iterations);
            image.composite(opacity, 0, 0, Magick::CopyAlphaCompositeOp);
            break;
        }
        case MagickCore::ErodeIntensityMorphology:
        case MagickCore::DilateIntensityMorphology:
        case MagickCore::OpenIntensityMorphology:
        case MagickCore::CloseIntensityMorphology:
            image.morphology(method, kernel, iterations);
            break;
        default:
            image.morphologyChannel(Magick::ChannelType(Magick::RedChannel | Magick::GreenChannel | Magick::BlueChannel),
                                    method, kernel, iterations);
            break;
        }
#else
        image.morphology(method, kernel, iterations);
#endif
    }
private:
    IntParam *_iterations;
    ChoiceParam *_method;
    StringParam *_kernel;
};

mDeclarePluginFactoryVersioned(MorphologyPluginFactory, {}, {});

template<unsigned int majorVersion>
void MorphologyPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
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
void MorphologyPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                ContextEnum context)
{
    OFX::PageParamDescriptor *page = MorphologyPlugin::describeInContextBegin(desc, context);
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamIterations);
        param->setLabel(kParamIterationsLabel);
        param->setHint(kParamIterationsHint);
        param->setRange(1,100);
        param->setDisplayRange(1, 10);
        param->setDefault(kParamIterationsDefault);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamMethod);
        param->setLabel(kParamMethodLabel);
        param->setHint(kParamMethodHint);
        param->appendOption("Convolve");
        param->appendOption("Correlate");
        param->appendOption("Erode");
        param->appendOption("Dilate");
        param->appendOption("ErodeIntensity");
        param->appendOption("DilateIntensity");
        param->appendOption("Distance");
        param->appendOption("Open");
        param->appendOption("Close");
        param->appendOption("OpenIntensity");
        param->appendOption("CloseIntensity");
        param->appendOption("Smooth");
        param->appendOption("EdgeIn");
        param->appendOption("EdgeOut");
        param->appendOption("Edge");
        param->appendOption("TopHat");
        param->appendOption("BottomHat");
        param->appendOption("HitAndMiss");
        param->appendOption("Thinning");
        param->appendOption("Thicken");
        param->appendOption("Voronoi");
        param->appendOption("IterativeDistance");
        param->setDefault(kParamMethodDefault);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamKernel);
        param->setLabel(kParamKernelLabel);
        param->setHint(kParamKernelHint);
        param->setStringType(eStringTypeMultiLine);
        param->setDefault(kParamKernelDefault);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    MorphologyPlugin::describeInContextEnd(desc, context, page);
}

template<unsigned int majorVersion>
ImageEffect* MorphologyPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    // versions before 2 fed premultiplied pixels to ImageMagick: keep their output
    return new MorphologyPlugin(handle, majorVersion >= 2);
}

static MorphologyPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
// version 1, kept for old projects: it feeds premultiplied pixels to ImageMagick (see createInstance())
static MorphologyPluginFactory<1> p1(kPluginIdentifier, 1);
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
