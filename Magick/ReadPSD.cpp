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

#include "MagickCommon.h"
#include "PackedImage.h"
#include "ReadFile.h" // Arena::FilePtr
#include "ofxsFileOpen.h" // OFX::fopen_utf8

#include <iostream>
#include <string>
#include <sys/stat.h>
#include "GenericReader.h"
#include "GenericOCIO.h"
#include "ofxsMacros.h"
#include <mutex>
#include "ofxsImageEffect.h"
#include "ofxsMultiPlane.h"
#define CMS_NO_REGISTER_KEYWORD
#include <lcms2.h>
#include <dirent.h>
#include <ofxNatron.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

#define kPluginName "ReadPSD"
#define kPluginGrouping "Image/Readers"
#define kPluginIdentifier "net.fxarena.openfx.ReadPSD"
#define kPluginVersionMajor 2
// 2.8 (#74 and #319, fixed in place: the old behaviours were bugs, and the XCF menu crashed):
// - XCF, hosts other than Natron: the layer menu maps to the right layers (it was off by one, and the
//   top layer crashed), and Default is the layers merged (it was the bottom layer)
// - XCF, every host (Natron too): the output size is the canvas from the file header (it was the
//   largest layer's size, which cut a canvas that no layer covers)
// - PSD and XCF, every host, with ImageMagick 6: layers at negative offsets are placed correctly (they
//   landed at e.g. +20,+10 instead of -20,-10; ImageMagick 7 already placed them correctly)
// - XCF: the merged Default skips hidden layers and uses the layers' blend modes
// - XCF, Natron: the menu starts with Default, the layers merged (it was the bottom layer); a picked
//   layer is kept (Natron restores it by name)
#define kPluginVersionMinor 8
#define kPluginEvaluation 92

#define kSupportsRGBA true
#define kSupportsRGB false
#define kSupportsXY false
#define kSupportsAlpha false
#define kSupportsTiles false
#define kIsMultiPlanar true

#define kParamICC "icc"
#define kParamICCLabel "Color management"
#define kParamICCHint "Enable/Disable ICC color management\n\nRequires installed ICC v2/v4 color profiles."
#define kParamICCDefault false

#define kParamICCIn "iccIn"
#define kParamICCInLabel "Input color profile"
#define kParamICCInHint "ICC input profile\n\nIf profile colorspace differs from image colorspace then a colorspace convert will happen."
#define kParamICCInSelected "iccInSelected"

// the default output and RGB profile: the descriptions of sRGB, as colord, as macOS, Windows and
// most others, and as ghostscript name it (the menus default to the first one found)
#define kParamICCSRGBNames { "sRGB", "sRGB IEC61966-2.1", "Artifex Software sRGB ICC Profile" }
#define kParamICCOut "iccOut"
#define kParamICCOutLabel "Output color profile"
#define kParamICCOutHint "ICC RGB output profile\n\nIf image is CMYK/GRAY a colorspace convert will happen."
#define kParamICCOutDefault kParamICCSRGBNames
#define kParamICCOutSelected "iccOutSelected"

#define kParamICCRGB "iccRGB"
#define kParamICCRGBLabel "Default RGB profile"
#define kParamICCRGBHint "Default RGB profile\n\nUsed when a RGB image is missing an embedded color profile."
#define kParamICCRGBDefault kParamICCSRGBNames
#define kParamICCRGBSelected "iccRGBSelected"

#define kParamICCCMYK "iccCMYK"
#define kParamICCCMYKLabel "Default CMYK profile"
#define kParamICCCMYKHint "Default CMYK profile\n\nUsed when a CMYK image is missing an embedded color profile."
#define kParamICCCMYKDefault { "U.S. Web Coated (SWOP) v2" } // Adobe's
#define kParamICCCMYKSelected "iccCMYKSelected"

#define kParamICCGRAY "iccGRAY"
#define kParamICCGRAYLabel "Default GRAY profile"
#define kParamICCGRAYHint "Default GRAY profile\n\nUsed when a GRAY image is missing an embedded color profile."
#define kParamICCGRAYDefault { "Gray linear" }
#define kParamICCGRAYSelected "iccGRAYSelected"

#define kParamICCRender "renderingIntent"
#define kParamICCRenderLabel "Rendering intent"
#define kParamICCRenderHint "Rendering intent specifies the style of reproduction to be used."
#define kParamICCRenderDefault 2 //Perceptual

#define kParamICCBlack "blackPoint"
#define kParamICCBlackLabel "Black point"
#define kParamICCBlackHint "Enable/Disable black point compensation"
#define kParamICCBlackDefault false

#define kParamImageLayer "layer"
#define kParamImageLayerLabel "Image layer"
#define kParamImageLayerHint "Select image layer\n\nDefault is the merged image: the composite saved in a PSD file, or the layers of an XCF file merged. In Natron, the menu lists the layers of the file. The recommended way to access layers is through a merge/shuffle node (multi-plane)."
#define kParamImageLayerDefault 0

#define kParamOffsetLayer "offset"
#define kParamOffsetLayerLabel "Offset layers"
#define kParamOffsetLayerHint "Enable/Disable layer offset"
#define kParamOffsetLayerDefault true

using namespace OFX;
using namespace OFX::IO;

#ifdef OFX_IO_USING_OCIO
namespace OCIO = OCIO_NAMESPACE;
#endif

OFXS_NAMESPACE_ANONYMOUS_ENTER

static bool gHostIsNatron   = false;

// What the frames that ImageMagick reads from a file are: PSD files start with the composite that
// Photoshop saves (frame 0), followed by the layers; XCF files have no composite, their frames are the
// layers, bottom first (IM6 and IM7 alike).
static bool
hasComposite(const std::vector<Magick::Image>& frames)
{
    return !frames.empty() && frames[0].format() == "Adobe Photoshop bitmap";
}

// The offset of a layer, signed. Don't use page().xOff()/yOff(): with IM6, Magick::Geometry keeps the
// magnitude there and the sign in xNegative()/yNegative(), so a layer at -20,-10 would land at +20,+10.
// MagickCore's page.x/y is signed with IM6 and IM7.
static void
layerOffset(const Magick::Image& frame, int* x, int* y)
{
    *x = (int)frame.constImage()->page.x;
    *y = (int)frame.constImage()->page.y;
}

// The canvas size of an XCF file, from its header ("gimp xcf file" or "gimp xcf vNNN", NUL, then the width
// and height, big-endian). ImageMagick's XCF coder drops it: its frames are only the layers, each with its
// own size and offset, so a canvas without a layer covering it would be cut to the largest layer.
static bool
readXCFCanvas(const std::string& filename, int* width, int* height)
{
    // fopen_utf8: std::ifstream takes the ANSI code page on Windows, not the UTF-8 path (#352)
    const Arena::FilePtr f(OFX::fopen_utf8(filename.c_str(), "rb"));
    unsigned char h[22];
    if ( !f || std::fread(h, 1, sizeof(h), f.get()) != sizeof(h) || std::memcmp(h, "gimp xcf ", 9) != 0 || h[13] != 0 ) {
        return false;
    }
    const unsigned w = ((unsigned)h[14] << 24) | ((unsigned)h[15] << 16) | ((unsigned)h[16] << 8) | h[17];
    const unsigned hh = ((unsigned)h[18] << 24) | ((unsigned)h[19] << 16) | ((unsigned)h[20] << 8) | h[21];
    // GIMP's limit is 524288; ImageMagick's XCF coder rejects more than 262144
    if (w == 0 || hh == 0 || w > 524288 || hh > 524288) {
        return false;
    }
    *width = (int)w;
    *height = (int)hh;
    return true;
}

// The size of a file's image, from its frames: the XCF canvas if known (an XCF's frames are only its
// layers), else the largest frame (for a PSD, the composite). 0x0 without frames.
static void
imageSize(const std::vector<Magick::Image>& frames, int xcfWidth, int xcfHeight, int* width, int* height)
{
    if (xcfWidth > 0 && xcfHeight > 0) {
        *width = xcfWidth;
        *height = xcfHeight;
        return;
    }
    *width = *height = 0;
    for (size_t i = 0; i < frames.size(); ++i) {
        *width = std::max(*width, (int)frames[i].columns());
        *height = std::max(*height, (int)frames[i].rows());
    }
}

// Read all the frames of a file. Returns false if ImageMagick could not read it (frames may then hold
// some of them).
static bool
readImageFrames(const std::string& filename, std::vector<Magick::Image>* frames)
{
    try {
        Magick::readImages(frames, filename);
    }
    catch(const Magick::Warning &) {
        // Magick++ throws warnings after the frames were read: not a read error
    }
    catch(const Magick::Error &) {
        return false;
    }
    return true;
}

// Ping all the frames of a file, as readImageFrames() reads them: the same frames, with their sizes
// and offsets, but no pixels and (PSD layers) no labels. ImageMagick's PSD coder then skips the
// pixels; its XCF coder (IM6 and IM7) still decodes the layers (see getFrameBounds()). Magick++ 6 has no pingImages(), and
// Magick::Image::ping() keeps the first frame only: this is MagickCore's PingImage(), which IM6 and
// IM7 declare alike, and which handles the filename as Magick::readImages() does (ReadImage()).
// Returns false if ImageMagick could not read the file (frames may then hold some of them).
static bool
pingImageFrames(const std::string& filename, std::vector<Magick::Image>* frames)
{
    struct ImageInfoDeleter {
        void operator()(MagickCore::ImageInfo* p) const { MagickCore::DestroyImageInfo(p); }
    };
    struct ExceptionInfoDeleter {
        void operator()(MagickCore::ExceptionInfo* p) const { MagickCore::DestroyExceptionInfo(p); }
    };
    struct ImageListDeleter {
        void operator()(MagickCore::Image* p) const { MagickCore::DestroyImageList(p); }
    };
    std::unique_ptr<MagickCore::ImageInfo, ImageInfoDeleter> info(MagickCore::CloneImageInfo(nullptr));
    std::unique_ptr<MagickCore::ExceptionInfo, ExceptionInfoDeleter> exception(MagickCore::AcquireExceptionInfo());
    MagickCore::CopyMagickString(info->filename, filename.c_str(), sizeof(info->filename));
    std::unique_ptr<MagickCore::Image, ImageListDeleter> list(MagickCore::PingImage(info.get(), exception.get()));
    // each frame, taken off the list, is then owned by its Magick::Image
    while (list) {
        MagickCore::Image* rest = list.release();
        std::unique_ptr<MagickCore::Image, ImageListDeleter> first(MagickCore::RemoveFirstImageFromList(&rest));
        list.reset(rest);
        frames->emplace_back(first.get());
        first.release();
    }
    // as Magick++: a warning is not a read error
    return exception->severity < MagickCore::ErrorException;
}

// frameForLayerChoice() results that are not a frame index
static const int kNoFrame = -1;     // the choice is past the last layer
static const int kMergedLayers = -2; // the layers merged, for files without a composite (XCF)

// The frame that an "Image layer" choice stands for. The menu is Default, then the layers: in Natron,
// genLayerMenu() lists the layers of the file; other hosts have the fixed menu Default, Layer 1..9. For a
// PSD, that matches the frames (Default is frame 0, the composite), but an XCF has no composite frame,
// so Default is the layers merged, and the Nth layer is frame N-1.
static int
frameForLayerChoice(const std::vector<Magick::Image>& frames,
                    int choice)
{
    const int nFrames = (int)frames.size();
    if ( hasComposite(frames) ) {
        return (choice >= 0 && choice < nFrames) ? choice : kNoFrame;
    }
    if (choice == 0) {
        return nFrames > 0 ? kMergedLayers : kNoFrame;
    }

    return (choice >= 1 && choice <= nFrames) ? choice - 1 : kNoFrame;
}

// In Natron, the ICC menus are cascading: each profile is listed as "x/<profile>", x its first
// character. "None" has no prefix, and must stay "None".
static void
stripCascadePrefix(std::string& option)
{
    if (option.length() > 2 && option[1] == '/') {
        option.erase(0, 2);
    }
}

// An ICC menu, its hidden profile name, which is what decodePlane() uses, and the number of options
// that describe() gave it (None and this machine's profiles). A name that they don't have gets an
// extra option past them, so that the saved indexes of the others don't shift.
struct ICCMenu {
    OFX::ChoiceParam* menu;
    OFX::StringParam* name;
    int nOptions;
};

// Remove the extra option of a missing name, if the menu has one.
static void
removeMissingOption(const ICCMenu& icc)
{
    if (icc.menu->getNOptions() <= icc.nOptions) {
        return;
    }
    std::vector<std::string> options;
    icc.menu->getOptions(&options);
    options.resize(icc.nOptions);
    icc.menu->resetOptions(options);
}

// Show the hidden profile name in the menu. The menus list the profiles of this machine: a project
// saved elsewhere may have an index past the end (Natron keeps it when the option is missing), or, on
// a host that restores a choice by its index, the index of another profile (#342). A name that this
// machine doesn't have shows as an extra option, "<name> (not installed)", which renders as None
// (decodePlane() reports the missing profile, #331): the user sees which profile is missing, and
// picking None or a profile is a change, which sets the name. The name is kept until then, so the
// project uses it again on a machine that has it. On a host that doesn't let an instance change its
// options, the menu shows None.
static void
_setupChoice(const ICCMenu& icc)
{
    std::string name;
    icc.name->getValue(name);
    int index = 0;
    icc.menu->getValue(index);
    if (name.empty()) {
        // a new instance: the name of the default option
        removeMissingOption(icc);
        if (index >= 0 && index < icc.nOptions) {
            std::string option;
            icc.menu->getOption(index, option);
            icc.name->setValue(option);
        }
        return;
    }
    for (int x = 0; x < icc.nOptions; ++x) {
        std::string option;
        icc.menu->getOption(x, option);
        if (option == name) {
            if (x != index) {
                icc.menu->setValue(x);
            }
            removeMissingOption(icc);
            return;
        }
    }
    std::string label = name;
    if (gHostIsNatron) {
        stripCascadePrefix(label); // at the top of the cascading menu
    }
    label += " (not installed)";
    std::string extra;
    if (icc.menu->getNOptions() > icc.nOptions) {
        icc.menu->getOption(icc.nOptions, extra);
    }
    if (extra != label) {
        removeMissingOption(icc);
        try {
            icc.menu->appendOption(label);
        } catch (const std::exception&) {
            // the host doesn't let an instance change its options
        }
    }
    const int shown = icc.menu->getNOptions() > icc.nOptions ? icc.nOptions : 0; // the extra option, or None
    if (shown != index) {
        icc.menu->setValue(shown);
    }
}

// The profile scan opens every file with lcms, and decodePlane() asks for up to three profiles per
// render, so the scan is cached (descriptions only, no lcms handles), shared by all instances and
// redone when a scanned directory's mtime changes or one appears or disappears: that catches
// profiles added, removed or renamed, but not a profile rewritten in place.
// A description is listed once per colorspace, the first file found (#341): the menus show it once,
// and a lookup by description finds one file.
struct ProFile {
    std::string path;
    std::string name;
    std::string desc;
    int colorspace;
};
struct ProDir {
    std::string path;
    bool exists;
    time_t mtime;
};
// MinGW has no lstat(): pathLstat() follows links there
static int
pathLstat(const char* path, struct stat* sb)
{
#ifdef _WIN32
    return stat(path, sb);
#else
    return lstat(path, sb);
#endif
}
// subfolder levels scanned below each profile folder: on Windows, pathLstat() follows junctions,
// so a junction loop would otherwise make the scan endless
static const unsigned int kProDirMaxDepth = 8;

static std::mutex gProFilesMutex;
static std::vector<ProDir> gProDirs; // empty: not scanned yet
static std::vector<ProFile> gProFiles;

// Called with gProFilesMutex held.
static bool
_proDirsChanged()
{
    if (gProDirs.empty())
        return true;
    for (const ProDir& d : gProDirs) {
        struct stat sb;
        const bool exists = stat(d.path.c_str(), &sb) == 0;
        if (exists != d.exists || (exists && sb.st_mtime != d.mtime))
            return true;
    }
    return false;
}

// Called with gProFilesMutex held.
static void
_scanProFiles()
{
    std::vector<std::string> paths;
#ifdef _WIN32
    // the Windows directory, not "\\Windows", which is on the current drive
    if (const char* root = std::getenv("SystemRoot")) {
        paths.push_back(std::string(root) + "\\System32\\spool\\drivers\\color\\");
    }
#else
    paths.push_back("/usr/share/color/icc/");
#endif
#ifdef __APPLE__
    // ColorSync's user, local and system profiles (the system ones include sRGB): a description
    // found in two of these folders is taken from the first; their subfolders are scanned after all
    // of them
    if (const char* home = std::getenv("HOME")) {
        paths.push_back(std::string(home) + "/Library/ColorSync/Profiles/");
    }
    paths.push_back("/Library/ColorSync/Profiles/");
    paths.push_back("/System/Library/ColorSync/Profiles/");
#endif
    // TODO the Linux home directories (~/.local/share/icc, ~/.color/icc)

    // get subfolders
    // built in locals and swapped in at the end, so that an exception leaves the cache stale, not a
    // partial list marked up to date
    std::vector<ProDir> proDirs;
    std::vector<unsigned int> depths(paths.size(), 0); // the subfolder level of each path
    for (unsigned int i = 0; i < paths.size(); i++) {
        // stat before the first read: a change during the scan then makes the next call rescan,
        // unless it happens within the same second as the stat (st_mtime is in seconds)
        ProDir proDir = { paths[i], false, 0 };
        struct stat sb;
        if (stat(paths[i].c_str(), &sb) == 0) {
            proDir.exists = true;
            proDir.mtime = sb.st_mtime;
        }
        proDirs.push_back(proDir);
        DIR *dp;
        struct dirent *dirp;
        if ((dp=opendir(paths[i].c_str())) != NULL) {
            while ((dirp=readdir(dp)) != NULL) {
                std::ostringstream path;
                std::string proFile = dirp->d_name;
                path << paths[i] << proFile;
                struct stat sb;
                // don't follow links (except on Windows): cycles
                if (depths[i] < kProDirMaxDepth && pathLstat(path.str().c_str(), &sb) == 0 && S_ISDIR(sb.st_mode)) {
                    if (proFile !="." && proFile != "..") {
                        paths.push_back(path.str()+"/");
                        depths.push_back(depths[i] + 1);
                    }
                }
            }
        }
        if (dp)
            closedir(dp);
    }

    // get profiles from paths
    std::vector<ProFile> proFiles;
    for (unsigned int i = 0; i < paths.size(); i++) {
        DIR *dp;
        struct dirent *dirp;
        if ((dp=opendir(paths[i].c_str())) != NULL) {
            while ((dirp=readdir(dp)) != NULL) {
                std::string proFile = dirp->d_name;
                std::ostringstream profileDesc;
                    cmsHPROFILE lcmsProfile;
                    char buffer[500] = {};
                    std::ostringstream path;
                    int iccColorspace = 0;
                    path << paths[i] << proFile;
                    lcmsProfile = cmsOpenProfileFromFile(path.str().c_str(), "r");
                    if (lcmsProfile) {
                        // 0: no description, and buffer was not written
                        if (cmsGetProfileInfoASCII(lcmsProfile, cmsInfoDescription, "en", "US", buffer, sizeof(buffer)) > 0) {
                            profileDesc << buffer;
                        }
                        if(cmsGetColorSpace(lcmsProfile) == cmsSigRgbData)
                            iccColorspace = 1;
                        if(cmsGetColorSpace(lcmsProfile) == cmsSigCmykData)
                            iccColorspace = 2;
                        if(cmsGetColorSpace(lcmsProfile) == cmsSigGrayData)
                            iccColorspace = 3;
                    }
                    cmsCloseProfile(lcmsProfile);
                    const std::string desc = profileDesc.str();
                    const bool listed = std::any_of(proFiles.begin(), proFiles.end(), [&](const ProFile& p) {
                        return p.desc == desc && p.colorspace == iccColorspace;
                    });
                    if (!desc.empty() && !listed) {
                        proFiles.push_back({ path.str(), proFile, desc, iccColorspace });
                    }
            }
        }
        if (dp)
            closedir(dp);
    }
    gProDirs.swap(proDirs);
    gProFiles.swap(proFiles);
}

void _getProFiles(std::vector<std::string> &files, bool desc, std::string filter, int colorspace) {
    std::lock_guard<std::mutex> lock(gProFilesMutex);
    if (_proDirsChanged())
        _scanProFiles();
    for (const ProFile& p : gProFiles) {
        if (!(colorspace == p.colorspace || colorspace > 3))
            continue;
        if (!filter.empty()) {
            if (p.desc == filter) {
                // colorspace 4 (any) can list a description once per colorspace: take the first
                files.push_back(p.path);
                return;
            }
        }
        else {
            files.push_back(desc ? p.desc : p.name);
        }
    }
}

// The menu option of the first of the profiles (descriptions, in menu order after None) that is one
// of the names, as a whole description, or 0 (None).
static int
_defaultProfileOption(const std::vector<std::string>& profiles, std::initializer_list<const char*> names)
{
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        if (std::find(names.begin(), names.end(), profiles[i]) != names.end()) {
            return static_cast<int>(i) + 1;
        }
    }
    return 0;
}

class ReadPSDPlugin : public GenericReaderPlugin
{
public:
    ReadPSDPlugin(OfxImageEffectHandle handle, const std::vector<std::string>& extensions);
    virtual ~ReadPSDPlugin();
    virtual void restoreStateFromParams() OVERRIDE FINAL;
private:
    virtual bool isVideoStream(const std::string& /*filename*/) OVERRIDE FINAL { return false; }
    virtual void decode(const std::string& filename, OfxTime time, int view, const OfxRectI& renderWindow, const OfxPointD& renderScale, float *pixelData, const OfxRectI& bounds, OFX::PixelComponentEnum pixelComponents, int pixelComponentCount, int rowBytes) OVERRIDE FINAL
    {
        std::string rawComps;
        switch (pixelComponents) {
            case OFX::ePixelComponentAlpha:
                rawComps = kOfxImageComponentAlpha;
                break;
            case OFX::ePixelComponentRGB:
                rawComps = kOfxImageComponentRGB;
                break;
            case OFX::ePixelComponentRGBA:
                rawComps = kOfxImageComponentRGBA;
                break;
            default:
                OFX::throwSuiteStatusException(kOfxStatFailed);
                return;
        }
        decodePlane(filename, time, view, renderWindow, renderScale, pixelData, bounds, pixelComponents, pixelComponents, pixelComponentCount, rawComps, rowBytes);
    }
    virtual OfxStatus getClipComponents(const OFX::ClipComponentsArguments& args, OFX::ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
    virtual void decodePlane(const std::string& filename, OfxTime time, int view, const OfxRectI& renderWindow, const OfxPointD& renderScale, float *pixelData, const OfxRectI& bounds, OFX::PixelComponentEnum pixelComponents, OFX::PixelComponentEnum remappedComponents, int pixelComponentCount, const std::string& rawComponents, int rowBytes) OVERRIDE FINAL;
    virtual bool getFrameBounds(const std::string& filename, OfxTime time, int view,OfxRectI *bounds, OfxRectI* format, double *par, std::string *error,int *tile_width, int *tile_height) OVERRIDE FINAL;
    virtual void changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual bool guessParamsFromFilename(const std::string& filename, std::string *colorspace, OFX::PreMultiplicationEnum *filePremult, OFX::PixelComponentEnum *components, int *componentCount) OVERRIDE FINAL;
    virtual void changedFilename(const OFX::InstanceChangedArgs &args) OVERRIDE FINAL;
    void genLayerMenu(const std::vector<Magick::Image>& frames);
    bool readFrames(const std::string& filename);
    void getFrames(std::vector<Magick::Image>* frames, std::string* filename = NULL, int* xcfWidth = NULL, int* xcfHeight = NULL);
    // _psd and _filename are written on the instanceChanged path (readFrames()) while renders read them:
    // they are only accessed under _psdMutex, and the render actions work on a copy (Magick::Image is
    // reference counted, so copying the vector is cheap)
    std::mutex _psdMutex;
    std::string _filename; // the file that _psd was read from (_psd is empty if it failed), empty if none
    int _xcfWidth, _xcfHeight; // its canvas size if it is an XCF file (read from its header), else 0
    bool _hasLCMS;
    std::vector<Magick::Image> _psd;
    // A filename change reads the file once (#332): GenericReader's changedFilename() calls
    // restoreStateFromParams() and guessParamsFromFilename(), then changedFilename() goes on, and each
    // calls readFrames(). While changedFilename() runs, readFrames() reuses the read of the first call.
    // Used on the main thread only (instance creation and instanceChanged), never by renders: no lock.
    bool _changingFilename; // changedFilename() is running
    bool _changeRead;       // readFrames() read _filename during this changedFilename()
    bool _readError;        // ImageMagick could not read _filename
    OFX::ChoiceParam *_iccIn;
    OFX::StringParam *_iccInSelected;
    OFX::ChoiceParam *_iccOut;
    OFX::StringParam *_iccOutSelected;
    OFX::BooleanParam *_doICC;
    OFX::ChoiceParam *_iccRGB;
    OFX::StringParam *_iccRGBSelected;
    OFX::ChoiceParam *_iccCMYK;
    OFX::StringParam *_iccCMYKSelected;
    OFX::ChoiceParam *_iccGRAY;
    OFX::StringParam *_iccGRAYSelected;
    OFX::ChoiceParam *_iccRender;
    OFX::BooleanParam *_iccBlack;
    OFX::ChoiceParam *_imageLayer;
    OFX::BooleanParam *_offsetLayer;
    std::array<ICCMenu, 5> _iccMenus;
};

ReadPSDPlugin::ReadPSDPlugin(OfxImageEffectHandle handle, const std::vector<std::string>& extensions)
: GenericReaderPlugin(handle, extensions, kSupportsRGBA, kSupportsRGB, kSupportsXY, kSupportsAlpha, kSupportsTiles,
#ifdef OFX_EXTENSIONS_NUKE
(OFX::getImageEffectHostDescription() && OFX::getImageEffectHostDescription()->isMultiPlanar) ? kIsMultiPlanar : false
#else
false
#endif
)
,_xcfWidth(0)
,_xcfHeight(0)
,_hasLCMS(false)
,_changingFilename(false)
,_changeRead(false)
,_readError(false)
,_iccMenus()
{
    magickInitialize();

#ifndef LEGACYIM
    std::string delegates = MagickCore::GetMagickDelegates();
    if (delegates.find("lcms") != std::string::npos)
        _hasLCMS = true;
#endif

    _iccIn = fetchChoiceParam(kParamICCIn);
    _iccOut = fetchChoiceParam(kParamICCOut);
    _iccRGB = fetchChoiceParam(kParamICCRGB);
    _iccCMYK = fetchChoiceParam(kParamICCCMYK);
    _iccGRAY = fetchChoiceParam(kParamICCGRAY);
    _doICC = fetchBooleanParam(kParamICC);
    _iccRender = fetchChoiceParam(kParamICCRender);
    _iccBlack = fetchBooleanParam(kParamICCBlack);
    _imageLayer = fetchChoiceParam(kParamImageLayer);
    _offsetLayer = fetchBooleanParam(kParamOffsetLayer);

    _iccInSelected = fetchStringParam(kParamICCInSelected);
    _iccOutSelected = fetchStringParam(kParamICCOutSelected);
    _iccRGBSelected = fetchStringParam(kParamICCRGBSelected);
    _iccCMYKSelected = fetchStringParam(kParamICCCMYKSelected);
    _iccGRAYSelected = fetchStringParam(kParamICCGRAYSelected);

    assert(_iccIn && _iccOut && _doICC && _iccRGB && _iccCMYK && _iccGRAY && _iccRender && _iccBlack && _imageLayer && _offsetLayer && _iccInSelected && _iccOutSelected && _iccRGBSelected && _iccCMYKSelected && _iccGRAYSelected);

    // the options from describe(), before _setupChoice() adds any
    _iccMenus = { { { _iccIn, _iccInSelected, _iccIn->getNOptions() },
                    { _iccOut, _iccOutSelected, _iccOut->getNOptions() },
                    { _iccRGB, _iccRGBSelected, _iccRGB->getNOptions() },
                    { _iccCMYK, _iccCMYKSelected, _iccCMYK->getNOptions() },
                    { _iccGRAY, _iccGRAYSelected, _iccGRAY->getNOptions() } } };
    for (const ICCMenu& icc : _iccMenus) {
        _setupChoice(icc);
    }
}

ReadPSDPlugin::~ReadPSDPlugin()
{
}

void ReadPSDPlugin::restoreStateFromParams()
{
    GenericReaderPlugin::restoreStateFromParams();

    int startingTime = getStartingTime();
    std::string filename;
    OfxStatus st = getFilenameAtTime(startingTime, &filename);
    // always, so that clearing the file also clears its layers. A read error only sets the message:
    // this is also called from createInstance, which must not fail on a file that can't be read, or
    // the host loses the node
    readFrames(st == kOfxStatOK ? filename : std::string());
}

// Read all the frames of the file into _psd, and rebuild the layer menu. A layer choice past the last
// layer doesn't unload the file: the user may still pick another layer.
// Returns false if ImageMagick could not read the file (the error message is set). A file that it
// read without an image (no frame, or 0x0) only sets the message: a filename change to it doesn't fail.
bool ReadPSDPlugin::readFrames(const std::string& filename)
{
    std::vector<Magick::Image> current;
    std::string loaded;
    getFrames(&current, &loaded);
    if ( !(_changeRead && filename == loaded) ) {
        MagickThreads threads;
        std::vector<Magick::Image> frames;
        const bool readError = !filename.empty() && !readImageFrames(filename, &frames);
        const bool ok = !readError && !frames.empty() && frames[0].columns() > 0 && frames[0].rows() > 0;
        // read the XCF canvas once, with the frames, so that it matches them even if the file changes later
        int xcfWidth = 0, xcfHeight = 0;
        if ( ok && !hasComposite(frames) && !readXCFCanvas(filename, &xcfWidth, &xcfHeight) ) {
            xcfWidth = xcfHeight = 0;
        }
        {
            std::lock_guard<std::mutex> lock(_psdMutex);
            if (ok) {
                _psd.swap(frames);
            } else {
                _psd.clear();
            }
            // also a file that failed: getFrameBounds() and decodePlane() then report the failure
            // without reading it again
            _filename = filename;
            _xcfWidth = xcfWidth;
            _xcfHeight = xcfHeight;
        }
        _readError = readError;
        _changeRead = _changingFilename;
        getFrames(&current);
    }
    genLayerMenu(current);
    if (filename.empty()) {
        return true;
    }
    // _psd holds the frames only if the file has an image
    if ( current.empty() ) {
        setPersistentMessage(OFX::Message::eMessageError, "", "Unable to read image");
        return !_readError;
    }
    int layer = 0;
    _imageLayer->getValue(layer);
    if (frameForLayerChoice(current, layer) == kNoFrame) {
        setPersistentMessage(OFX::Message::eMessageError, "", "Layer not found in image");
    }
    return true;
}

// a copy of _psd, and the file it was read from and its XCF canvas size
void ReadPSDPlugin::getFrames(std::vector<Magick::Image>* frames, std::string* filename, int* xcfWidth, int* xcfHeight)
{
    std::lock_guard<std::mutex> lock(_psdMutex);
    *frames = _psd;
    if (filename) {
        *filename = _filename;
    }
    if (xcfWidth && xcfHeight) {
        *xcfWidth = _xcfWidth;
        *xcfHeight = _xcfHeight;
    }
}

void ReadPSDPlugin::genLayerMenu(const std::vector<Magick::Image>& frames)
{
    if (gHostIsNatron) {
        _imageLayer->resetOptions();
        // Default first, also for an XCF (its layers merged), as on the other hosts. Natron restores a
        // saved choice by its option name, so a project that picked a layer keeps it.
        _imageLayer->appendOption("Default");
        int startLayer = 0;
        if (hasComposite(frames)) {
            startLayer++; // first layer in a PSD is a comp
        }
        for (int i = startLayer; i < (int)frames.size(); i++) {
            std::ostringstream layerName;
            layerName << frames[i].label();
            if (layerName.str().empty())
                layerName << "Layer " << i; // add a label if empty
            _imageLayer->appendOption(layerName.str());
        }
    }
}

OfxStatus ReadPSDPlugin::getClipComponents(const OFX::ClipComponentsArguments& args, OFX::ClipComponentsSetter& clipComponents)
{
    #ifdef DEBUG
    std::cout << "getClipComponents ..." << std::endl;
    #endif

    assert(isMultiPlanar());
    clipComponents.setPassThroughClip(NULL, args.time, args.view);
    std::vector<Magick::Image> frames;
    getFrames(&frames);
    if (frames.size()>0 && gHostIsNatron) { // what about nuke?
        int startLayer = 0;
        if (hasComposite(frames))
            startLayer++; // first layer in a PSD is a comp
        for (int i = startLayer; i < (int)frames.size(); i++) {

            std::string layerName;
            {
                std::ostringstream ss;
                if (!frames[i].label().empty()) {
                    ss << frames[i].label();
                } else {
                    ss << "Image Layer #" << i;
                }
                layerName = ss.str();
            }
            const char* components[4] = {"R","G","B", "A"};
            OFX::MultiPlane::ImagePlaneDesc plane(layerName, layerName, "", components, 4);
            clipComponents.addClipPlane(*_outputClip, OFX::MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(plane));

        }

        // Also add the color plane
        clipComponents.addClipPlane(*_outputClip, OFX::MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(OFX::MultiPlane::ImagePlaneDesc::getRGBAComponents()));
    }
    return kOfxStatOK;
}

void ReadPSDPlugin::decodePlane(const std::string& filename, OfxTime time, int /*view*/, const OfxRectI& renderWindow, const OfxPointD& renderScale, float *pixelData, const OfxRectI& bounds,
                                 OFX::PixelComponentEnum /*pixelComponents*/, OFX::PixelComponentEnum /*remappedComponents*/, int /*pixelComponentCount*/, const std::string& rawComponents, int rowBytes)
{
    assert(renderScale.x == 1. && renderScale.y == 1.);
    unused(renderScale);

    #ifdef DEBUG
    std::cout << "decodePlane ..." << std::endl;
    #endif

    MagickThreads threads;
    int offsetX = 0;
    int offsetY = 0;
    int layer = 0;
    bool color = false;
    int iccRender = 0;
    bool iccBlack = false;
    int imageLayer = 0;
    bool offsetLayer = false;

    OFX::MultiPlane::ImagePlaneDesc plane, paiedPlane;
    OFX::MultiPlane::ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(rawComponents, &plane, &paiedPlane);

    std::string iccProfileIn, iccProfileOut, iccProfileRGB, iccProfileCMYK, iccProfileGRAY;
    _iccInSelected->getValueAtTime(time, iccProfileIn);
    _iccOutSelected->getValueAtTime(time, iccProfileOut);
    _iccRGBSelected->getValueAtTime(time, iccProfileRGB);
    _iccCMYKSelected->getValueAtTime(time, iccProfileCMYK);
    _iccGRAYSelected->getValueAtTime(time, iccProfileGRAY);
    _doICC->getValueAtTime(time, color);
    _iccRender->getValueAtTime(time, iccRender);
    _iccBlack->getValueAtTime(time, iccBlack);
    _imageLayer->getValueAtTime(time, imageLayer);
    _offsetLayer->getValueAtTime(time, offsetLayer);

    // the frames of the file: a copy of _psd, or (for a filename that varies with time) those of this
    // frame's file
    std::vector<Magick::Image> frames;
    std::string framesFilename;
    int xcfWidth = 0, xcfHeight = 0;
    getFrames(&frames, &framesFilename, &xcfWidth, &xcfHeight);
    if (framesFilename != filename) {
        frames.clear();
        xcfWidth = xcfHeight = 0;
        if (!readImageFrames(filename, &frames)) {
            frames.clear();
        } else if ( !frames.empty() && !hasComposite(frames) ) {
            readXCFCanvas(filename, &xcfWidth, &xcfHeight); // leaves 0 if the header can't be read
        }
    }
    if ( frames.empty() ) {
        setPersistentMessage(OFX::Message::eMessageError, "", "Unable to read image");
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
    }
    // The container below must have the size of the frame, (0,0,width,height) as getFrameBounds()
    // returns it, so that after flip() its pixel (x,y) is the OFX pixel (x,y). bounds is the bounds of
    // pixelData, which may differ from the frame (and need not start at 0,0).
    int width = 0, height = 0;
    imageSize(frames, xcfWidth, xcfHeight, &width, &height);
    if (width <= 0 || height <= 0) {
        width = bounds.x2;
        height = bounds.y2;
    }

    // Get multiplane layer
    if (!plane.isColorPlane()) {
        for (size_t i = 0; i < frames.size(); i++) {
            bool foundLayer = false;
            std::ostringstream psdLayer;
            psdLayer << "Image Layer #" << i; // if layer name is empty
            if (frames[i].label()==plane.getPlaneLabel())
                foundLayer = true;
            if (psdLayer.str()==plane.getPlaneLabel() && !foundLayer)
                foundLayer = true;
            if (foundLayer) {
                if (offsetLayer) {
                    layerOffset(frames[i], &offsetX, &offsetY);
                }
                layer = i;
                break;
            }
        }
    }
    else { // no multiplane
        // the layer menu may list more layers than the file has (fixed menu
        // on non-Natron hosts)
        layer = frameForLayerChoice(frames, imageLayer);
        if (layer == kNoFrame) {
            setPersistentMessage(OFX::Message::eMessageError, "", "Layer not found in image");
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
        // a layer (not the composite) is placed at its offset
        if ( offsetLayer && layer != kMergedLayers && (layer > 0 || !hasComposite(frames)) ) {
            layerOffset(frames[layer], &offsetX, &offsetY);
        }
    }

    // Get image
    if ( layer != kMergedLayers && (layer < 0 || layer >= (int)frames.size()) ) {
        setPersistentMessage(OFX::Message::eMessageError, "", "Layer not found in image");
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
    Magick::Image image;
    if (layer == kMergedLayers) {
        // no composite in the file (XCF): merge the layers, bottom first, each at its offset and with
        // its mode, which ImageMagick's XCF coder puts in compose() (NoCompositeOp for a hidden layer).
        // Known limitation: that coder (IM6 and IM7) ignores the layer opacity (PROP_OPACITY), so a
        // layer at 50% opacity is merged (and read alone) as if it were opaque.
        image = Magick::Image(Magick::Geometry(width,height),Magick::Color("rgba(0,0,0,0)"));
        for (size_t i = 0; i < frames.size(); i++) {
            if (frames[i].compose() == Magick::NoCompositeOp) {
                continue;
            }
            int x, y;
            layerOffset(frames[i], &x, &y);
            image.composite(frames[i], x, y, frames[i].compose());
        }
    }
    else {
        image = frames[layer];
    }

    // color management
    if (color && _hasLCMS) {
        // cascade menu
        if (gHostIsNatron) {
            stripCascadePrefix(iccProfileIn);
            stripCascadePrefix(iccProfileOut);
            stripCascadePrefix(iccProfileRGB);
            stripCascadePrefix(iccProfileCMYK);
            stripCascadePrefix(iccProfileGRAY);
        }
        // blackpoint
#ifndef LEGACYIM
        if (iccBlack)
            image.blackPointCompensation(true);
#endif
        // render intent
        switch (iccRender) {
        case 1: // SaturationIntent
            image.renderingIntent(Magick::SaturationIntent);
            break;
        case 2: // PerceptualIntent
            image.renderingIntent(Magick::PerceptualIntent);
            break;
        case 3: // AbsoluteIntent
            image.renderingIntent(Magick::AbsoluteIntent);
            break;
        case 4: // RelativeIntent
            image.renderingIntent(Magick::RelativeIntent);
            break;
        default:
            //
            break;
        }
        // A saved profile that this machine doesn't have (a project saved on another machine) is not
        // applied: say so, after GenericReader's render() cleared the message (#331)
        std::vector<std::pair<std::string, std::string> > missing; // (profile name, param label)
        auto noteMissing = [&missing](const std::vector<std::string>& found, const std::string& name,
                                      const char* label) {
            if ( found.empty() && !name.empty() && name != "None" ) {
                missing.emplace_back(name, label);
            }
        };
        const bool useIn = !iccProfileIn.empty() && iccProfileIn != "None";
        const bool useOut = !iccProfileOut.empty() && iccProfileOut != "None";
        // a missing input profile is not applied: the output then converts as with None
        bool inApplied = false;
        // default profile
        std::string defaultProfile;
        if (image.iccColorProfile().length()==0) {
            // the default profile of the image's colorspace (1 RGB, 2 CMYK, 3 GRAY)
            std::string defaultName;
            const char* defaultLabel = "";
            int defaultColorspace = 0;
            switch(image.colorSpace()) {
            case Magick::RGBColorspace:
            case Magick::sRGBColorspace:
#ifndef LEGACYIM
            case Magick::scRGBColorspace:
#endif
                defaultName = iccProfileRGB;
                defaultLabel = kParamICCRGBLabel;
                defaultColorspace = 1;
                break;
            case Magick::CMYKColorspace:
                defaultName = iccProfileCMYK;
                defaultLabel = kParamICCCMYKLabel;
                defaultColorspace = 2;
                break;
            case Magick::GRAYColorspace:
                defaultName = iccProfileGRAY;
                defaultLabel = kParamICCGRAYLabel;
                defaultColorspace = 3;
                break;
            default:
                //
                break;
            }
            std::vector<std::string> profileDef;
            if (!defaultName.empty())
                _getProFiles(profileDef, false, defaultName, defaultColorspace);
            if (!profileDef.empty())
                defaultProfile=profileDef[0];
            // the default profile is only used with an input or an output profile
            if (useIn || useOut)
                noteMissing(profileDef, defaultName, defaultLabel);
        }
        // ICC input
        if (useIn) {
            std::vector<std::string> profile;
            _getProFiles(profile, false, iccProfileIn,4);
            noteMissing(profile, iccProfileIn, kParamICCInLabel);
            if (!profile.empty()) {
                if (!profile[0].empty()) {
                    if (!defaultProfile.empty()) { // apply default profile if not exist
                        Magick::Blob iccBlobDef;
                        Magick::Image iccExtractDef(defaultProfile);
                        iccExtractDef.write(&iccBlobDef);
                        if (iccBlobDef.length()>0)
                            image.profile("ICC",iccBlobDef);
                    }
                    Magick::Blob iccBlob;
                    Magick::Image iccExtract(profile[0]);
                    iccExtract.write(&iccBlob);
                    inApplied = true; // set before profile(): if it throws a Magick::Error, the render fails below
                    try { // catch final convert errors, like wrong profile compared to colorspace etc
                        image.profile("ICC",iccBlob);
                    }
                    catch(const Magick::Warning &) {
                        // the profile was applied
                    }
                    catch(const Magick::Error &error) {
                        setPersistentMessage(OFX::Message::eMessageError, "", error.what());
                        OFX::throwSuiteStatusException(kOfxStatFailed);
                    }
                }
            }
        }
        // ICC output
        if (useOut) {
            std::vector<std::string> profile;
            _getProFiles(profile, false, iccProfileOut,1);
            noteMissing(profile, iccProfileOut, kParamICCOutLabel);
            if (!profile.empty()) {
                if (!profile[0].empty()) {
                    if (!defaultProfile.empty() && !inApplied) { // apply default profile if not exist
                        Magick::Blob iccBlobDef;
                        Magick::Image iccExtractDef(defaultProfile);
                        iccExtractDef.write(&iccBlobDef);
                        if (iccBlobDef.length()>0)
                            image.profile("ICC",iccBlobDef);
                    }
                    Magick::Blob iccBlob;
                    Magick::Image iccExtract(profile[0]);
                    iccExtract.write(&iccBlob);
                    if (iccBlob.length()>0) {
                        try { // catch final convert errors, like wrong profile compared to colorspace etc
                            image.profile("ICC",iccBlob);
                        }
                        catch(const Magick::Warning &) {
                            // the profile was applied
                        }
                        catch(const Magick::Error &error) {
                            setPersistentMessage(OFX::Message::eMessageError, "", error.what());
                            OFX::throwSuiteStatusException(kOfxStatFailed);
                        }
                    }
                }
            }
        }
        if (missing.size() == 1) {
            setPersistentMessage(OFX::Message::eMessageWarning, "", missing[0].second + " \"" + missing[0].first +
                                 "\" is not installed: not applied");
        } else if ( !missing.empty() ) {
            std::string text;
            for (size_t i = 0; i < missing.size(); ++i) {
                text += (i > 0 ? ", \"" : "\"") + missing[i].first + "\" (" + missing[i].second + ")";
            }
            setPersistentMessage(OFX::Message::eMessageWarning, "", text + " are not installed: not applied");
        }
    }
    else if (color && !_hasLCMS) {
        setPersistentMessage(OFX::Message::eMessageError, "", "LCMS support missing in ImageMagick, unable to use color management");
    }

    // Return image
    Magick::Image container(Magick::Geometry(width,height),Magick::Color("rgba(0,0,0,0)"));
    container.composite(image,offsetX,offsetY,Magick::OverCompositeOp);
    container.flip();
    PackedImage::PackedDst dstPixels(pixelData, bounds, rowBytes, 4, renderWindow);
    container.write(renderWindow.x1,renderWindow.y1,renderWindow.x2 - renderWindow.x1,renderWindow.y2 - renderWindow.y1,"RGBA",Magick::FloatPixel,dstPixels.data());
    dstPixels.commit();
}

void ReadPSDPlugin::changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName)
{
    for (const ICCMenu& icc : _iccMenus) {
        if (paramName == icc.menu->getName()) {
            // a pick sets the name, but not a pick of the extra option of a missing name, which is not
            // a profile name; nor the plug-in's own change, from _setupChoice(), which keeps a name that
            // this machine doesn't have (#342)
            if (args.reason != OFX::eChangePluginEdit) {
                int index = 0;
                icc.menu->getValueAtTime(args.time, index);
                if (index >= 0 && index < icc.nOptions) {
                    std::string profile;
                    icc.menu->getOption(index, profile);
                    icc.name->setValueAtTime(args.time, profile);
                }
                // removes the extra option once the name is installed (a host may not report the
                // plug-in's change of the name)
                _setupChoice(icc);
            }
            return;
        }
        if (paramName == icc.name->getName()) {
            // a host or a script that sets the name, or the menu branch above, on a host that reports
            // the plug-in's change of the name (Natron): _setupChoice() then runs twice per pick, and
            // the second call does nothing
            _setupChoice(icc);
            return;
        }
    }
    if (paramName == kParamImageLayer) {
        // the file stays loaded when a choice past the last layer is picked: report it, or clear it
        std::vector<Magick::Image> frames;
        getFrames(&frames);
        int layer = 0;
        _imageLayer->getValueAtTime(args.time, layer);
        if (!frames.empty()) { // with no file loaded, there is nothing to report about the layer
            if (frameForLayerChoice(frames, layer) == kNoFrame) {
                setPersistentMessage(OFX::Message::eMessageError, "", "Layer not found in image");
            } else {
                clearPersistentMessage();
            }
        }
    }
    else {
        GenericReaderPlugin::changedParam(args,paramName);
    }
}

bool ReadPSDPlugin::getFrameBounds(const std::string& filename,
                              OfxTime /*time*/,
                                   int /*view*/,
                              OfxRectI *bounds,
                              OfxRectI* format,
                              double *par,
                              std::string *error,int *tile_width, int *tile_height)
{
    #ifdef DEBUG
    std::cout << "getFrameBounds ..." << std::endl;
    #endif

    int layer = 0;
    int maxWidth = 0;
    int maxHeight = 0;
    _imageLayer->getValue(layer);
    std::vector<Magick::Image> frames;
    std::string framesFilename;
    int xcfWidth = 0, xcfHeight = 0;
    getFrames(&frames, &framesFilename, &xcfWidth, &xcfHeight);
    bool xcfHeaderOnly = false;
    if (framesFilename != filename) {
        // another file of the sequence than the starting one (_psd), which may have another size:
        // measure it (decodePlane() reads it). An XCF: its canvas, from its header. ImageMagick's XCF
        // coder decodes all the layers even on a ping (it skips them only on a ping limited to some
        // scenes, which then returns the canvas alone); a layer past the last is reported by
        // decodePlane(). Else a ping: the PSD coder skips the pixels.
        frames.clear();
        xcfWidth = xcfHeight = 0;
        xcfHeaderOnly = readXCFCanvas(filename, &xcfWidth, &xcfHeight);
        if (!xcfHeaderOnly) {
            MagickThreads threads;
            if (!pingImageFrames(filename, &frames)) {
                frames.clear();
            }
        }
    }
    if ( xcfHeaderOnly || frameForLayerChoice(frames, layer) != kNoFrame ) {
        // XCF: the canvas. PSD (or an XCF whose header couldn't be read): the largest frame, i.e. the composite
        imageSize(frames, xcfWidth, xcfHeight, &maxWidth, &maxHeight);
    }
    if (maxWidth>0 && maxHeight>0) {
        bounds->x1 = 0;
        bounds->x2 = maxWidth;
        bounds->y1 = 0;
        bounds->y2 = maxHeight;
        *format = *bounds;
        *par = 1.0;
    } else {
        // bounds and format were not set: report failure instead of
        // returning garbage bounds to GenericReader. With the file loaded,
        // it is the layer choice that is past the last layer
        if (error) {
            *error = frames.empty() ? "Unable to read image" : "Layer not found in image";
        }
        return false;
    }
    *tile_width = *tile_height = 0;
    return true;
}

bool ReadPSDPlugin::guessParamsFromFilename(const std::string& /*newFile*/,
                                       std::string *colorspace,
                                       OFX::PreMultiplicationEnum *filePremult,
                                       OFX::PixelComponentEnum *components,
                                       int *componentCount)
{
    assert(colorspace && filePremult && components && componentCount);
# ifdef OFX_IO_USING_OCIO
    *colorspace = "sRGB";
# endif
    int startingTime = getStartingTime();
    std::string filename;
    OfxStatus st = getFilenameAtTime(startingTime, &filename);
    if ( st != kOfxStatOK || filename.empty() ) {
        return false;
    }

    if (!readFrames(filename)) {
        // readFrames() set the message. GenericReader expects false "in case of error"
        // (GenericReader.h), not an exception
        return false;
    }

    *components = OFX::ePixelComponentRGBA;
    *filePremult = OFX::eImageUnPreMultiplied;

    return true;
}

void ReadPSDPlugin::changedFilename(const OFX::InstanceChangedArgs &args)
{
    // the file is read once during this change (see _changingFilename)
    struct ChangingFilename {
        bool& changing;
        bool& read;
        ChangingFilename(bool& c, bool& r) : changing(c), read(r) { changing = true; read = false; }
        ~ChangingFilename() { changing = false; read = false; }
    } changing(_changingFilename, _changeRead);

    GenericReaderPlugin::changedFilename(args);

    int startingTime = getStartingTime();
    std::string filename;
    OfxStatus st = getFilenameAtTime(startingTime, &filename);
    // report the error and return: throwing fails the host's parameter change, as for
    // guessParamsFromFilename()
    if ( st != kOfxStatOK || filename.empty() ) {
        setPersistentMessage(OFX::Message::eMessageError, "", "No filename");
        return;
    }

    // readFrames() reports its errors
    (void)readFrames(filename);
}

using namespace OFX;

mDeclareReaderPluginFactory(ReadPSDPluginFactory, {}, false);

void
ReadPSDPluginFactory::load()
{
    _extensions.clear();
    _extensions.push_back("psd");
    _extensions.push_back("xcf");
}


/** @brief The basic describe function, passed a plugin descriptor */
void ReadPSDPluginFactory::describe(OFX::ImageEffectDescriptor &desc)
{
    GenericReaderDescribe(desc, _extensions, kPluginEvaluation, kSupportsTiles, kIsMultiPlanar);
    desc.setLabel(kPluginName);

    desc.setPluginDescription("Read Photoshop/GIMP/Cinepaint (RGB/CMYK/GRAY) image formats with ICC color management.");
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
void ReadPSDPluginFactory::describeInContext(OFX::ImageEffectDescriptor &desc, ContextEnum context)
{
    gHostIsNatron = (OFX::getImageEffectHostDescription()->isNatron);

    PageParamDescriptor *page = GenericReaderDescribeInContextBegin(desc, context, isVideoStreamPlugin(), kSupportsRGBA, kSupportsRGB, kSupportsXY, kSupportsAlpha, kSupportsTiles, false);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamImageLayer);
        param->setLabel(kParamImageLayerLabel);
        param->setHint(kParamImageLayerHint);
        param->appendOption("Default");
        param->appendOption("Layer 1"); // for non-natron:
        param->appendOption("Layer 2");
        param->appendOption("Layer 3");
        param->appendOption("Layer 4");
        param->appendOption("Layer 5");
        param->appendOption("Layer 6");
        param->appendOption("Layer 7");
        param->appendOption("Layer 8");
        param->appendOption("Layer 9");
        page->addChild(*param);
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamOffsetLayer);
        param->setLabel(kParamOffsetLayerLabel);
        param->setHint(kParamOffsetLayerHint);
        param->setDefault(kParamOffsetLayerDefault);
        page->addChild(*param);
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamICC);
        param->setLabel(kParamICCLabel);
        param->setHint(kParamICCHint);
        param->setDefault(kParamICCDefault);
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamICCRGB);
        if (gHostIsNatron)
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
        param->setLabel(kParamICCRGBLabel);
        param->setHint(kParamICCRGBHint);
        param->appendOption("None");
        std::vector<std::string> profilesRGB;
        _getProFiles(profilesRGB, true, "",1); // get RGB profiles
        for (unsigned int i = 0;i < profilesRGB.size();i++) {
            std::string proItem;
            std::string proName = profilesRGB[i];
            if (gHostIsNatron) {
                proItem=proName[0];
                proItem.append("/"+proName);
            }
            else
                proItem=proName;
            param->appendOption(proItem);
        }
        const int defaultOpt = _defaultProfileOption(profilesRGB, kParamICCRGBDefault);
        if (defaultOpt > 0) {
            param->setDefault(defaultOpt);
        }
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamICCCMYK);
        if (gHostIsNatron)
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
        param->setLabel(kParamICCCMYKLabel);
        param->setHint(kParamICCCMYKHint);
        param->appendOption("None");
        std::vector<std::string> profilesCMYK;
        _getProFiles(profilesCMYK, true, "",2); // get CMYK profiles
        for (unsigned int i = 0;i < profilesCMYK.size();i++) {
            std::string proItem;
            std::string proName = profilesCMYK[i];
            if (gHostIsNatron) {
                proItem=proName[0];
                proItem.append("/"+proName);
            }
            else
                proItem=proName;
            param->appendOption(proItem);
        }
        const int defaultOpt = _defaultProfileOption(profilesCMYK, kParamICCCMYKDefault);
        if (defaultOpt > 0) {
            param->setDefault(defaultOpt);
        }
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamICCGRAY);
        if (gHostIsNatron)
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
        param->setLabel(kParamICCGRAYLabel);
        param->setHint(kParamICCGRAYHint);
        param->appendOption("None");
        std::vector<std::string> profilesGRAY;
        _getProFiles(profilesGRAY, true, "",3); // get GRAY profiles
        for (unsigned int i = 0;i < profilesGRAY.size();i++) {
            std::string proItem;
            std::string proName = profilesGRAY[i];
            if (gHostIsNatron) {
                proItem=proName[0];
                proItem.append("/"+proName);
            }
            else
                proItem=proName;
            param->appendOption(proItem);
        }
        const int defaultOpt = _defaultProfileOption(profilesGRAY, kParamICCGRAYDefault);
        if (defaultOpt > 0) {
            param->setDefault(defaultOpt);
        }
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamICCRender);
        param->setLabel(kParamICCRenderLabel);
        param->setHint(kParamICCRenderHint);
        param->appendOption("Undefined");
        param->appendOption("Saturation");
        param->appendOption("Perceptual");
        param->appendOption("Absolute");
        param->appendOption("Relative");
        param->setDefault(kParamICCRenderDefault);
        page->addChild(*param);
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamICCBlack);
        param->setLabel(kParamICCBlackLabel);
        param->setHint(kParamICCBlackHint);
        param->setDefault(kParamICCBlackDefault);
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamICCIn);
        if (gHostIsNatron)
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
        param->setLabel(kParamICCInLabel);
        param->setHint(kParamICCInHint);
        param->appendOption("None");
        std::vector<std::string> profilesIn;
        _getProFiles(profilesIn, true, "",4); // get RGB/CMYK/GRAY profiles
        for (unsigned int i = 0;i < profilesIn.size();i++) {
            std::string proItem;
            std::string proName = profilesIn[i];
            if (gHostIsNatron) {
                proItem=proName[0];
                proItem.append("/"+proName);
            }
            else
                proItem=proName;
            param->appendOption(proItem);
        }
        page->addChild(*param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamICCOut);
        if (gHostIsNatron)
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
        param->setLabel(kParamICCOutLabel);
        param->setHint(kParamICCOutHint);
        param->appendOption("None");
        std::vector<std::string> profilesOut;
        _getProFiles(profilesOut, true, "",1); // get RGB profiles
        for (unsigned int i = 0;i < profilesOut.size();i++) {
            std::string proItem;
            std::string proName = profilesOut[i];
            if (gHostIsNatron) {
                proItem=proName[0];
                proItem.append("/"+proName);
            }
            else
                proItem=proName;
            param->appendOption(proItem);
        }
        const int defaultOpt = _defaultProfileOption(profilesOut, kParamICCOutDefault);
        if (defaultOpt > 0) {
            param->setDefault(defaultOpt);
        }
        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamICCInSelected);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        #ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif

        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamICCOutSelected);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        #ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif

        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamICCRGBSelected);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        #ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif

        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamICCCMYKSelected);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        #ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif

        page->addChild(*param);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamICCGRAYSelected);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        #ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif
        param->setLayoutHint(OFX::eLayoutHintDivider);
        page->addChild(*param);
    }
    GenericReaderDescribeInContextEnd(desc, context, page, "reference", "scene_linear");
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
ImageEffect* ReadPSDPluginFactory::createInstance(OfxImageEffectHandle handle,
                                     ContextEnum /*context*/)
{
    // owned here until it is returned: the Support library only deletes an instance that it got
    auto ret = std::make_unique<ReadPSDPlugin>(handle, _extensions);
    ret->restoreStateFromParams();
    return ret.release();
}

static ReadPSDPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
