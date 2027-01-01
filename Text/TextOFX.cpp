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

#include <pango/pangocairo.h>
#include <fontconfig/fontconfig.h>
#include <hb.h>
#include <hb-ot.h> // hb_ot_var_get_axis_infos(), hb_ot_name_get_utf8()

#include "ofxsMacros.h"
#include "ofxsImageEffect.h"
#include "ofxNatron.h"
#include "ofxsParamHelpers.h"
#include "ofxsCoords.h" // Coords::fround
#include "ofxsFileOpen.h" // OFX::exists_utf8
#include "ofxsTransformInteract.h"

#include <climits>
#include <cmath>
#include <list>
#include <locale>
#include <algorithm>
#include <memory>
#include <vector>
#include <mutex>
#include <new> // std::bad_alloc
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#include <OpenGL/gl.h>
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/gl.h>
#endif

#include "fx.h"
#include "PackedImage.h"
#include "CascadeMenu.h"
#include "RichText.h" // common text related functions

#define kPluginName "TextOFX"
#define kPluginGrouping "Draw"
#define kPluginIdentifier "net.fxarena.openfx.Text"
// 7.0: the Center is in canonical coordinates (the pixel aspect ratio and the RoD origin are
// applied), so the text is where the overlay shows it, and the text is drawn in canonical
// units, so that it isn't squeezed or sheared on a PAR-corrected viewer. The Canvas size is in
// pixels. 6.x is kept, unchanged and obsolete, for old projects (issue #70). No release shipped
// 7.x (Natron 2.5.0 has 6.14), so params are added to 7.0 without a version change (Font
// variations and Font axes, #429).
#define kPluginVersionMajor 7
#define kPluginVersionMinor 0
// 6.17: the param set of 6.14 (Natron 2.5.0), with the bug fixes made since. The params added in
// 6.15 (Line spacing) and 6.16 (relative size and position) were never released: they are now
// in 7.0 only.
#define kPluginVersionMajorV6 6
#define kPluginVersionMinorV6 17

#define kSupportsTiles 0
#define kSupportsMultiResolution 1 // the RoD may not be the project extent (Auto size, Canvas size), and render() takes the output image at any size and offset
#define kSupportsRenderScale 1
#define kRenderThreadSafety eRenderFullySafe

#define kParamText "text"
#define kParamTextLabel "Text"
#define kParamTextHint "The text that will be drawn."
#define kParamTextHintV7 "The text that will be drawn. Not used if the Text File can be read and is not empty."

#define kParamFontSize "size"
#define kParamFontSizeLabel "Font size"
#define kParamFontSizeHint "The font size, in points at 96 dpi (an em of 4/3 of it, in pixels). Should not be used for animation, see the scale param."
#define kParamFontSizeHintV7 kParamFontSizeHint " Only used if Size unit is Pixels."
#define kParamFontSizeDefault 64
#define kParamFontSizeMin 1.
#define kParamFontSizeMax 10000.

// The "frame" that relative sizes and positions refer to: the Canvas size if it is set and
// Auto size is off, else the format (the output format in Natron, the project size elsewhere).
#define kFrameDescription "The frame is the Canvas size if it is set and Auto size is off, else the format (in Natron, the format of the output, which is the project format unless the Source input is connected)."

#define kParamSizeUnit "sizeUnit"
#define kParamSizeUnitLabel "Size unit"
#define kParamSizeUnitHint "Unit of the font size. Use a size relative to the frame height so that the text scales with the format. Changing the unit converts the font size so that the text keeps its size, unless 'Font size' or 'Font size (%)' is animated. Only the font size and the position can be relative: the stroke size, the letter and line spacing, the radii and the scroll stay in pixels. " kFrameDescription
#define kParamSizeUnitOptionPixels "Pixels", "The font size is given by 'Font size' (in points at 96 dpi, see its hint).", "pixels"
#define kParamSizeUnitOptionFrameHeight "% of frame height", "The font size is given by 'Font size (%)', as a percentage of the frame height.", "frameheight"
enum SizeUnitEnum
{
    eSizeUnitPixels = 0,
    eSizeUnitFrameHeight
};
#define kParamSizeUnitDefault eSizeUnitPixels

#define kParamFontSizeRelative "sizeRelative"
#define kParamFontSizeRelativeLabel "Font size (%)"
#define kParamFontSizeRelativeHint "Font size as a percentage of the frame height, used if 'Size unit' is '% of frame height'. It is in the same unit as 'Font size' (points at 96 dpi): 5% of a 1080-pixel-high frame is the same as a 'Font size' of 54, whose em is 72 pixels (4/3 of the size). The stroke size, the letter and line spacing and the radii stay in pixels. " kFrameDescription
#define kParamFontSizeRelativeDefault 5.
#define kParamFontSizeRelativeMin 0.01
#define kParamFontSizeRelativeMax 1000.

#define kParamPositionRelative "positionRelative"
#define kParamPositionRelativeLabel "Relative position"
#define kParamPositionRelativeHint "If checked, the Center is a position relative to the frame, (0,0) being its bottom-left corner and (1,1) its top-right corner, so that the text stays at the same place in the frame when the format changes. Checking or unchecking this converts the Center (and its keyframes) so that the text does not move. Only the position and the font size can be relative: the stroke size, the letter and line spacing, the radii and the scroll stay in pixels. Note that resetting the Center parameter to its default sets it to the center of the format in canonical coordinates, which is off-frame in relative mode: use the 'Reset Center' button instead. In scripts, set 'Relative position' before setting the Center, since changing it converts the Center. " kFrameDescription
#define kParamPositionRelativeDefault false

// Secret params holding the mode in which the stored size and Center are expressed. They,
// not the user-facing 'Size unit' and 'Relative position', decide how render(), the RoD and
// the interact interpret the values: Natron can restore the user-facing params without any
// instanceChanged (e.g. undoing a reset to default), and the conversion is not on its undo stack.
// Natron sends kOfxChangeUserEdited for many changes that are not user edits (restore defaults,
// link/expression refresh, undo), so instanceChanged alone cannot tell whether to convert:
// convert only if the new mode differs from the stored one. Restoring defaults resets these too.
#define kParamSizeUnitState "sizeUnitState"
#define kParamPositionRelativeState "positionRelativeState"

#define kParamFontName "name"
#define kParamFontNameLabel "Select font"
#define kParamFontNameHint "Select font family to be used.\n\nThis parameter is only used to set font family in the 'font' parameter. This parameter does not support animation, use the 'font' parameter for animation."
#define kParamFontNameDefault "Arial"
#define kParamFontNameAltDefault "DejaVu Sans" // failsafe on Linux/BSD

#define kParamFont "font"
#define kParamFontLabel "Font family"
#define kParamFontHint "The name of the font to be used.\n\nThis parameter can also be used to animate the font family."

#define kParamStyle "style"
#define kParamStyleLabel "Style"
#define kParamStyleHint "Font style."
#define kParamStyleHintV7 "Font style. Bold applies when Weight is at its default (Normal); another Weight wins."
#define kParamStyleDefault 0

#define kParamTextColor "color"
#define kParamTextColorLabel "Font color"
#define kParamTextColorHint "The fill color of the text to render."

#define kParamBGColor "backgroundColor"
#define kParamBGColorLabel "Background Color"
#define kParamBGColorHint "The fill color of the background."

#define kParamJustify "justify"
#define kParamJustifyLabel "Justify"
#define kParamJustifyHint "Text justify."
#define kParamJustifyHintV7 "Stretch the lines that are wrapped to the width of the canvas. Only used if Auto size and Transform (in the Transform tab or group) are unchecked and Wrap is not None."
#define kParamJustifyDefault false

#define kParamWrap "wrap"
#define kParamWrapLabel "Wrap"
#define kParamWrapHint "Word wrap. Disabled if auto size and/or Transform is enabled."
#define kParamWrapHintV7 "Wrap the lines that are longer than the width of the canvas. Only used if Auto size and Transform (in the Transform tab or group) are unchecked."
#define kParamWrapDefault 0

#define kParamAlign "align"
#define kParamAlignLabel "Horizontal align"
#define kParamAlignHint "Horizontal text align. Transform and auto size must be disabled and word wrap must be enabled (any option except none) to get anything else than left align."
#define kParamAlignHintV7 "Horizontal alignment of the lines: in the width of the canvas if Wrap is not None, else with each other (a single line then stays at the left). Only used if Transform (in the Transform tab or group) is unchecked, and not on an arc."
#define kParamAlignDefault 0

#define kParamVAlign "valign"
#define kParamVAlignLabel "Vertical align"
#define kParamVAlignHint "Vertical text align. Disabled if Transform and/or auto size is enabled."
#define kParamVAlignHintV7 "Vertical alignment of the text in the canvas. Only used if Auto size and Transform (in the Transform tab or group) are unchecked."
#define kParamVAlignDefault 0

// (also in the plug-in's description)
#define kMarkupExample "<b>bold</b>, <i>italic</i> and <span foreground=\"red\" size=\"larger\">larger and red</span>"

#define kParamMarkup "markup"
#define kParamMarkupLabel "Markup"
#define kParamMarkupHint "Pango Text Attribute Markup Language, https://docs.gtk.org/Pango/pango_markup.html . Colors don't work if Circle/Arc effect is used."
#define kParamMarkupHintV7 "If checked, the text is in Pango's markup language: tags set the style of a part of it, e.g. " kMarkupExample ". Write &amp; for an ampersand and &lt; for a less-than sign. Invalid markup (e.g. a tag that isn't closed) is drawn as plain text, tags included. The colors of the markup are only drawn without a stroke, a circle or an arc. All the tags: https://docs.gtk.org/Pango/pango_markup.html"
#define kParamMarkupDefault false

#define kParamAutoSize "autoSize"
#define kParamAutoSizeLabel "Auto size"
#define kParamAutoSizeHint "Set canvas sized based on text. This will disable word wrap, custom canvas size and circle effect. Transform functions should also not be used in combination with this feature."
#define kParamAutoSizeHintV7 "Fit the canvas to the text and its stroke. The Canvas size, the position and the transform (Center, Rotate, Scale, Skew), Wrap, Justify, Vertical align, the scroll, the circle and the arc are then not used."
#define kParamAutoSizeDefault false

#define kParamStretch "stretch"
#define kParamStretchLabel "Stretch"
#define kParamStretchHint "Width of the font relative to other designs within a family."
#define kParamStretchDefault 4

#define kParamWeight "weight"
#define kParamWeightLabel "Weight"
#define kParamWeightHint "The weight field specifies how bold or light the font should be."
#define kParamWeightDefault 5
#define kParamWeightBold 8 // the "Bold" option of the Weight menu

#define kParamFontVariations "fontVariations"
#define kParamFontVariationsLabel "Font variations"
#define kParamFontVariationsHint "The axes of a variable font, as comma-separated axis=value pairs (Pango's syntax), e.g. wght=650 or wght=650,wdth=80. The axes and their ranges come from the font: wght is the weight, wdth the width, slnt the slant, ital the italic, opsz the optical size, and a font may have axes of its own (its specimen page lists them). An axis set here overrides Weight and Stretch on that axis; an axis that the font doesn't have is ignored. Empty: none."

#define kParamFontAxes "fontAxes"
#define kParamFontAxesLabel "Font axes"
#define kParamFontAxesHint "The variation axes of the chosen font, which Font variations sets: one per line, its tag (the name to use in Font variations), its name, its range and its default value, and \"(hidden)\" for an axis that the font asks applications not to show. \"none\" for a font that isn't variable, \"font not installed\" for a family that isn't installed. It shows the font that the family, the Custom font(s), Style, Weight, Stretch and Font variations choose; with Markup, a span that sets its own font uses that font's axes. Read only, and not saved with the project."
#define kParamFontAxesPrefix "Font axes: " // Natron shows a label param's value in place of its label

#define kParamStrokeColor "strokeColor"
#define kParamStrokeColorLabel "Stroke color"
#define kParamStrokeColorHint "The fill color of the stroke to render."
#define kParamStrokeColorHintV7 "The color of the stroke. Only used with a stroke (Stroke size not 0, no circle or arc)."

#define kParamStrokeWidth "strokeSize"
#define kParamStrokeWidthLabel "Stroke size"
#define kParamStrokeWidthHint "Stroke size."
#define kParamStrokeWidthHintV7 "Width of the stroke, in pixels (0: no stroke). It is centered on the outline of the text, which covers its inner half. Text on a circle or an arc has no stroke."
#define kParamStrokeWidthDefault 0.0

#define kParamStrokeDash "strokeDash"
#define kParamStrokeDashLabel "Stroke dash length"
#define kParamStrokeDashLabelV7 "Stroke dash count"
#define kParamStrokeDashHint "The length of the dashes."
#define kParamStrokeDashHintV7 "How many values of the Stroke dash pattern are used. 0: a solid line. 1: dashes and gaps, both of the first length. 2: the first value is the length of the dashes, and the second the length of the gaps (a gap of 0, as in the default pattern, leaves the line solid). 3: the three values repeat, alternately on and off, so dashes and gaps swap at each repeat. Only used with a stroke (Stroke size not 0, no circle or arc)."
#define kParamStrokeDashDefault 0

#define kParamStrokeDashPattern "strokeDashPattern"
#define kParamStrokeDashPatternLabel "Stroke dash pattern"
#define kParamStrokeDashPatternHint "An array specifying alternate lengths of on and off stroke portions."
#define kParamStrokeDashPatternHintV7 "Lengths of the dashes and of the gaps between them, in pixels. The Stroke dash count says how many of the three values are used, and how. Only used with a stroke (Stroke size not 0, no circle or arc) and a Stroke dash count that is not 0."

#define kParamFontAA "antialiasing"
#define kParamFontAALabel "Antialiasing"
#define kParamFontAAHint "This specifies the type of antialiasing to do when rendering text."
#define kParamFontAAHintV7 "The type of antialiasing of the text. Subpixel is the same as Gray for text with a stroke, or on a circle or an arc, which is drawn as outlines."
#define kParamFontAADefault 0
#define kParamFontAANone 1 // the "None" option
#define kParamFontAASubpixel 3 // the "Subpixel" option

#define kParamSubpixel "subpixel"
#define kParamSubpixelLabel "Subpixel"
#define kParamSubpixelHint "The subpixel order specifies the order of color elements within each pixel on the display device when rendering with an antialiasing mode of Subpixel."
#define kParamSubpixelHintV7 "The order of the color elements within each pixel of the display device. Only used if Antialiasing is Subpixel, and not for text with a stroke, or on a circle or an arc."
#define kParamSubpixelDefault 0

#define kParamHintStyle "hintStyle"
#define kParamHintStyleLabel "Hint style"
#define kParamHintStyleHint "This controls whether to fit font outlines to the pixel grid, and if so, whether to optimize for fidelity or contrast."
#define kParamHintStyleDefault 0

#define kParamHintMetrics "hintMetrics"
#define kParamHintMetricsLabel "Hint metrics"
#define kParamHintMetricsHint "This controls whether metrics are quantized to integer values in device units."
#define kParamHintMetricsDefault 0

#define kParamLetterSpace "letterSpace"
#define kParamLetterSpaceLabel "Letter spacing"
#define kParamLetterSpaceHint "Spacing between letters. Disabled if markup is used."
#define kParamLetterSpaceHintV7 "Spacing between letters, in pixels (may be negative). Not used if Markup is checked."
#define kParamLetterSpaceDefault 0

#define kParamLineSpace "lineSpace"
#define kParamLineSpaceLabel "Line spacing"
#define kParamLineSpaceHint "Extra space between lines, in pixels (may be negative)."
#define kParamLineSpaceDefault 0.

#define kParamCircleRadius "circleRadius"
#define kParamCircleRadiusLabel "Circle radius"
#define kParamCircleRadiusHint "Circle radius. Effect only works if auto size is disabled."
#define kParamCircleRadiusHintV7 "Radius of the circle that the text is repeated around, in pixels (0: no circle). Not used if Auto size is checked."
#define kParamCircleRadiusDefault 0

#define kParamCircleWords "circleWords"
#define kParamCircleWordsLabel "Circle Words"
#define kParamCircleWordsHint "X times text in circle."
#define kParamCircleWordsHintV7 "The number of times that the text is repeated around the circle. Only used with a circle (Circle radius not 0, Auto size unchecked)."
#define kParamCircleWordsDefault 10

#define kParamCanvas "canvas"
#define kParamCanvasLabel "Canvas size"
#define kParamCanvasHint "Set canvas size, default (0) is project format. Disabled if auto size is active."
#define kParamCanvasHintV7 "Set canvas size in pixels, default (0) is project format. Disabled if auto size is active."
#define kParamCanvasDefault 0

#define kParamArcRadius "arcRadius"
#define kParamArcRadiusLabel "Arc Radius"
#define kParamArcRadiusHint "Arc path radius (size of the path). The Arc effect is an experimental feature. Effect only works if auto size is disabled."
#define kParamArcRadiusHintV7 "Radius of the arc that the text follows, in pixels. Only used with an arc (Arc Angle not 0, no circle, Auto size unchecked). The arc is an experimental feature."
#define kParamArcRadiusDefault 100.0

#define kParamArcAngle "arcAngle"
#define kParamArcAngleLabel "Arc Angle"
#define kParamArcAngleHint "Arc Angle, set to 360 for a full circle. The Arc effect is an experimental feature. Effect only works if auto size is disabled."
#define kParamArcAngleHintV7 "Angle of the arc that the first line of the text follows, in degrees (0: no arc, 360: a full circle). The arc starts at the right and goes clockwise; Rotate turns it. Not used if Auto size is checked or if the Circle radius is not 0. The arc is an experimental feature."
#define kParamArcAngleDefault 0

#define kParamPositionMove "transform"
#define kParamPositionMoveLabel "Transform"
#define kParamPositionMoveHint "Use transform overlay for text position."
#define kParamPositionMoveHintV7 "If checked, the text is placed at the Center, which the overlay moves. If unchecked, it is placed in the canvas, with Wrap, Horizontal align, Vertical align and the scroll; Rotate, Scale and Skew still apply, about the Center."
#define kParamPositionMoveDefault true

#define kParamTextFile "file"
#define kParamTextFileLabel "Text File"
#define kParamTextFileHint "Use text from filename."
#define kParamTextFileHintV7 "Draw the text of this file instead of the Text, which is still used if the file is empty or cannot be read."

#define kParamSubtitleFile "subtitle"
#define kParamSubtitleFileLabel "Subtitle File"
#define kParamSubtitleFileHint "Load and animate a subtitle file (SRT)."
#define kParamSubtitleFileHintV7 "Load a subtitle file (SRT): its subtitles replace the Text, as keyframes. Not used if the Text File can be read and is not empty."

#define kParamFPS "fps"
#define kParamFPSLabel "Frame Rate"
#define kParamFPSHint "The frame rate of the project, for use with subtitles."
#define kParamFPSHintV7 "The frame rate that converts the times of the subtitles to frames when the Subtitle File is loaded: set it before choosing the file. Not used if the Text File can be read and is not empty."
#define kParamFPSDefault 24.0

// v7, whose transform has no Translate (SupportExt's hint is "Center of rotation and scale.")
#define kParamTransformCenterHintV7 "Where the text is placed if Transform is checked, and the center of rotation and scale."

#define kParamCenterInteract "centerInteract"
#define kParamCenterInteractLabel "Center Interact"
#define kParamCenterInteractHint "Center the text in the interact."
#define kParamCenterInteractHintV7 "If checked, the middle of the text is at the Center, else its top-left corner. Only used if Transform is checked and Auto size is unchecked, and not on a circle or an arc."
#define kParamCenterInteractDefault false

#define kParamFontOverride "custom"
#define kParamFontOverrideLabel "Custom font(s)"
#define kParamFontOverrideHint "Add custom font(s) to the font list. This can be a font file or a directory with fonts.\n\nIf you want a portable project copy all used fonts to [Project]/fonts (or similar) and reference them here."

#define kParamScrollX "scrollX"
#define kParamScrollXLabel "Scroll X"
#define kParamScrollXHint "Scroll canvas X. Only works if Transform, AutoSize, Circle and Arc is disabled/not used."
#define kParamScrollXHintV7 "Moves the text horizontally from its place in the canvas, in pixels: to the right if positive, to the left if negative. Animate it to make a crawling title. Only used if Auto size and Transform (in the Transform tab or group) are unchecked, and not on a circle or an arc."
#define kParamScrollXDefault 0

#define kParamScrollY "scrollY"
#define kParamScrollYLabel "Scroll Y"
#define kParamScrollYHint "Scroll canvas Y. Only works if Transform, AutoSize, Circle and Arc is disabled/not used."
#define kParamScrollYHintV7 "Moves the text vertically from its place in the canvas, in pixels: down if positive, up if negative. Animate it to make a rolling title (end credits roll up: from positive to negative values). Only used if Auto size and Transform (in the Transform tab or group) are unchecked, and not on a circle or an arc."
#define kParamScrollYDefault 0

#define kParamGeneratorRange "frameRange"
#define kParamGeneratorRangeLabel "Frame Range"
#define kParamGeneratorRangeHint "Time domain."

// v7: the Font page, or group on the hosts that don't show several pages, and the groups
#define kPageFont "fontPage"
#define kGroupFont "fontGroup"
#define kPageFontLabel "Font"
#define kPageFontHint "The font, its size and how it is drawn."

#define kGroupAlignment "alignmentGroup"
#define kGroupAlignmentLabel "Alignment"
#define kGroupAlignmentHint "Wrapping, alignment and scroll of the text in the canvas. To use them, uncheck Transform (in the Transform tab or group)."

#define kGroupLayout "layoutGroup"
#define kGroupLayoutLabel "Layout"
#define kGroupLayoutHint "Text on a circle or an arc."

#define kGroupStroke "strokeGroup"
#define kGroupStrokeLabel "Stroke"
#define kGroupStrokeHint "The outline of the text."

// added to the hints of the transform and of its page or group (ofxsTransformDefinePage()), which don't know of Auto size
#define kTransformHintAutoSize " Not used if Auto size is checked."

using namespace OFX;
static bool gHostIsNatron = false;

// Owners of the cairo and Pango handles, so that they are released when render() throws (e.g. on a
// cairo error). Explicit deleters: MinGW rejects dllimported functions as template arguments.
struct CairoSurfaceDeleter { void operator()(cairo_surface_t* p) const { cairo_surface_destroy(p); } };
struct CairoDeleter { void operator()(cairo_t* p) const { cairo_destroy(p); } };
struct CairoFontOptionsDeleter { void operator()(cairo_font_options_t* p) const { cairo_font_options_destroy(p); } };
struct PangoLayoutDeleter { void operator()(PangoLayout* p) const { g_object_unref(p); } };
struct PangoAttrListDeleter { void operator()(PangoAttrList* p) const { pango_attr_list_unref(p); } };
struct FcConfigDeleter { void operator()(FcConfig* p) const { FcConfigDestroy(p); } };
struct PangoFontMapDeleter { void operator()(PangoFontMap* p) const { g_object_unref(p); } };
struct GObjectDeleter { void operator()(gpointer p) const { g_object_unref(p); } };
struct PangoFontDescriptionDeleter { void operator()(PangoFontDescription* p) const { pango_font_description_free(p); } };
typedef std::unique_ptr<PangoFontDescription, PangoFontDescriptionDeleter> PangoFontDescriptionPtr;
typedef std::unique_ptr<PangoFontMap, PangoFontMapDeleter> PangoFontMapPtr;

static
std::list<std::string> _genFonts(OFX::ChoiceParam *fontName, OFX::StringParam *fontOverride, FcConfig *fontConfig, bool properMenu, const std::string& fontNameDefault, const std::string& fontNameAltDefault)
{
    int defaultFont = -1; // -1: not found
    int altFont = -1;
    int fontIndex = 0;

    // if no config was given, use a temporary one and release it before returning
    FcConfig *tmpConfig = NULL;
    if (!fontConfig) {
        fontConfig = tmpConfig = FcInitLoadConfigAndFonts();
    }

    if (fontOverride) {
        std::string fontCustom;
        fontOverride->getValue(fontCustom);
        if (!fontCustom.empty()) {
            const FcChar8 * fileCustom = (const FcChar8 *)fontCustom.c_str();
            FcConfigAppFontAddFile(fontConfig,fileCustom);
        }
    }

    FcPattern *p = FcPatternCreate();
    FcObjectSet *os = FcObjectSetBuild (FC_FAMILY,NULL);
    FcFontSet *fs = FcFontList(fontConfig, p, os);
    std::list<std::string> fonts;
    for (int i=0; fs && i < fs->nfont; i++) {
        FcPattern *font = fs->fonts[i]; // owned by fs
        FcChar8 *s = font ? FcPatternFormat(font,(const FcChar8 *)"%{family[0]}") : NULL;
        if (s) {
            std::string fontName(reinterpret_cast<char*>(s));
            fonts.push_back(fontName);
            FcStrFree(s);
        }
    }
    if (fs) {
        FcFontSetDestroy(fs); // also destroys the patterns it contains
    }
    if (os) {
        FcObjectSetDestroy(os);
    }
    if (p) {
        FcPatternDestroy(p);
    }
    if (tmpConfig) {
        FcConfigDestroy(tmpConfig);
    }

    fonts.sort();
    fonts.unique();

    std::vector<std::string> items; // the options of the menu
    std::list<std::string>::const_iterator font;
    for(font = fonts.begin(); font != fonts.end(); ++font) {
        std::string fontNameString = *font;
        if ( fontNameString.empty() ) {
            continue; // not a usable font, and the descriptor's menu leaves it out too
        }
        std::string fontItem;
        if (properMenu) {
            fontItem=cascadeOption(fontNameString);
        } else {
            fontItem=fontNameString;
        }

        items.push_back(fontItem);
        if (fontNameString == fontNameDefault) {
            defaultFont=fontIndex;
        }
        if (fontNameString == fontNameAltDefault) {
            altFont=fontIndex;
        }

        fontIndex++;
    }

    if (fontName) {
        std::vector<std::string> current;
        fontName->getOptions(&current);
        // only if the options change: Natron takes a menu that a plug-in rebuilds while it creates an
        // instance, even with the same options, as a change of the menu's saved value, and every
        // project with a Text node loaded marked modified
        if (current != items) {
            fontName->resetOptions();
            for (const std::string& item : items) {
                fontName->appendOption(item);
            }
        }
        if (defaultFont >= 0) {
            fontName->setDefault(defaultFont);
        } else if (altFont >= 0) {
            fontName->setDefault(altFont);
        }
    }

    return fonts;
}

// What makeLayout() makes: v7 uses one layout in render() and getRegionOfDefinition(); v6 keeps
// its two.
enum LayoutUseEnum
{
    eLayoutV7,
    eLayoutV6Render, // without the letter spacing, which v6 render() sets after the vertical alignment
    eLayoutV6RoD // without the hinting and antialiasing options, as the v6 RoD
};

class TextFXPlugin : public OFX::ImageEffect
{
public:
    TextFXPlugin(OfxImageEffectHandle handle, bool v7);
    virtual ~TextFXPlugin();

    /* Override the render */
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;

    /* override changedParam */
    virtual void changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // override the rod call
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* override the time domain action, only for the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;

    virtual void getClipPreferences(OFX::ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    void loadSRT();
    void resetCenter(double time);
    static void setFontDesc(int stretch, int weight, PangoFontDescription* desc);
    /** @brief v7's font description: the family as it is, the Style, Weight and Stretch, and the
        Font variations, at size points */
    static PangoFontDescriptionPtr fontDescriptionV7(const std::string& family, int style, int weight, int stretch, const std::string& variations, double size);
    /** @brief v7: sets Font axes to the variation axes of the font that the font params choose at time */
    void updateFontAxes(double time);

    /** @brief a new layout for cr on fontmap (a FontmapLease's) with the text params at time, at the
        render scale (autoSize: as in getRelativeFrame()); markup: out, the Markup param, or false if
        the text didn't parse */
    std::unique_ptr<PangoLayout, PangoLayoutDeleter> makeLayout(cairo_t* cr, PangoFontMap* fontmap, double time, bool autoSize, const OfxPointD& renderScale, LayoutUseEnum use, bool* markup);

    /** @brief The frame that relative font sizes and positions refer to, in canonical coordinates. */
    OfxRectD getRelativeFrame(double time, bool autoSize) const;
    OfxRectD getRelativeFrame(double time) const;

    bool isPositionRelative(double time) const;
    int getSizeUnit(double time) const;

    /** @brief return a new reference to the current fontconfig config (may be NULL), release it with FcConfigDestroy() */
    FcConfig* fcConfigRef();

private:
    /** @brief the current fontconfig config (a reference of its own, from fcConfigRef()) and a
        fontmap that uses it, for one render or one measurement: an idle one of _fontmaps, else a
        new one (NULL if pango has no FreeType support: the layouts then use the default fontmap).
        The lease gives the fontmap back to _fontmaps if its config is still the current one.
        Declare it before the layouts made on it, which must be released first. */
    class FontmapLease
    {
    public:
        explicit FontmapLease(TextFXPlugin& effect);
        ~FontmapLease();
        FontmapLease(const FontmapLease&) = delete;
        FontmapLease& operator=(const FontmapLease&) = delete;
        FcConfig* fcConfig() const { return _fcConfig.get(); }
        PangoFontMap* get() const { return _fontmap.get(); }

    private:
        TextFXPlugin& _effect;
        const std::unique_ptr<FcConfig, FcConfigDeleter> _fcConfig; // released after _fontmap
        PangoFontMapPtr _fontmap;
    };

    /** @brief The font family at time: the Font family string, or, if it is empty, the option of the menu
        (without the prefix of Natron's cascading menu), or the default font. knownOption: out, whether the
        menu's value is one of its options, or the menu is not read (the string is set), or it has no options
        (no font is installed) */
    std::string getFontFamily(double time, bool* knownOption) const;
    /** @brief Fails the render (ofxsRenderFailsUnless) if a Choice param that it uses has a value at time that
        is not one of its options, or if fcConfig has no font of the font family; the other actions use the
        default option (makeLayout() sets nothing for an unknown value) */
    void checkRenderParams(double time, FcConfig* fcConfig);
    // The font size in the unit of the size param (scaled by renderScale in render).
    double getFontSize(double time, bool autoSize) const;
    void convertSizeUnit(double time, int sizeUnit);
    bool convertPositionRelative(double time, bool relative);
    double getPAR() const;
    void updateParamsState();
    void updatePositionIncrement(bool relative);

    // From v7, the Center is in canonical coordinates in render(), the text is drawn in
    // canonical units (render scale aside), and the Canvas is in pixels. v6 took the Center as
    // pixels at scale 1 from the RoD origin, drew in pixels, and took the Canvas as a canonical
    // size, which is only right if PAR = 1 and the RoD starts at (0,0) (issue #70). v6 renders
    // as before, for old projects.
    // Line spacing, Font variations and Font axes, and the relative size and position (and their
    // state params) exist in v7 only: in v6 these pointers are NULL.
    const bool _v7;

    // do not need to delete these, the ImageEffect is managing them for us
    OFX::Clip *_dstClip;
    OFX::StringParam *_text;
    OFX::IntParam *_fontSize;
    OFX::ChoiceParam *_sizeUnit;
    OFX::DoubleParam *_fontSizeRelative;
    OFX::BooleanParam *_positionRelative;
    OFX::IntParam *_sizeUnitState;
    OFX::BooleanParam *_positionRelativeState;
    OFX::RGBAParam *_textColor;
    OFX::RGBAParam *_bgColor;
    OFX::StringParam *_font;
    OFX::BooleanParam *_justify;
    OFX::ChoiceParam *_wrap;
    OFX::ChoiceParam *_align;
    OFX::ChoiceParam *_valign;
    OFX::BooleanParam *_markup;
    OFX::ChoiceParam *_style;
    OFX::BooleanParam *auto_;
    OFX::ChoiceParam *stretch_;
    OFX::ChoiceParam *weight_;
    OFX::StringParam *_fontVariations; // v7
    OFX::StringParam *_fontAxes; // v7
    OFX::RGBAParam *strokeColor_;
    OFX::DoubleParam *strokeWidth_;
    OFX::IntParam *strokeDash_;
    OFX::Double3DParam *strokeDashPattern_;
    OFX::ChoiceParam *fontAA_;
    OFX::ChoiceParam *subpixel_;
    OFX::ChoiceParam *_hintStyle;
    OFX::ChoiceParam *_hintMetrics;
    OFX::DoubleParam *_circleRadius;
    OFX::IntParam *_circleWords;
    OFX::IntParam *_letterSpace;
    OFX::DoubleParam *_lineSpace;
    OFX::Int2DParam *_canvas;
    OFX::DoubleParam *_arcRadius;
    OFX::DoubleParam *_arcAngle;
    OFX::DoubleParam *_rotate;
    OFX::Double2DParam *_scale;
    OFX::Double2DParam *_position;
    OFX::BooleanParam *_move;
    OFX::StringParam *_txt;
    OFX::DoubleParam *_skewX;
    OFX::DoubleParam *_skewY;
    OFX::BooleanParam *_scaleUniform;
    OFX::ChoiceParam *_skewOrder; // used from v7
    OFX::BooleanParam *_centerInteract;
    OFX::PushButtonParam *_resetCenter;
    OFX::BooleanParam *_interactive;
    OFX::BooleanParam *_showInteract; // v7, only with the group of the transform (not in Natron)
    std::optional<OFX::TransformGroupFolds> _transformGroupFolds; // v7
    OFX::ChoiceParam *_fontName;
    OFX::StringParam *_fontOverride;
    // After construction, _fcConfig is replaced (never modified) under _fcConfigMutex,
    // because render threads may be using it concurrently (see fcConfigRef()).
    FcConfig* _fcConfig;
    std::mutex _fcConfigMutex;
    // The idle fontmaps of _fcConfig (FontmapLease), under _fcConfigMutex, emptied when _fcConfig
    // is replaced: a new fontmap starts with empty font caches, and pango starts a thread for
    // each one, which made renders and getRegionOfDefinition() calls several times slower than
    // on a fontmap that is used again. A fontmap isn't thread-safe: a lease gives it to one
    // render or measurement at a time. There are at most as many as the renders and measurements
    // that the instance ran at the same time, and each one keeps its caches and pango's thread
    // until _fcConfig is replaced or the instance is destroyed. Not the thread's default
    // fontmap, which lives as long as the thread and which the thread's other users share
    // (librsvg's, in ReadSVG).
    std::vector<PangoFontMapPtr> _fontmaps;
    OFX::DoubleParam *_scrollX;
    OFX::DoubleParam *_scrollY;
    OFX::StringParam *_srt;
    OFX::DoubleParam *_fps;
    OFX::Int2DParam  *_range;
};

TextFXPlugin::TextFXPlugin(OfxImageEffectHandle handle, bool v7)
: OFX::ImageEffect(handle)
, _v7(v7)
, _dstClip(NULL)
, _text(NULL)
, _fontSize(NULL)
, _sizeUnit(NULL)
, _fontSizeRelative(NULL)
, _positionRelative(NULL)
, _sizeUnitState(NULL)
, _positionRelativeState(NULL)
, _textColor(NULL)
, _bgColor(NULL)
, _font(NULL)
, _justify(NULL)
, _wrap(NULL)
, _align(NULL)
, _valign(NULL)
, _markup(NULL)
, _style(NULL)
, auto_(NULL)
, stretch_(NULL)
, weight_(NULL)
, _fontVariations(NULL)
, _fontAxes(NULL)
, strokeColor_(NULL)
, strokeWidth_(NULL)
, strokeDash_(NULL)
, strokeDashPattern_(NULL)
, fontAA_(NULL)
, subpixel_(NULL)
, _hintStyle(NULL)
, _hintMetrics(NULL)
, _circleRadius(NULL)
, _circleWords(NULL)
, _letterSpace(NULL)
, _lineSpace(NULL)
, _canvas(NULL)
, _arcRadius(NULL)
, _arcAngle(NULL)
, _rotate(NULL)
, _scale(NULL)
, _position(NULL)
, _move(NULL)
, _txt(NULL)
, _skewX(NULL)
, _skewY(NULL)
, _scaleUniform(NULL)
, _skewOrder(NULL)
, _centerInteract(NULL)
, _resetCenter(NULL)
, _interactive(NULL)
, _showInteract(NULL)
, _fontName(NULL)
, _fontOverride(NULL)
, _fcConfig(NULL)
, _scrollX(NULL)
, _scrollY(NULL)
, _srt(NULL)
, _fps(NULL)
, _range(NULL)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    assert(_dstClip && _dstClip->getPixelComponents() == OFX::ePixelComponentRGBA);

    _text = fetchStringParam(kParamText);
    _fontSize = fetchIntParam(kParamFontSize);
    if (_v7) {
        _sizeUnit = fetchChoiceParam(kParamSizeUnit);
        _fontSizeRelative = fetchDoubleParam(kParamFontSizeRelative);
        _positionRelative = fetchBooleanParam(kParamPositionRelative);
        _sizeUnitState = fetchIntParam(kParamSizeUnitState);
        _positionRelativeState = fetchBooleanParam(kParamPositionRelativeState);
        _lineSpace = fetchDoubleParam(kParamLineSpace);
        _fontVariations = fetchStringParam(kParamFontVariations);
        _fontAxes = fetchStringParam(kParamFontAxes);
        _transformGroupFolds.emplace(*this);
        if ( paramExists(kParamTransformGroup) ) {
            _showInteract = fetchBooleanParam(kParamTransformInteractOpen);
        }
    }
    _fontName = fetchChoiceParam(kParamFontName);
    _textColor = fetchRGBAParam(kParamTextColor);
    _bgColor = fetchRGBAParam(kParamBGColor);
    _font = fetchStringParam(kParamFont);
    _justify = fetchBooleanParam(kParamJustify);
    _wrap = fetchChoiceParam(kParamWrap);
    _align = fetchChoiceParam(kParamAlign);
    _valign = fetchChoiceParam(kParamVAlign);
    _markup = fetchBooleanParam(kParamMarkup);
    _style = fetchChoiceParam(kParamStyle);
    auto_ = fetchBooleanParam(kParamAutoSize);
    stretch_ = fetchChoiceParam(kParamStretch);
    weight_ = fetchChoiceParam(kParamWeight);
    strokeColor_ = fetchRGBAParam(kParamStrokeColor);
    strokeWidth_ = fetchDoubleParam(kParamStrokeWidth);
    strokeDash_ = fetchIntParam(kParamStrokeDash);
    strokeDashPattern_ = fetchDouble3DParam(kParamStrokeDashPattern);
    fontAA_ = fetchChoiceParam(kParamFontAA);
    subpixel_ = fetchChoiceParam(kParamSubpixel);
    _hintStyle = fetchChoiceParam(kParamHintStyle);
    _hintMetrics = fetchChoiceParam(kParamHintMetrics);
    _circleRadius = fetchDoubleParam(kParamCircleRadius);
    _circleWords = fetchIntParam(kParamCircleWords);
    _letterSpace = fetchIntParam(kParamLetterSpace);
    _canvas = fetchInt2DParam(kParamCanvas);
    _arcRadius = fetchDoubleParam(kParamArcRadius);
    _arcAngle = fetchDoubleParam(kParamArcAngle);
    _rotate = fetchDoubleParam(kParamTransformRotateOld);
    _scale = fetchDouble2DParam(kParamTransformScaleOld);
    _position = fetchDouble2DParam(kParamTransformCenterOld);
    _move = fetchBooleanParam(kParamPositionMove);
    _txt = fetchStringParam(kParamTextFile);
    _skewX = fetchDoubleParam(kParamTransformSkewXOld);
    _skewY = fetchDoubleParam(kParamTransformSkewYOld);
    _scaleUniform = fetchBooleanParam(kParamTransformScaleUniformOld);
    _skewOrder = fetchChoiceParam(kParamTransformSkewOrderOld);
    _centerInteract = fetchBooleanParam(kParamCenterInteract);
    _resetCenter = fetchPushButtonParam(kParamTransformResetCenterOld);
    _interactive = fetchBooleanParam(kParamTransformInteractiveOld);
    _fontOverride = fetchStringParam(kParamFontOverride);
    _scrollX = fetchDoubleParam(kParamScrollX);
    _scrollY = fetchDoubleParam(kParamScrollY);
    _srt = fetchStringParam(kParamSubtitleFile);
    _fps = fetchDoubleParam(kParamFPS);
    if (getContext() == eContextGeneral) {
        _range   = fetchInt2DParam(kParamGeneratorRange);
        assert(_range);
    }

    assert(!_v7 || (_sizeUnit && _fontSizeRelative && _positionRelative && _sizeUnitState && _positionRelativeState && _lineSpace && _fontVariations && _fontAxes));
    assert(_text && _fontSize && _fontName && _textColor && _bgColor && _font && _wrap
           && _justify && _align && _valign && _markup && _style && auto_ && stretch_ && weight_ && strokeColor_
           && strokeWidth_ && strokeDash_ && strokeDashPattern_ && fontAA_ && subpixel_ && _hintStyle
           && _hintMetrics && _circleRadius && _circleWords && _letterSpace && _canvas
           && _arcRadius && _arcAngle && _rotate && _scale && _position && _move && _txt
           && _skewX && _skewY && _scaleUniform && _skewOrder && _centerInteract && _resetCenter && _interactive && _fontOverride && _scrollX && _scrollY
           && _srt && _fps);

    _fcConfig = FcInitLoadConfigAndFonts();

    _genFonts(_fontName, _fontOverride, _fcConfig, gHostIsNatron, kParamFontNameDefault, kParamFontNameAltDefault);

    // Setup selected font
    std::string font, fontName;
    _font->getValue(font);
    int fontID;
    int fontCount = _fontName->getNOptions();
    _fontName->getValue(fontID);
    if (fontID >= 0 && fontID < fontCount) {
        fontName = cascadeOptionName(*_fontName, fontID, gHostIsNatron);
    }
    if (font.empty() && !fontName.empty()) {
        _font->setValue(fontName);
    } else if (fontName != font) { // always prefer font
        for (int x = 0; x < fontCount; ++x) {
            const std::string fontFound = cascadeOptionName(*_fontName, x, gHostIsNatron);
            if (!fontFound.empty()) {
                if (fontFound == font) {
                    _fontName->setValue(x);
                    break;
                }
            }
        }
    }

    // need to set a default or else font will be empty if we reset to default
    _font->setDefault(font.empty()? fontName : font);

    if (_v7) {
        updateParamsState();
        if ( _positionRelativeState->getValue() ) {
            updatePositionIncrement(true);
        }
        // not saved: computed for a loaded project too. ofxParam.h: "paramSetValue should only be
        // called from within a ::kOfxActionInstanceChanged or interact action": a host that refuses
        // it here leaves the line empty until a font param changes, rather than fail the instance
        try {
            updateFontAxes( timeLineGetTime() );
        } catch (const OFX::Exception::Suite&) {
        }
    }

    // hosts that ignore normalised defaults (e.g. Resolve, VEGAS): the default Center is the
    // project centre. Not in relative mode, where a Center of (0.5, 0.5) is the frame centre.
    if ( !_v7 || !_positionRelativeState->getValue() ) {
        ofxsTransformDenormaliseDefaults(*this, /*oldParams=*/true);
    }
}

TextFXPlugin::~TextFXPlugin()
{
    _fontmaps.clear(); // no render or measurement is running (no lease)
    if (_fcConfig) {
        FcConfigDestroy(_fcConfig);
    }
}

TextFXPlugin::FontmapLease::FontmapLease(TextFXPlugin& effect)
: _effect(effect)
, _fcConfig( effect.fcConfigRef() )
{
    {
        std::lock_guard<std::mutex> lock(_effect._fcConfigMutex);
        if (_fcConfig.get() == _effect._fcConfig && !_effect._fontmaps.empty()) {
            _fontmap = std::move(_effect._fontmaps.back());
            _effect._fontmaps.pop_back();
            return;
        }
    }
    _fontmap.reset( RichText::createFontMap( _fcConfig.get() ) );
}

TextFXPlugin::FontmapLease::~FontmapLease()
{
    if (!_fontmap) {
        return;
    }
    std::lock_guard<std::mutex> lock(_effect._fcConfigMutex);
    // the lease's reference keeps its config alive: no other config can have its address
    if (_fcConfig.get() == _effect._fcConfig) {
        try {
            _effect._fontmaps.push_back( std::move(_fontmap) );
        } catch (const std::bad_alloc&) {
            // _fontmap is unchanged: released with the lease
        }
    }
    // else the config was replaced: the fontmap is released with the lease
}

FcConfig*
TextFXPlugin::fcConfigRef()
{
    std::lock_guard<std::mutex> lock(_fcConfigMutex);
    if (_fcConfig) {
        FcConfigReference(_fcConfig);
    }
    return _fcConfig;
}

void TextFXPlugin::resetCenter(double time) {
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
    if ( isPositionRelative(time) ) {
        const OfxRectD frame = getRelativeFrame(time);
        if ( (frame.x2 <= frame.x1) || (frame.y2 <= frame.y1) ) {
            return;
        }
        newCenter.x = (newCenter.x - frame.x1) / (frame.x2 - frame.x1);
        newCenter.y = (newCenter.y - frame.y1) / (frame.y2 - frame.y1);
    }
    if (_position) {
        _position->setValue(newCenter.x, newCenter.y);
    }
}

// The canonical size of a width in pixels at scale 1. Hosts get the pixel RoD as
// ceil(x2 * renderScale / PAR) (e.g. Natron's RectD::toPixelEnclosing), and w * PAR / PAR can
// be w plus a rounding error (e.g. w = 31 and PAR = 16/15), which would add a column: make it
// slightly smaller, by far more than any rounding error, even with -ffast-math.
static double
pixelWidthToCanonical(int w, double par)
{
    if (par == 1.) {
        return w;
    }

    return w * par * (1. - 1e-12);
}

OfxRectD TextFXPlugin::getRelativeFrame(double time, bool autoSize) const
{
    OfxRectD frame = {0., 0., 0., 0.};
    if (!autoSize) {
        int cwidth = 0, cheight = 0;
        _canvas->getValueAtTime(time, cwidth, cheight);
        // same condition as in getRegionOfDefinition(), where the canvas becomes the RoD
        if (cwidth > 0 && cheight > 0) {
            // v7: the canvas is in pixels (v6: canonical)
            frame.x2 = _v7 ? pixelWidthToCanonical(cwidth, getPAR()) : cwidth;
            frame.y2 = cheight;
            return frame;
        }
    }
#ifdef OFX_EXTENSIONS_NATRON
    // kOfxImageClipPropFormat (Natron) is the format of the stream, in pixel coordinates.
    // It is the project format if Source is not connected. Other hosts leave it empty.
    OfxRectI format;
    _dstClip->getFormat(format);
    if (format.x2 > format.x1 && format.y2 > format.y1) {
        const double par = _dstClip->getPixelAspectRatio();
        frame.x1 = format.x1 * par;
        frame.x2 = format.x2 * par;
        frame.y1 = format.y1;
        frame.y2 = format.y2;
        return frame;
    }
#endif
    // kOfxImageEffectPropProjectSize/Offset are in canonical coordinates
    const OfxPointD size = getProjectSize();
    const OfxPointD offset = getProjectOffset();
    frame.x1 = offset.x;
    frame.y1 = offset.y;
    frame.x2 = offset.x + size.x;
    frame.y2 = offset.y + size.y;
    return frame;
}

OfxRectD TextFXPlugin::getRelativeFrame(double time) const
{
    return getRelativeFrame(time, auto_->getValueAtTime(time));
}

bool TextFXPlugin::isPositionRelative(double time) const
{
    if (!_positionRelativeState) {
        return false; // v6
    }
    return _positionRelativeState->getValueAtTime(time);
}

// The Size unit of a value of the Size unit menu or of its state: a value that is not an option (a project
// or a script can set one) is Pixels.
static SizeUnitEnum
sizeUnitFromValue(int value)
{
    return (value == eSizeUnitFrameHeight) ? eSizeUnitFrameHeight : eSizeUnitPixels;
}

int TextFXPlugin::getSizeUnit(double time) const
{
    if (!_sizeUnitState) {
        return eSizeUnitPixels; // v6
    }
    return sizeUnitFromValue( _sizeUnitState->getValueAtTime(time) );
}

double TextFXPlugin::getFontSize(double time, bool autoSize) const
{
    if (getSizeUnit(time) == eSizeUnitFrameHeight) {
        const OfxRectD frame = getRelativeFrame(time, autoSize);
        return (frame.y2 - frame.y1) * _fontSizeRelative->getValueAtTime(time) / 100.;
    }
    return _fontSize->getValueAtTime(time);
}

// Number of keyframes, 0 if the host cannot tell (the keyframe functions of the parameter
// suite are optional).
static int
getNumKeys(OFX::ValueParam* param)
{
    try {
        return param->getNumKeys();
    } catch (const OFX::Exception::Suite&) {
        return 0;
    }
}

// Convert the font size to the new unit, so that the text keeps its size.
// Animated sizes are left as they are.
void TextFXPlugin::convertSizeUnit(double time, int sizeUnit)
{
    if (getNumKeys(_fontSize) > 0 || getNumKeys(_fontSizeRelative) > 0) {
        return;
    }
    const OfxRectD frame = getRelativeFrame(time);
    const double height = frame.y2 - frame.y1;
    if (height <= 0.) {
        return;
    }
    if (sizeUnit == eSizeUnitFrameHeight) {
        // clamp to the param range
        const double fontSizeRelative = _fontSize->getValue() * 100. / height;
        _fontSizeRelative->setValue( (std::max)(kParamFontSizeRelativeMin, (std::min)(fontSizeRelative, kParamFontSizeRelativeMax)) );
    } else {
        const double fontSize = std::floor(_fontSizeRelative->getValue() * height / 100. + 0.5);
        _fontSize->setValue( (int)(std::max)(kParamFontSizeMin, (std::min)(fontSize, kParamFontSizeMax)) );
    }
}

static OfxPointD
convertPosition(const OfxPointD& p, const OfxRectD& frame, bool toRelative)
{
    OfxPointD ret;
    if (toRelative) {
        ret.x = (p.x - frame.x1) / (frame.x2 - frame.x1);
        ret.y = (p.y - frame.y1) / (frame.y2 - frame.y1);
    } else {
        ret.x = frame.x1 + p.x * (frame.x2 - frame.x1);
        ret.y = frame.y1 + p.y * (frame.y2 - frame.y1);
    }
    return ret;
}

double TextFXPlugin::getPAR() const
{
    const double par = _dstClip->getPixelAspectRatio();
    return (par > 0.) ? par : 1.;
}

// Convert the Center (and its keyframes) to/from relative coordinates, so that the rendered
// text does not move (v7 only: the Center and the frame are canonical).
bool TextFXPlugin::convertPositionRelative(double time, bool relative)
{
    const OfxRectD frame = getRelativeFrame(time);
    if ( (frame.x2 <= frame.x1) || (frame.y2 <= frame.y1) ) {
        return false;
    }
    const int nKeys = getNumKeys(_position);
    const int n = (nKeys == 0) ? 1 : nKeys;
    for (int i = 0; i < n; ++i) {
        const double t = (nKeys == 0) ? time : _position->getKeyTime(i);
        OfxPointD p;
        _position->getValueAtTime(t, p.x, p.y);
        p = convertPosition(p, frame, relative);
        if (nKeys == 0) {
            _position->setValue(p);
        } else {
            _position->setValueAtTime(t, p);
        }
    }

    return true;
}

// A relative Center needs finer steps than the canonical one (see ofxsTransformDescribeParams()).
// kOfxParamPropIncrement and kOfxParamPropDigits are read/write on param instances.
void TextFXPlugin::updatePositionIncrement(bool relative)
{
    try {
        _position->setIncrement(relative ? 0.001 : 1.);
        _position->setDigits(relative ? 4 : 2);
    } catch (const std::exception&) {
        // the host does not let us change them: not a problem
    }
}

// v7: enables the params that the render uses, and disables the others: the conditions are those of
// render(), makeLayout() and getRegionOfDefinition().
void TextFXPlugin::updateParamsState()
{
    const bool pixels = (sizeUnitFromValue( _sizeUnitState->getValue() ) == eSizeUnitPixels);
    _fontSize->setEnabled(pixels);
    _fontSizeRelative->setEnabled(!pixels);

    const bool autoSize = auto_->getValue();
    const bool canvas = !autoSize;
    const bool inCanvas = canvas && !_move->getValue(); // placed in the canvas, not at the Center
    // What an animated param controls stays enabled: it may be used at another time. So more than
    // one of circle, arc and straight (the text is drawn so at some time) can be true.
    const bool circleAnimated = getNumKeys(_circleRadius) > 0;
    const bool circle = canvas && ( circleAnimated || (_circleRadius->getValue() > 0.) );
    const bool noCircle = !circle || circleAnimated;
    const bool arcAnimated = getNumKeys(_arcAngle) > 0;
    const bool arc = canvas && noCircle && ( arcAnimated || (_arcAngle->getValue() > 0.) );
    const bool straight = noCircle && (!arc || arcAnimated);
    const bool strokeAnimated = getNumKeys(strokeWidth_) > 0;
    const bool stroke = straight && ( strokeAnimated || (strokeWidth_->getValue() > 0.) );
    const bool dash = stroke && ( (getNumKeys(strokeDash_) > 0) || (strokeDash_->getValue() > 0) );

    _canvas->setEnabled(canvas);
    _rotate->setEnabled(canvas);
    _scale->setEnabled(canvas);
    _scaleUniform->setEnabled(canvas);
    _skewX->setEnabled(canvas);
    _skewY->setEnabled(canvas);
    _skewOrder->setEnabled(canvas);
    _position->setEnabled(canvas);
    _resetCenter->setEnabled(canvas);
    _interactive->setEnabled(canvas);
    if (_showInteract) {
        _showInteract->setEnabled(canvas);
    }
    _positionRelative->setEnabled(canvas);
    _centerInteract->setEnabled(canvas && !inCanvas && straight);

    _wrap->setEnabled(inCanvas);
    _justify->setEnabled(inCanvas && (_wrap->getValue() != kParamWrapDefault));
    // also with Auto size: Pango aligns the lines with each other
    _align->setEnabled(!_move->getValue() && (circle || straight));
    _valign->setEnabled(inCanvas);
    _scrollX->setEnabled(inCanvas && straight);
    _scrollY->setEnabled(inCanvas && straight);

    _circleRadius->setEnabled(canvas);
    _circleWords->setEnabled(circle);
    _arcAngle->setEnabled(canvas && noCircle);
    _arcRadius->setEnabled(arc);

    strokeWidth_->setEnabled(straight);
    strokeColor_->setEnabled(stroke);
    strokeDash_->setEnabled(stroke);
    strokeDashPattern_->setEnabled(dash);

    _letterSpace->setEnabled( !_markup->getValue() );
    // not for the text drawn as outlines
    subpixel_->setEnabled( (fontAA_->getValue() == kParamFontAASubpixel) && straight && (!stroke || strokeAnimated) );

    // the Text File replaces the Text (which the subtitles set) if it can be read and isn't empty
    const bool text = RichText::readTextFile( _txt->getValue() ).empty();
    _text->setEnabled(text);
    _srt->setEnabled(text);
    _fps->setEnabled(text); // also before a Subtitle File is set: it is used when the file is loaded
}

// try to parse subtitle
void TextFXPlugin::loadSRT()
{
    std::string filename;
    double fps = 0.0;
    _srt->getValue(filename);
    _fps->getValue(fps);
    if (fps <= 0. || fps > 1e6) {
        // no frame for a subtitle (start*fps could be inf*0 = NaN), or an infinite FPS
        return;
    }
    if (!OFX::exists_utf8(filename.c_str())) { return; } // UTF-8, unlike stat() on Windows (#352)
    std::vector<RichText::RichTextSubtitle> subtitles = RichText::parseSRT(filename);
    if (subtitles.size()==0) { return; }

    // remove existing keys
    _text->deleteAllKeys();

    // v7: a cue at t seconds starts on the frame that covers t, frame 1 covering [0, 1/fps), as
    // AudioCurve's frames and Natron's default first frame. v6 keys it one frame earlier
    // (frame 0 for t = 0), and keeps that for old projects.
    const double firstFrame = _v7 ? 1. : 0.;
    for (size_t i = 0; i < subtitles.size(); ++i) { // add each subtitle at given time
        // skip the subtitles whose frames don't fit in an int (converting them is undefined)
        const double startTime = subtitles.at(i).start * fps + firstFrame;
        const double endTime = subtitles.at(i).end * fps + firstFrame;
        if (startTime < INT_MIN || startTime > INT_MAX || endTime < INT_MIN || endTime > INT_MAX) {
            continue;
        }
        int startFrame = startTime;
        int endFrame = endTime;
        std::string textFrame = subtitles.at(i).str;
        _text->setValueAtTime(startFrame, textFrame); // start frame
        _text->setValueAtTime(endFrame, ""); // end frame
    }
}

void TextFXPlugin::setFontDesc(int stretch, int weight, PangoFontDescription* desc)
{
    switch(stretch) {
    case 0:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_ULTRA_CONDENSED);
        break;
    case 1:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_EXTRA_CONDENSED);
        break;
    case 2:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_CONDENSED);
        break;
    case 3:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_SEMI_CONDENSED);
        break;
    case 4:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_NORMAL);
        break;
    case 5:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_SEMI_EXPANDED);
        break;
    case 6:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_EXPANDED);
        break;
    case 7:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_EXTRA_EXPANDED);
        break;
    case 8:
        pango_font_description_set_stretch(desc, PANGO_STRETCH_ULTRA_EXPANDED);
        break;
    }

    switch(weight) {
    case 0:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_THIN);
        break;
    case 1:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_ULTRALIGHT);
        break;
    case 2:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_LIGHT);
        break;
    case 3:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_SEMILIGHT);
        break;
    case 4:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_BOOK);
        break;
    case 5:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_NORMAL);
        break;
    case 6:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_MEDIUM);
        break;
    case 7:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_SEMIBOLD);
        break;
    case 8:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
        break;
    case 9:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_ULTRABOLD);
        break;
    case 10:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_HEAVY);
        break;
    case 11:
        pango_font_description_set_weight(desc, PANGO_WEIGHT_ULTRAHEAVY);
        break;
    }
}

std::string
TextFXPlugin::getFontFamily(double time, bool* knownOption) const
{
    std::string font = _font->getValueAtTime(time);
    *knownOption = true;
    if ( font.empty() ) { // always prefer font, use fontName if empty (the menu is read only then)
        const int fontCount = _fontName->getNOptions();
        const int fontID = _fontName->getValueAtTime(time);
        *knownOption = (fontID >= 0 && fontID < fontCount) || (fontCount == 0);
        if ( (fontID >= 0) && (fontID < fontCount) ) {
            _fontName->getOption(fontID, font);
        }
    }
    // cascade menu (the Font family string or the menu option)
    if (gHostIsNatron) {
        stripCascadePrefix(font);
    }
    // no fonts?
    if ( font.empty() ) {
        font = kParamFontNameDefault;
    }
    return font;
}

// The family of the font that fontconfig matches for the family (as Pango asks it), with fcConfig (or
// fontconfig's current config, if it is NULL), or "" if it matches none
static std::string
matchedFamily(FcConfig* fcConfig, const char* family)
{
    std::string matched;
    FcPattern* pattern = FcPatternCreate();
    if ( pattern && FcPatternAddString( pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>(family) ) &&
         FcConfigSubstitute(fcConfig, pattern, FcMatchPattern) ) {
        FcDefaultSubstitute(pattern);
        FcResult result = FcResultNoMatch;
        FcPattern* font = FcFontMatch(fcConfig, pattern, &result);
        FcChar8* name = NULL;
        if ( font && (FcPatternGetString(font, FC_FAMILY, 0, &name) == FcResultMatch) && name ) {
            matched = reinterpret_cast<const char*>(name);
        }
        if (font) {
            FcPatternDestroy(font);
        }
    }
    if (pattern) {
        FcPatternDestroy(pattern);
    }
    return matched;
}

// Whether the family renders with a font of its own: fcConfig (or fontconfig's current config, if it
// is NULL) has a font of the family, which fontconfig compares regardless of case; or fontconfig's
// alias rules map it to an installed font (e.g. Helvetica to Nimbus Sans, Liberation Sans to Arial);
// or it is a generic family (CSS's, which fontconfig maps to an installed font), or the default font.
// A missing family that matches fontconfig's last resort (the match of a name that no rule names), or
// the default of a generic class (fontconfig classes a missing Garamond as serif, and gives it the
// serif default), is not installed: that is a substitute, not an alias. The cost: a real alias whose
// target is also its class's default (e.g. Bitstream Vera Sans to DejaVu Sans on Linux) is rejected too.
static bool
fontFamilyIsInstalled(FcConfig* fcConfig, const std::string& family)
{
    for (const char* generic : { "sans-serif", "serif", "monospace", "cursive", "fantasy", "system-ui", "sans", "mono",
                                kParamFontNameDefault }) {
        if ( FcStrCmpIgnoreCase( reinterpret_cast<const FcChar8*>( family.c_str() ), reinterpret_cast<const FcChar8*>(generic) ) == 0 ) {
            return true;
        }
    }
    FcPattern* pattern = FcPatternCreate();
    FcObjectSet* os = FcObjectSetBuild(FC_FAMILY, static_cast<char*>(nullptr));
    FcFontSet* fs = NULL;
    if ( pattern && os && FcPatternAddString( pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>( family.c_str() ) ) ) {
        fs = FcFontList(fcConfig, pattern, os);
    }
    const bool listed = fs && (fs->nfont > 0);
    if (fs) {
        FcFontSetDestroy(fs);
    }
    if (os) {
        FcObjectSetDestroy(os);
    }
    if (pattern) {
        FcPatternDestroy(pattern);
    }
    if (listed) {
        return true;
    }
    // an alias: the match is neither the last resort nor the default of a generic class
    const std::string matched = matchedFamily( fcConfig, family.c_str() );
    if ( matched.empty() ) {
        return false;
    }
    for (const char* substitute : { "openfx-arena: no such family", "sans-serif", "serif", "monospace", "cursive", "fantasy" }) {
        const std::string fallback = matchedFamily(fcConfig, substitute);
        if ( FcStrCmpIgnoreCase( reinterpret_cast<const FcChar8*>( matched.c_str() ), reinterpret_cast<const FcChar8*>( fallback.c_str() ) ) == 0 ) {
            return false;
        }
    }
    return true;
}

void
TextFXPlugin::checkRenderParams(double time, FcConfig* fcConfig)
{
    // (v6 has no Size unit, and ignores the Skew order)
    const std::pair<OFX::ChoiceParam*, const char*> choices[] = {
        { _sizeUnit, "Unknown size unit" }, { _wrap, "Unknown wrap" }, { _align, "Unknown horizontal align" },
        { _valign, "Unknown vertical align" }, { _style, "Unknown style" }, { stretch_, "Unknown stretch" },
        { weight_, "Unknown weight" }, { fontAA_, "Unknown antialiasing" }, { subpixel_, "Unknown subpixel order" },
        { _hintStyle, "Unknown hint style" }, { _hintMetrics, "Unknown hint metrics" },
        { _v7 ? _skewOrder : NULL, "Unknown skew order" }
    };
    for (const auto& choice : choices) {
        if (choice.first) {
            const int value = choice.first->getValueAtTime(time);
            ofxsRenderFailsUnless(*this, (value >= 0) && ( value < choice.first->getNOptions() ), choice.second);
        }
    }
    if (_v7) {
        // the state that the render uses (getSizeUnit())
        ofxsRenderFailsUnless(*this, ofxsChoiceToEnum(_sizeUnitState->getValueAtTime(time), eSizeUnitFrameHeight).has_value(),
                              "Unknown size unit");
    }
    bool knownOption;
    const std::string family = getFontFamily(time, &knownOption);
    ofxsRenderFailsUnless(*this, knownOption, "Unknown font family option");
    ofxsRenderFailsUnless(*this, fontFamilyIsInstalled(fcConfig, family), ("Font family '" + family + "' is not installed").c_str());
}

PangoFontDescriptionPtr
TextFXPlugin::fontDescriptionV7(const std::string& family, int style, int weight, int stretch, const std::string& variations, double size)
{
    // the family as it is: pango_font_description_from_string() would take its last words that
    // are style words (e.g. "Black" in "Arial Black") as the style
    PangoFontDescriptionPtr desc( pango_font_description_new() );
    pango_font_description_set_family( desc.get(), family.c_str() );
    if (style == 1) {
        // Style Bold applies when Weight is at its default (Normal); another Weight wins.
        // (v6's "bold" in its font string is always replaced by the Weight in setFontDesc().)
        if (weight == kParamWeightDefault) {
            weight = kParamWeightBold;
        }
    } else if (style == 2) {
        pango_font_description_set_style(desc.get(), PANGO_STYLE_ITALIC);
    }
    pango_font_description_set_size( desc.get(), static_cast<int>(size * PANGO_SCALE) );
    setFontDesc(stretch, weight, desc.get());
    if ( !variations.empty() ) {
        // the axes of a variable font (Pango >= 1.42), over the Weight and Stretch on the axes it sets
        pango_font_description_set_variations( desc.get(), variations.c_str() );
    }
    return desc;
}

// The variation axes of the font that fontmap loads for desc, one per line: "tag (name) min–max,
// default value", the name being the font's English one (none if the font names none), and
// " (hidden)" for a hidden axis; "none" if the font isn't variable, "" if no font loads.
static std::string
fontAxesText(PangoFontMap* fontmap, const PangoFontDescription* desc)
{
    const std::unique_ptr<PangoContext, GObjectDeleter> context( pango_font_map_create_context(fontmap) );
    const std::unique_ptr<PangoFont, GObjectDeleter> font( context ? pango_font_map_load_font( fontmap, context.get(), desc ) : nullptr );
    hb_font_t* const hbFont = font ? pango_font_get_hb_font( font.get() ) : nullptr; // (pango >= 1.44) owned by font
    if (!hbFont) {
        return std::string();
    }
    hb_face_t* const face = hb_font_get_face(hbFont);
    unsigned int count = hb_ot_var_get_axis_count(face);
    if (count == 0) {
        return "none";
    }
    std::vector<hb_ot_var_axis_info_t> axes(count);
    hb_ot_var_get_axis_infos(face, 0, &count, axes.data()); // (HarfBuzz >= 2.2)
    std::ostringstream text;
    text.imbue( std::locale::classic() ); // "0.5", whatever the host's locale
    for (unsigned int i = 0; i < count; ++i) {
        const hb_ot_var_axis_info_t& axis = axes[i];
        char tag[5] = {};
        hb_tag_to_string(axis.tag, tag);
        if (i > 0) {
            text << '\n';
        }
        text << tag;
        // HB_LANGUAGE_INVALID: English
        const unsigned int length = hb_ot_name_get_utf8(face, axis.name_id, HB_LANGUAGE_INVALID, nullptr, nullptr);
        if (length > 0) {
            std::vector<char> name(length + 1);
            unsigned int size = length + 1;
            hb_ot_name_get_utf8( face, axis.name_id, HB_LANGUAGE_INVALID, &size, name.data() );
            text << " (" << name.data() << ")";
        }
        text << ' ' << axis.min_value << "\xE2\x80\x93" << axis.max_value << ", default " << axis.default_value; // en dash
        if (axis.flags & HB_OT_VAR_AXIS_FLAG_HIDDEN) {
            text << " (hidden)";
        }
    }
    return text.str();
}

void
TextFXPlugin::updateFontAxes(double time)
{
    if (!_fontAxes) { // v6
        return;
    }
    bool knownOption = false;
    const std::string family = getFontFamily(time, &knownOption);
    std::string variations;
    _fontVariations->getValueAtTime(time, variations);
    // at the default size: the size changes the face only in a family that has a face per range of
    // sizes
    const PangoFontDescriptionPtr desc = fontDescriptionV7( family, _style->getValueAtTime(time), weight_->getValueAtTime(time),
                                                            stretch_->getValueAtTime(time), variations, kParamFontSizeDefault );
    std::string axes;
    {
        // the fontmap that the render uses (pango's default one if pango has no FreeType support)
        const FontmapLease fontmap(*this);
        // not the substitute's axes, for a family that the render refuses (checkRenderParams())
        if ( knownOption && fontFamilyIsInstalled( fontmap.fcConfig(), family ) ) {
            axes = fontAxesText( fontmap.get() ? fontmap.get() : pango_cairo_font_map_get_default(), desc.get() );
        }
    }
    axes = kParamFontAxesPrefix + ( axes.empty() ? std::string("font not installed") : axes );
    if ( axes != _fontAxes->getValue() ) {
        _fontAxes->setValue(axes);
    }
}

std::unique_ptr<PangoLayout, PangoLayoutDeleter>
TextFXPlugin::makeLayout(cairo_t* cr, PangoFontMap* fontmap, double time, bool autoSize, const OfxPointD& renderScale, LayoutUseEnum use, bool* markup)
{
    int fontSize, style, stretch, weight, fontAA, subpixel, hintStyle, hintMetrics, letterSpace;
    std::string text, font, txt;

    _text->getValueAtTime(time, text);
    _fontSize->getValueAtTime(time, fontSize);
    bool knownOption; // (checked in render)
    font = getFontFamily(time, &knownOption);
    _markup->getValueAtTime(time, *markup);
    _style->getValueAtTime(time, style);
    stretch_->getValueAtTime(time, stretch);
    weight_->getValueAtTime(time, weight);
    fontAA_->getValueAtTime(time, fontAA);
    subpixel_->getValueAtTime(time, subpixel);
    _hintStyle->getValueAtTime(time, hintStyle);
    _hintMetrics->getValueAtTime(time, hintMetrics);
    _letterSpace->getValueAtTime(time, letterSpace);
    double lineSpace = 0.;
    if (_lineSpace) { // v7
        _lineSpace->getValueAtTime(time, lineSpace);
    }
    std::string fontVariations;
    if (_fontVariations) { // v7
        _fontVariations->getValueAtTime(time, fontVariations);
    }
    _txt->getValueAtTime(time, txt);

    if (!txt.empty()) {
        std::string txt_tmp = RichText::readTextFile(txt); // a UTF-8 path (#352)
        if (!txt_tmp.empty()) {
            text = txt_tmp;
        }
    }

    double size; // in points, an integer
    if (getSizeUnit(time) == eSizeUnitPixels) {
        // unchanged, for compatibility
        size = std::floor(fontSize * renderScale.x + 0.5);
    } else {
        // Pango treats a size of 0 as unset
        size = (std::max)(1., std::floor(getFontSize(time, autoSize) * renderScale.x + 0.5));
    }

    // the layout's context takes the transform and the font options of cr now
    std::unique_ptr<PangoLayout, PangoLayoutDeleter> layoutOwner( RichText::createLayout(cr, fontmap) );
    PangoLayout* const layout = layoutOwner.get();

    if (use != eLayoutV6RoD) {
        const std::unique_ptr<cairo_font_options_t, CairoFontOptionsDeleter> optionsOwner( cairo_font_options_create() );
        cairo_font_options_t* const options = optionsOwner.get();

        switch(hintStyle) {
        case 0:
            cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_DEFAULT);
            break;
        case 1:
            cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
            break;
        case 2:
            cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_SLIGHT);
            break;
        case 3:
            cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_MEDIUM);
            break;
        case 4:
            cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_FULL);
            break;
        }

        switch(hintMetrics) {
        case 0:
            cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_DEFAULT);
            break;
        case 1:
            cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
            break;
        case 2:
            cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_ON);
            break;
        }

        switch(fontAA) {
        case 0:
            cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_DEFAULT);
            break;
        case 1:
            cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_NONE);
            break;
        case 2:
            cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
            break;
        case 3:
            cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_SUBPIXEL);
            break;
        }

        switch(subpixel) {
        case 0:
            cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_DEFAULT);
            break;
        case 1:
            cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_RGB);
            break;
        case 2:
            cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_BGR);
            break;
        case 3:
            cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_VRGB);
            break;
        case 4:
            cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_VBGR);
            break;
        }

        pango_cairo_context_set_font_options(pango_layout_get_context(layout), options); // copies options
    }

    const bool markupChecked = *markup;
    if (*markup) {
        if ( pango_parse_markup(text.c_str(), -1, 0, NULL, NULL, NULL, NULL) ) {
            pango_layout_set_markup(layout, text.c_str(), -1);
        } else {
            *markup = false; // fallback to plain text
        }
    }
    if (!*markup) {
        pango_layout_set_text(layout, text.c_str(), -1);
    }

    PangoFontDescriptionPtr desc;
    if (use == eLayoutV7) {
        desc = fontDescriptionV7(font, style, weight, stretch, fontVariations, size);
    } else {
        // v6: "family style size"
        std::ostringstream pangoFont;
        pangoFont << font;
        switch(style) {
        case 0:
            pangoFont << " " << "normal";
            break;
        case 1:
            pangoFont << " " << "bold";
            break;
        case 2:
            pangoFont << " " << "italic";
            break;
        }
        pangoFont << " " << size;
        desc.reset( pango_font_description_from_string( pangoFont.str().c_str() ) );
        setFontDesc(stretch, weight, desc.get());
    }
    pango_layout_set_font_description( layout, desc.get() ); // copies desc

    // pango_layout_set_spacing() adds space between lines, in Pango units.
    // (pango_layout_set_line_spacing() takes a line-height factor instead.)
    if (lineSpace != 0.) {
        pango_layout_set_spacing(layout, (int)std::floor((lineSpace*PANGO_SCALE) * renderScale.y + 0.5));
    }

    if ( (use != eLayoutV6Render) && !*markup ) {
        const std::unique_ptr<PangoAttrList, PangoAttrListDeleter> alist( pango_attr_list_new() );
        // v7: none with Markup checked, even if the markup is invalid and drawn as plain text
        if ( (letterSpace != 0) && !(_v7 && markupChecked) ) {
            pango_attr_list_insert(alist.get(), pango_attr_letter_spacing_new(std::floor((letterSpace*PANGO_SCALE) * renderScale.x + 0.5)));
        }
        pango_layout_set_attributes( layout, alist.get() ); // takes its own reference
    }

    return layoutOwner;
}

/* Override the render */
void TextFXPlugin::render(const OFX::RenderArguments &args)
{
    // renderscale
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    // dstclip
    if (!_dstClip) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }
    assert(_dstClip);

    // get dstclip
    OFX::auto_ptr<OFX::Image> dstImg(_dstClip->fetchImage(args.time));
    if (!dstImg.get()) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    // renderscale
    checkBadRenderScaleOrField(dstImg, args);

    // get bitdepth
    OFX::BitDepthEnum dstBitDepth = dstImg->getPixelDepth();
    if (dstBitDepth != OFX::eBitDepthFloat) {
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
        return;
    }

    // get channels
    OFX::PixelComponentEnum dstComponents  = dstImg->getPixelComponents();
    if (dstComponents != OFX::ePixelComponentRGBA) {
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
        return;
    }

    // are we in the image bounds
    OfxRectI dstBounds = dstImg->getBounds();
    OfxRectI dstRod = dstImg->getRegionOfDefinition();
    if(args.renderWindow.x1 < dstBounds.x1 || args.renderWindow.x1 >= dstBounds.x2 || args.renderWindow.y1 < dstBounds.y1 || args.renderWindow.y1 >= dstBounds.y2 ||
       args.renderWindow.x2 <= dstBounds.x1 || args.renderWindow.x2 > dstBounds.x2 || args.renderWindow.y2 <= dstBounds.y1 || args.renderWindow.y2 > dstBounds.y2) {
        OFX::throwSuiteStatusException(kOfxStatErrValue);
        return;
    }

    // Get params
    double x, y, r, g, b, a, s_r, s_g, s_b, s_a, strokeWidth, strokeDashX, strokeDashY, strokeDashZ, circleRadius, arcRadius, arcAngle, rotate, scaleX, scaleY, skewX, skewY, scrollX, scrollY, bg_r, bg_g, bg_b, bg_a;
    int cwidth, cheight, wrap, align, valign, strokeDash, circleWords, letterSpace;
    bool justify = false;
    bool markup = false;
    bool autoSize = false;
    bool move = false;
    bool scaleUniform = false;
    bool centerInteract = false;

    _textColor->getValueAtTime(args.time, r, g, b, a);
    _bgColor->getValueAtTime(args.time, bg_r, bg_g, bg_b, bg_a);
    _justify->getValueAtTime(args.time, justify);
    _wrap->getValueAtTime(args.time, wrap);
    _align->getValueAtTime(args.time, align);
    _valign->getValueAtTime(args.time, valign);
    auto_->getValueAtTime(args.time, autoSize);
    strokeColor_->getValueAtTime(args.time, s_r, s_g, s_b, s_a);
    strokeWidth_->getValueAtTime(args.time, strokeWidth);
    strokeDash_->getValueAtTime(args.time, strokeDash);
    strokeDashPattern_->getValueAtTime(args.time, strokeDashX, strokeDashY, strokeDashZ);
    _circleRadius->getValueAtTime(args.time, circleRadius);
    _circleWords->getValueAtTime(args.time, circleWords);
    _letterSpace->getValueAtTime(args.time, letterSpace);
    _canvas->getValueAtTime(args.time, cwidth, cheight);
    _arcRadius->getValueAtTime(args.time, arcRadius);
    _arcAngle->getValueAtTime(args.time, arcAngle);
    _rotate->getValueAtTime(args.time, rotate);
    _scale->getValueAtTime(args.time, scaleX, scaleY);
    _position->getValueAtTime(args.time, x, y);
    _move->getValueAtTime(args.time, move);
    _skewX->getValueAtTime(args.time, skewX);
    _skewY->getValueAtTime(args.time, skewY);
    _scaleUniform->getValueAtTime(args.time, scaleUniform);
    _centerInteract->getValueAtTime(args.time, centerInteract);
    _scrollX->getValueAtTime(args.time, scrollX);
    _scrollY->getValueAtTime(args.time, scrollY);
    if (_v7 && autoSize) {
        // the canvas is fitted to the straight text: no circle and no arc (v6 draws nothing with a
        // circle, and the arc in that canvas)
        circleRadius = 0.;
        arcAngle = 0.;
    }

    double xtext, ytext; // the Center in pixels from the RoD origin, at the render scale
    if (_v7) {
        // v7: the Center is in canonical coordinates, like the overlay. Map it to pixels as in
        // ofxCoordSystem.rst, "X' = (X * SX)/PAR, Y' = Y * SY * FS" (no fields here: FS = 1),
        // from the origin of the RoD, which is in pixel coordinates.
        OfxPointD c = {x, y};
        if ( isPositionRelative(args.time) ) {
            c = convertPosition( c, getRelativeFrame(args.time, autoSize), false );
        }
        const double par = getPAR();
        xtext = c.x / par * args.renderScale.x - dstRod.x1;
        ytext = c.y * args.renderScale.y - dstRod.y1;
    } else {
        // v6, unchanged: the code below takes the position in pixels at scale 1, from the
        // bottom-left corner of the RoD, without the PAR (issue #70).
        ytext = y*args.renderScale.y;
        xtext = x*args.renderScale.x;
    }
    // The cairo surface covers dstRod, whatever the bounds of dstImg (which may be only the
    // render window, see the write below), so flip y within dstRod, not within dstBounds.
    // When dstBounds == dstRod this is the same value as before.
    // In the flipped context below, y = height is the bottom edge of the RoD: v7 maps the Center
    // there exactly, v6 put it one pixel too high.
    ytext = (dstRod.y2 - dstRod.y1 - (_v7 ? 0 : 1)) - ytext;

    int width = dstRod.x2-dstRod.x1;
    int height = dstRod.y2-dstRod.y1;
    // v7 draws in canonical units horizontally (times the render scale): the context below is
    // scaled by 1/PAR in x, so that the glyphs, the rotation, skew and scale, the circle, the
    // arc and the stroke look right on a canonical (PAR-corrected) viewer, as the overlay
    // does. v6 drew everything in pixels (xScale = 1).
    const double xScale = _v7 ? getPAR() : 1.;
    const double drawWidth = width * xScale; // the width of the RoD in drawing units
    xtext *= xScale;

    cairo_status_t status;

    // the config and a fontmap, released also when the check fails the render
    const FontmapLease fontmap(*this);
    checkRenderParams(args.time, fontmap.fcConfig());

    // the owners release the handles, also when this throws; the raw pointers don't own them
    const std::unique_ptr<cairo_surface_t, CairoSurfaceDeleter> surfaceOwner( cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height) );
    cairo_surface_t* const surface = surfaceOwner.get();
    const std::unique_ptr<cairo_t, CairoDeleter> crOwner( cairo_create(surface) );
    cairo_t* const cr = crOwner.get();

    // v7: the layout that getRegionOfDefinition() measures
    const std::unique_ptr<PangoLayout, PangoLayoutDeleter> layoutOwner = makeLayout(cr, fontmap.get(), args.time, autoSize, args.renderScale, _v7 ? eLayoutV7 : eLayoutV6Render, &markup);
    PangoLayout* const layout = layoutOwner.get();
    if (xScale != 1.) {
        // After the layout is created: its context keeps the identity transform, so that it is
        // measured as in getRegionOfDefinition(), and v7 never updates it to the transforms
        // below. With hinted metrics, Pango rounds the advances in device space under a
        // non-uniform transform, which spaced the glyphs out (twice as much at PAR 2), or
        // made them overlap with a non-uniform scale or a skew (v6 does that at any PAR).
        cairo_scale(cr, 1. / xScale, 1.);
    }

    // flip
    cairo_scale(cr, 1.0f, -1.0f);
    cairo_translate(cr, 0.0f, -height);

    cairo_rectangle(cr, 0, 0, drawWidth, height);
    cairo_set_source_rgba(cr, bg_r, bg_g, bg_b, bg_a);
    cairo_fill(cr);

    if ( _v7 && (fontAA_->getValueAtTime(args.time) == kParamFontAANone) ) {
        // for the text drawn as outlines (stroke, circle, arc), which doesn't use the font options of
        // the layout; cairo's default is gray
        cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    }

    // A zero scale flattens the text to a line or a point, which covers no pixel: draw nothing
    // over the background. cairo can't use the singular matrix (its context then fails: the
    // render failed), so the scale below is skipped, and an empty clip hides the drawing.
    const bool zeroScale = !autoSize && (scaleX * (scaleUniform ? scaleX : scaleY) == 0.);
    if (zeroScale) {
        cairo_rectangle(cr, 0, 0, 0, 0);
        cairo_clip(cr);
    }

    if (!autoSize && !move) {
        switch(wrap) {
        case 1:
            pango_layout_set_width(layout, (int)(drawWidth * PANGO_SCALE));
            pango_layout_set_wrap(layout, PANGO_WRAP_WORD);
            break;
        case 2:
            pango_layout_set_width(layout, (int)(drawWidth * PANGO_SCALE));
            pango_layout_set_wrap(layout, PANGO_WRAP_CHAR);
            break;
        case 3:
            pango_layout_set_width(layout, (int)(drawWidth * PANGO_SCALE));
            pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
            break;
        default:
            pango_layout_set_width(layout, -1);
            break;
        }
    }

    if (_v7) {
        // v7: the same transform as the overlay draws (TransformInteractHelper and
        // ofxsMatTransformCanonical() in SupportExt), about the Center whether or not Transform
        // is checked, since that is where the handle is ("Rotation angle in degrees around the
        // Center", "Center of rotation and scale"): in canonical coordinates (y up),
        // p' = C + R(rotate) * Skew(skewX, skewY, skewOrder) * Scale(scale) * (p - C),
        // with R counterclockwise. v6 applied rotate first, then skew, then scale, ignored the
        // skew order, and rotated about the center of the RoD if Transform was unchecked.
        // This is done before the alignment, the scroll and the moves below, so that they are
        // transformed too: the whole layout is transformed about the Center (v6 did these
        // before the transform, which moved its pivot by the vertical alignment).
        if ( !autoSize && !zeroScale && ( (scaleX != 1.) || (scaleY != 1.) || (skewX != 0.) || (skewY != 0.) || (rotate != 0.) ) ) {
            const double sx = scaleX;
            const double sy = scaleUniform ? scaleX : scaleY;
            const bool skewOrderYX = (_skewOrder->getValueAtTime(args.time) != 0);
            // skew matrix, as ofxsMatSkewXY()
            const double k11 = skewOrderYX ? 1. : (1. + skewX * skewY);
            const double k12 = skewX;
            const double k21 = skewY;
            const double k22 = skewOrderYX ? (1. + skewX * skewY) : 1.;
            const double rads = rotate * (OFXS_PI / 180.0);
            const double c = std::cos(rads);
            const double sn = std::sin(rads);
            // A = R * K * S, in y-up coordinates
            const double a11 = (c * k11 - sn * k21) * sx;
            const double a12 = (c * k12 - sn * k22) * sy;
            const double a21 = (sn * k11 + c * k21) * sx;
            const double a22 = (sn * k12 + c * k22) * sy;
            // The drawing units are canonical (times the render scale) with y down: conjugate
            // A by the flip diag(1, -1). cairo_matrix_t is {xx, yx, xy, yy, x0, y0}.
            cairo_matrix_t m = {
                a11, -a21,
                -a12, a22,
                0., 0.
            };
            // A huge Scale (about 1e154 and more) or skew overflows the matrix or its determinant
            // to infinity, which cairo refuses ("invalid matrix": the render failed, #404). The
            // text then covers the image or misses it, which can't be told apart: draw nothing,
            // as for a zero scale.
            if ( std::isfinite(a11) && std::isfinite(a12) && std::isfinite(a21) && std::isfinite(a22) &&
                 std::isfinite(a11 * a22 - a12 * a21) ) {
                cairo_translate(cr, xtext, ytext);
                cairo_transform(cr, &m);
                cairo_translate(cr, -xtext, -ytext);
            } else {
                cairo_rectangle(cr, 0, 0, 0, 0);
                cairo_clip(cr);
            }
        }
    }

    if (!move) {
        switch(align) {
        case 0:
            pango_layout_set_alignment(layout, PANGO_ALIGN_LEFT);
            break;
        case 1:
            pango_layout_set_alignment(layout, PANGO_ALIGN_RIGHT);
            break;
        case 2:
            pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
            break;
        }

        // v7, Auto size: the RoD is fitted to the text and its stroke margin, there is nothing
        // to align
        if ( (valign != 0) && !(_v7 && autoSize) ) {
            int text_width, text_height;
            pango_layout_get_pixel_size(layout, &text_width, &text_height);
            switch (valign) {
            case 1:
                cairo_translate(cr, 0, (height-text_height)/2);
                break;
            case 2:
                cairo_translate(cr, 0, height-text_height);
                break;
            }
        }

        if (justify) {
            pango_layout_set_justify(layout, true);
        }
    }

    if (!_v7) {
        // v6: the letter spacing is set after the vertical alignment measured the layout
        const std::unique_ptr<PangoAttrList, PangoAttrListDeleter> alistOwner( pango_attr_list_new() );
        PangoAttrList* const alist = alistOwner.get();
        if (letterSpace != 0) {
            pango_attr_list_insert(alist,pango_attr_letter_spacing_new(std::floor((letterSpace*PANGO_SCALE) * args.renderScale.x + 0.5)));
        }

        if (!markup) {
            pango_layout_set_attributes(layout,alist);
        }
    }

    // v6 scaled the vertical scroll by the horizontal render scale
    const double scrollYScale = _v7 ? args.renderScale.y : args.renderScale.x;
    if (!move && !autoSize && (scrollX!=0||scrollY!=0) && arcAngle==0 && circleRadius==0) {
        cairo_move_to(cr, std::floor(scrollX * args.renderScale.x), std::floor(scrollY * scrollYScale));
    }

    // Move to where the layout is drawn from: the Center, or the Center minus half the layout
    // size if centerInteract. v6 truncated that point to integers.
    auto moveToLayoutOrigin = [&]() {
        double moveX = xtext;
        double moveY = ytext;
        if (centerInteract) {
            int text_width, text_height;
            pango_layout_get_pixel_size(layout, &text_width, &text_height);
            if (_v7) {
                moveX -= text_width / 2.;
                moveY -= text_height / 2.;
            } else {
                moveX -= text_width / 2;
                moveY -= text_height / 2;
            }
        }
        if (!_v7) {
            moveX = (int)moveX;
            moveY = (int)moveY;
        }
        cairo_move_to(cr, moveX, moveY);
    };

    if (!autoSize && !markup && circleRadius==0 && arcAngle==0 && strokeWidth==0 && move) {
        moveToLayoutOrigin();
    }

    // v7, Auto size: where getRegionOfDefinition() puts the layout: its ink and logical rectangles
    // inside the stroke margin (in canonical units, scaled here on each axis)
    const double autoSizeMargin = (strokeWidth > 0) ? std::floor(strokeWidth + 0.5) : 0.;
    double autoSizeX = 0., autoSizeY = 0.;
    if (_v7 && autoSize) {
        PangoRectangle ink, logical;
        pango_layout_get_pixel_extents(layout, &ink, &logical);
        autoSizeX = autoSizeMargin * args.renderScale.x - (std::min)(ink.x, logical.x);
        autoSizeY = autoSizeMargin * args.renderScale.y - (std::min)(ink.y, logical.y);
    }

    if (!_v7) {
        // v6, unchanged
        if (scaleX!=1.0||scaleY!=1.0) {
            if (!autoSize && !zeroScale) {
                cairo_translate(cr, xtext, ytext);
                if (scaleUniform) {
                    cairo_scale(cr, scaleX, scaleX);
                } else {
                    cairo_scale(cr, scaleX, scaleY);
                }
                cairo_translate(cr, -xtext, -ytext);
            }
        }

        if (skewX != 0.0 && !autoSize) {
            cairo_matrix_t matrixSkewX = {
                1.0, 0.0,
                -skewX, 1.0,
                0.0, 0.0
            };
            cairo_translate(cr, xtext, ytext);
            cairo_transform(cr, &matrixSkewX);
            cairo_translate(cr, -xtext, -ytext);
        }

        if (skewY !=0.0 && !autoSize) {
            cairo_matrix_t matrixSkewY = {
                1.0, -skewY,
                0.0, 1.0,
                0.0, 0.0
            };
            cairo_translate(cr, xtext, ytext);
            cairo_transform(cr, &matrixSkewY);
            cairo_translate(cr, -xtext, -ytext);
        }

        if (rotate !=0 && !autoSize) {
            double rotateX = drawWidth/2.0;
            double rotateY = height/2.0;
            if (move) {
                rotateX = xtext;
                rotateY = ytext;
            }
            cairo_translate(cr, rotateX, rotateY);
            cairo_rotate(cr, -rotate * (OFXS_PI / 180.0));
            cairo_translate(cr, -rotateX, -rotateY);
        }

    }

    // v7: cairo's FreeType backend loads the glyphs at their size on the surface, which FreeType
    // refuses from about 49152 pixels per em on either axis (measured; cairo then fails the context
    // with CAIRO_STATUS_FREETYPE_ERROR, and the render failed from a Scale of 768 at the default
    // size, #404). Where a font of the layout would be larger than kMaxFontScale pixels per em on
    // the surface, measured as cairo-ft does, the outlines are built under the CTM scaled down on
    // each device axis that is too large, about the centre of the surface, in the same user
    // space, and added to the path under the full CTM. Every render below that
    // size is unchanged. kMaxFontScale is two thirds of FreeType's limit: a margin for the fonts
    // and FreeType versions that were not measured. On that route the text is filled with the
    // Color (see below), and the glyphs are hinted at the reduced size, still 16384 pixels per em
    // or more on a reduced axis. The font sizes are measured rather than the line heights, which
    // a markup can make smaller than the font (line_height).
    double pathScaleX = 1., pathScaleY = 1.; // the reduction of each device axis
    if (_v7) {
        constexpr double kMaxFontScale = 32768.;
        cairo_matrix_t ctm;
        cairo_get_matrix(cr, &ctm);
        // the largest font of the layout: the row sums of its font matrix times the CTM (on the
        // surface), and its size on each axis as cairo-ft gives it to FreeType
        // (_cairo_matrix_compute_basis_scale_factors(), x major)
        double rowX = 0., rowY = 0., fontScale = 0.;
        PangoLayoutIter* const iter = pango_layout_get_iter(layout);
        do {
            PangoLayoutRun* const run = pango_layout_iter_get_run_readonly(iter);
            cairo_scaled_font_t* const font = (run && run->item->analysis.font) ? pango_cairo_font_get_scaled_font( PANGO_CAIRO_FONT(run->item->analysis.font) ) : nullptr;
            if (font) {
                cairo_matrix_t f;
                cairo_scaled_font_get_font_matrix(font, &f);
                cairo_matrix_multiply(&f, &f, &ctm);
                rowX = (std::max)( rowX, std::fabs(f.xx) + std::fabs(f.xy) );
                rowY = (std::max)( rowY, std::fabs(f.yx) + std::fabs(f.yy) );
                const double major = std::hypot(f.xx, f.yx);
                const double minor = (major > 0.) ? std::fabs(f.xx * f.yy - f.xy * f.yx) / major : 0.;
                fontScale = (std::max)( fontScale, (std::max)(major, minor) );
            }
        } while ( pango_layout_iter_next_run(iter) );
        pango_layout_iter_free(iter);
        if (fontScale > kMaxFontScale) {
            // with both row sums at most kMaxFontScale / sqrt(2), both cairo-ft sizes are at most
            // kMaxFontScale
            const double maxRow = kMaxFontScale / std::sqrt(2.);
            pathScaleX = (std::max)(1., rowX / maxRow);
            pathScaleY = (std::max)(1., rowY / maxRow);
        }
    }
    // Adds the outlines of the layout, or of its line, at the current point (as
    // pango_cairo_layout_path() and pango_cairo_layout_line_path() do), built under the CTM
    // reduced by pathScaleX and pathScaleY. The path must hold no more than the current point.
    auto layoutPath = [&](PangoLayoutLine* line) {
        if (pathScaleX == 1. && pathScaleY == 1.) {
            if (line) {
                pango_cairo_layout_line_path(cr, line);
            } else {
                pango_cairo_layout_path(cr, layout);
            }
            return;
        }
        double x = 0., y = 0.;
        if ( cairo_has_current_point(cr) ) {
            cairo_get_current_point(cr, &x, &y);
        }
        cairo_matrix_t ctm;
        cairo_get_matrix(cr, &ctm);
        // the device axes scaled down about the centre of the surface, which keeps its user
        // position: the glyphs that can reach the surface stay within about kMaxFontScale pixels per
        // em of it, in the range of cairo's fixed-point coordinates. Keeping the translation of the
        // full CTM, or anchoring at the current point (the layout origin, far from the visible text
        // with Transform unchecked or on the arc), put them past it, and they came back elsewhere.
        const double ax = width / 2., ay = height / 2.;
        double ux = ax, uy = ay;
        cairo_device_to_user(cr, &ux, &uy);
        cairo_matrix_t reduced = {
            ctm.xx / pathScaleX, ctm.yx / pathScaleY,
            ctm.xy / pathScaleX, ctm.yy / pathScaleY,
            0., 0.
        };
        reduced.x0 = ax - (reduced.xx * ux + reduced.xy * uy);
        reduced.y0 = ay - (reduced.yx * ux + reduced.yy * uy);
        cairo_new_path(cr);
        cairo_set_matrix(cr, &reduced);
        cairo_move_to(cr, x, y);
        if (line) {
            pango_cairo_layout_line_path(cr, line);
        } else {
            pango_cairo_layout_path(cr, layout);
        }
        // in user coordinates, which the CTM doesn't change
        cairo_path_t* const path = cairo_copy_path(cr);
        cairo_new_path(cr);
        cairo_set_matrix(cr, &ctm);
        cairo_append_path(cr, path);
        cairo_path_destroy(path);
    };

    if (strokeWidth>0 && arcAngle==0) {
        if (circleRadius==0) {
            if (strokeDash>0) {
                if (strokeDashX<0.1) {
                    strokeDashX=0.1;
                }
                if (strokeDashY<0) {
                    strokeDashY=0;
                }
                if (strokeDashZ<0) {
                    strokeDashZ=0;
                }
                // v7: in pixels at scale 1, as the stroke width (v6 draws the same dashes at any scale)
                const double dashScale = _v7 ? args.renderScale.x : 1.;
                double dash[] = {strokeDashX * dashScale, strokeDashY * dashScale, strokeDashZ * dashScale};
                // only 3 dash lengths exist; v6's strokeDash ranges up to 100,
                // and larger values made cairo read past the end of dash[]
                cairo_set_dash(cr, dash, std::min(strokeDash, 3), 0);
            }

            cairo_new_path(cr);

            if (!move && !autoSize && (scrollX!=0||scrollY!=0)) {
                cairo_move_to(cr, std::floor(scrollX * args.renderScale.x), std::floor(scrollY * scrollYScale));
            }

            if (autoSize) {
                if (_v7) {
                    cairo_move_to(cr, autoSizeX, autoSizeY);
                } else {
                    // v6
                    cairo_move_to(cr, std::floor((strokeWidth/2) * args.renderScale.x + 0.5), 0.0);
                }
            } else if (move) {
                moveToLayoutOrigin();
            }

            layoutPath(nullptr);
            if (_v7 && autoSize) {
                // within the margin, at any render scale
                cairo_set_line_width( cr, autoSizeMargin * (std::min)(args.renderScale.x, args.renderScale.y) );
                // bevel the joins sharper than 60 degrees, so that the stroke stays within one
                // line width of the outlines: the margin of getRegionOfDefinition()
                cairo_set_miter_limit(cr, 2.);
            } else {
                cairo_set_line_width(cr, std::floor(strokeWidth * args.renderScale.x + 0.5));
            }
            cairo_set_source_rgba(cr, s_r, s_g, s_b, s_a);
            cairo_stroke_preserve(cr);
            cairo_set_source_rgba(cr, r, g, b, a);
            cairo_fill(cr);
        }
    }
    else {
        if (circleRadius==0) {
            if (arcAngle>0) {
                double arcX = drawWidth/2.0;
                double arcY = height/2.0;
                if (move) {
                    arcX = xtext;
                    arcY = ytext;
                }
                cairo_arc(cr, arcX, arcY, std::floor(arcRadius * args.renderScale.x + 0.5), 0.0, arcAngle * (OFXS_PI / 180.0));
                cairo_path_t *path;
                cairo_save(cr);
                path = cairo_copy_path_flat(cr);
                cairo_new_path(cr);
                layoutPath( pango_layout_get_line_readonly(layout, 0) ); //TODO if more than one line add support for that
                map_path_onto(cr, path);
                cairo_path_destroy(path);
                cairo_set_source_rgba(cr, r, g, b, a);
                cairo_fill(cr);
            }
            else {
                if (!autoSize && move) {
                    moveToLayoutOrigin();
                } else if (_v7 && autoSize) {
                    cairo_move_to(cr, autoSizeX, autoSizeY);
                }
                cairo_set_source_rgba(cr, r, g, b, a);
                if (!_v7) {
                    // v7 keeps the layout measured as in getRegionOfDefinition() (see the
                    // cairo_scale() above)
                    pango_cairo_update_layout(cr, layout);
                }
                if (pathScaleX == 1. && pathScaleY == 1.) {
                    pango_cairo_show_layout(cr, layout);
                } else {
                    // the outlines, filled with the Color: the colours, underlines and strikethroughs of a
                    // markup are not drawn at that size
                    layoutPath(nullptr);
                    cairo_fill(cr);
                }
            }
        }
    }

    if (circleRadius>0 && !autoSize) {
        double circleX = drawWidth/2.0;
        double circleY = height/2.0;
        if (move) {
            circleX = xtext;
            circleY = ytext;
        }
        cairo_translate(cr, circleX, circleY);
        if (_v7) {
            // v7 builds the path of the word once, under an axis-aligned CTM, and rotates the
            // path, not the CTM (issues #86, #88). FreeType 2.15.0 (a98c7c2, fixed in 05f343a
            // after 2.15.0) computes |det| wrongly in FT_Matrix_Check() when the determinant is
            // negative, as with the y flip of this context, so FT_Set_Transform() drops some
            // rotations (0 <= cos 2a <= 1/16, e.g. [43.21, 45.01) and [135, 136.8) degrees) and
            // the glyph outlines come out unrotated, at the rotated glyph positions: e.g. the
            // diagonal words with 8 or 16 words at PAR 1, 1.09 or 1.2. The path is in user
            // coordinates, which don't depend on the CTM: only the hinting does, and it is done
            // once, as for unrotated text, so it is the same for every word.
            // v7 keeps the layout measured as in getRegionOfDefinition() (see the cairo_scale()
            // above), so it is the same for all words.
            int rwidth, rheight;
            pango_layout_get_size(layout, &rwidth, &rheight);
            cairo_matrix_t ctm;
            cairo_get_matrix(cr, &ctm);
            // the CTM of untransformed text: the 1/PAR scale and the flip above, without the
            // transform, at the same origin
            const cairo_matrix_t axisAligned = { 1. / xScale, 0., 0., -1., ctm.x0, ctm.y0 };
            cairo_set_matrix(cr, &axisAligned);
            cairo_new_path(cr);
            cairo_move_to(cr, - ((double)rwidth / PANGO_SCALE) / 2, - std::floor(circleRadius * args.renderScale.x + 0.5));
            pango_cairo_layout_path(cr, layout);
            cairo_path_t* wordPath = cairo_copy_path(cr);
            cairo_new_path(cr);
            cairo_set_matrix(cr, &ctm);
            cairo_set_source_rgba(cr, r, g, b, a);
            for (int i = 0; i < circleWords; i++) {
                const double angle = (360. * i) / circleWords;
                cairo_save(cr);
                cairo_rotate(cr, angle * G_PI / 180.);
                cairo_append_path(cr, wordPath);
                cairo_fill(cr);
                cairo_restore(cr);
            }
            cairo_path_destroy(wordPath);
        } else {
            for (int i = 0; i < circleWords; i++) {
                int rwidth, rheight;
                double angle = (360. * i) / circleWords;
                cairo_save(cr);
                cairo_set_source_rgba(cr, r, g, b, a);
                cairo_rotate (cr, angle * G_PI / 180.);
                pango_cairo_update_layout(cr, layout);
                pango_layout_get_size(layout, &rwidth, &rheight);
                cairo_move_to(cr, - ((double)rwidth / PANGO_SCALE) / 2, - std::floor(circleRadius * args.renderScale.x + 0.5));
                pango_cairo_layout_path(cr, layout);
                cairo_fill(cr);
                cairo_restore (cr);
            }
        }
    }

    // cairo status?
    status = cairo_status(cr);
    if (status) {
        setPersistentMessage(OFX::Message::eMessageError, "", "Render failed");
        OFX::throwSuiteStatusException(kOfxStatErrFormat);
    }

    // flush
    cairo_surface_flush(surface);

    // get pixels
    unsigned char* cdata = cairo_image_surface_get_data(surface);
    const int cstride = cairo_image_surface_get_stride(surface);

    // write output
    // The surface covers dstRod, its row j being y = dstRod.y1 + j (the context is flipped above).
    // Write the render window, addressing dstImg through its bounds and rowBytes, which may
    // differ from dstRod, include padding, or be negative (kOfxImagePropRowBytes).
    for (int y = args.renderWindow.y1; y < args.renderWindow.y2; y++) {
        float* dst = PackedImage::pixelAddress(dstImg->getPixelData(), dstBounds, dstImg->getRowBytes(), 4, args.renderWindow.x1, y);
        const int sy = y - dstRod.y1;
        for (int x = args.renderWindow.x1; x < args.renderWindow.x2; x++, dst += 4) {
            const int sx = x - dstRod.x1;
            if (sx < 0 || sx >= width || sy < 0 || sy >= height) {
                dst[0] = dst[1] = dst[2] = dst[3] = 0.f;
                continue;
            }
            const unsigned char* src = cdata + (size_t)sy * cstride + (size_t)sx * 4;
            dst[0] = src[2] * (1.f / 255);
            dst[1] = src[1] * (1.f / 255);
            dst[2] = src[0] * (1.f / 255);
            dst[3] = src[3] * (1.f / 255);
        }
    }
}

void TextFXPlugin::changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName)
{
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return;
    }

    if ( _v7 && ( _transformGroupFolds->changedParam(args, paramName) || (getParamType(paramName) == ePageParam) ||
                  (getParamType(paramName) == eGroupParam) || (paramName == kParamTransformInteractOpen) ) ) {
        // A tab or a group that opens or closes, or the handles shown or hidden, renders nothing: keep the
        // message of the last render
        return;
    }

    if (paramName == kParamTransformResetCenterOld) {
        resetCenter(args.time);
    } else if (paramName == kParamFontName) {
        // set font from fontName
        int fontCount = _fontName->getNOptions();
        if (fontCount > 0) {
            int fontID;
            _fontName->getValueAtTime(args.time, fontID);
            if (fontID >= 0 && fontID < fontCount) {
                const std::string fontName = cascadeOptionName(*_fontName, fontID, gHostIsNatron);
                if ( !fontName.empty() ) {
                    _font->setValue(fontName);
                }
            }
        }
    } else if (paramName == kParamFontOverride && args.reason != OFX::eChangeTime) {
        int fontID ;
        int fontCount = _fontName->getNOptions();
        _fontName->getValueAtTime(args.time, fontID);
        std::string font;
        if (fontID >= 0 && fontID < fontCount) {
            font = cascadeOptionName(*_fontName, fontID, gHostIsNatron);
        }
        // no fonts?
        if ( font.empty() ) {
            font = kParamFontNameDefault;
        }
        // Render threads may be using _fcConfig, so do not modify it: build a new config with
        // only the current custom font (_genFonts() adds it), as the constructor, and swap it in.
        FcConfig* newConfig = FcInitLoadConfigAndFonts();
        if (newConfig) {
            _genFonts(_fontName, _fontOverride, newConfig, gHostIsNatron, font, kParamFontNameAltDefault);
            FcConfig* oldConfig;
            std::vector<PangoFontMapPtr> oldFontmaps; // they use oldConfig, released outside the lock
            {
                std::lock_guard<std::mutex> lock(_fcConfigMutex);
                oldConfig = _fcConfig;
                _fcConfig = newConfig;
                oldFontmaps.swap(_fontmaps);
            }
            if (oldConfig) {
                // the leases still running hold their own reference, and their fontmaps another
                FcConfigDestroy(oldConfig);
            }
        }
    } else if (paramName == kParamSubtitleFile) {
        loadSRT(); // load subtitle
    } else if (!_v7) {
        // v6 has none of the params below
    } else if (paramName == kParamSizeUnit) {
        const int sizeUnit = sizeUnitFromValue( _sizeUnit->getValueAtTime(args.time) );
        if ( sizeUnit != sizeUnitFromValue( _sizeUnitState->getValue() ) ) {
            EditBlock eb(*this, "Convert font size", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
            convertSizeUnit(args.time, sizeUnit);
            // The size and the relative size are separate params, so the new unit applies
            // even if the size could not be converted (e.g. animated).
            _sizeUnitState->setValue(sizeUnit);
        }
    } else if (paramName == kParamPositionRelative) {
        const bool relative = _positionRelative->getValueAtTime(args.time);
        if ( relative != _positionRelativeState->getValue() ) {
            EditBlock eb(*this, "Convert position", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
            // Keep the state consistent with the Center: change it only if the Center was
            // converted (it is not if the frame is empty).
            if ( convertPositionRelative(args.time, relative) ) {
                _positionRelativeState->setValue(relative);
            }
        }
        updatePositionIncrement( _positionRelativeState->getValue() );
    } else if ( (paramName == kParamSizeUnitState) || (paramName == kParamPositionRelativeState) ) {
        // e.g. a preset load
        updatePositionIncrement( _positionRelativeState->getValue() );
    }
    if ( _fontAxes && ( (paramName == kParamFont) || (paramName == kParamFontName) || (paramName == kParamFontOverride) ||
                        (paramName == kParamStyle) || (paramName == kParamWeight) || (paramName == kParamStretch) ||
                        (paramName == kParamFontVariations) ) ) {
        updateFontAxes(args.time);
    }
    if ( _v7 && (args.reason != OFX::eChangeTime) ) {
        // the params that updateParamsState() reads
        for (const char* name : { kParamSizeUnit, kParamSizeUnitState, kParamAutoSize, kParamPositionMove, kParamCircleRadius,
                                  kParamArcAngle, kParamStrokeWidth, kParamStrokeDash, kParamWrap, kParamMarkup, kParamFontAA,
                                  kParamTextFile }) {
            if (paramName == name) {
                updateParamsState();
                break;
            }
        }
    }

    clearPersistentMessage();
}

bool TextFXPlugin::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod)
{
    if (!kSupportsRenderScale && (args.renderScale.x != 1. || args.renderScale.y != 1.)) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
        return false;
    }

    int width,height;
    int below = 0; // of height, what is under y = 0
    bool autoSize = false;

    _canvas->getValueAtTime(args.time, width, height);
    auto_->getValueAtTime(args.time, autoSize);

    if (autoSize) {
        double strokeWidth;
        strokeWidth_->getValueAtTime(args.time, strokeWidth);

        const FontmapLease fontmap(*this);

        // This surface is only used to measure the layout, and its size does not affect
        // the measurement. (It used to be sized from the output rod, which is uninitialized here.)
        const std::unique_ptr<cairo_surface_t, CairoSurfaceDeleter> surface( cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1) );
        const std::unique_ptr<cairo_t, CairoDeleter> cr( cairo_create( surface.get() ) );

        const OfxPointD renderScaleOne = {1., 1.};
        bool markup = false;
        if (_v7) {
            // the size of the layout that render() draws at a render scale, in canonical units
            auto measure = [&](const OfxPointD& renderScale, int* w, int* h) {
                const std::unique_ptr<PangoLayout, PangoLayoutDeleter> layout = makeLayout(cr.get(), fontmap.get(), args.time, true, renderScale, eLayoutV7, &markup);
                if ( !_move->getValueAtTime(args.time) ) {
                    // as in render(): the alignment moves the ink of the shorter lines
                    RichText::setLayoutAlign( layout.get(), _align->getValueAtTime(args.time) );
                }
                // the ink and logical rectangles: italic or overhanging glyphs go beyond the latter
                PangoRectangle ink, logical;
                pango_layout_get_pixel_extents(layout.get(), &ink, &logical);
                *w = (int)std::ceil( ( (std::max)(ink.x + ink.width, logical.x + logical.width) - (std::min)(ink.x, logical.x) ) / renderScale.x );
                *h = (int)std::ceil( ( (std::max)(ink.y + ink.height, logical.y + logical.height) - (std::min)(ink.y, logical.y) ) / renderScale.y );
            };
            measure(renderScaleOne, &width, &height);
            if ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) {
                // the font size and the hinted glyphs are rounded at the render scale, so the text may
                // be larger there than at scale 1. The extra height goes below: the text is drawn from
                // the top, which stays at the same place at every scale
                int w, h;
                measure(args.renderScale, &w, &h);
                width = (std::max)(width, w);
                below = (std::max)(0, h - height);
                height += below;
            }
        } else {
            // at render scale 1
            const std::unique_ptr<PangoLayout, PangoLayoutDeleter> layout = makeLayout(cr.get(), fontmap.get(), args.time, true, renderScaleOne, eLayoutV6RoD, &markup);
            pango_layout_get_pixel_size(layout.get(), &width, &height);
        }

        if (strokeWidth>0) {
            if (_v7) {
                // render() keeps the stroke within one line width of the outlines (miter
                // limit 2): a margin of that on each side
                const int margin = static_cast<int>( std::floor(strokeWidth + 0.5) );
                width += 2 * margin;
                height += 2 * margin;
            } else {
                width = width+(strokeWidth*2);
                height = height+(strokeWidth/2);
            }
        }
    }

    if (width>0 && height>0) {
        rod.x1 = 0;
        rod.y1 = -below;
        // The RoD is in canonical coordinates. v7: the canvas is in pixels, so apply the PAR
        // (v6 did not), and the text is measured in canonical units, as render() draws it.
        rod.x2 = (_v7 && !autoSize) ? pixelWidthToCanonical(width, getPAR()) : width;
        rod.y2 = height - below;
    }
    else {
        return false;
    }

    return true;
}

// The output is premultiplied (cairo's ARGB32), but without clip preferences it takes the label of
// the Source ("unpremultiplied if any of the inputs are unpremultiplied", OFX 1.5.1,
// ofxClipPreferences.rst) (#321). Version 6 keeps that, for old projects.
void TextFXPlugin::getClipPreferences(OFX::ClipPreferencesSetter &clipPreferences)
{
    if (_v7) {
        clipPreferences.setOutputPremultiplication(OFX::eImagePreMultiplied);
    }
}

bool TextFXPlugin::getTimeDomain(OfxRangeD &range)
{
    // this should only be called in the general context, ever!
    if (getContext() == eContextGeneral) {
        assert(_range);
        int min, max;
        _range->getValue(min, max);
        range.min = min;
        range.max = max;

        return true;
    }

    return false;
}

// The Transform interact, made to work when "Relative position" is checked.
//
// In that case the Center param holds a position relative to the frame, but
// TransformInteractHelper works in canonical coordinates. The helper only uses the
// Center as the origin of its handles (Text has no Translate param), so we make it work by
// shifting everything it draws, and every pen position it gets, by
// shift = canonicalCenter - Center, and by converting back the Center it computes when it
// is dragged. During a drag the shift is frozen, because the helper then works on its own
// copy of the params (_tpDrag), in its shifted space.
class TextTransformInteractHelper
    : public TransformInteractHelperOldParams
{
public:
    TextTransformInteractHelper(OFX::ImageEffect* effect,
                                OFX::Interact* interact)
        : TransformInteractHelperOldParams(effect, interact)
        , _plugin( dynamic_cast<TextFXPlugin*>(effect) )
        , _center(NULL)
        , _scale(NULL)
        , _rotate(NULL)
        , _skewX(NULL)
        , _skewY(NULL)
        , _autoSize(NULL)
        , _relativeDrag(false)
    {
        assert(_plugin);
        _center = effect->fetchDouble2DParam(kParamTransformCenterOld);
        _scale = effect->fetchDouble2DParam(kParamTransformScaleOld);
        _rotate = effect->fetchDoubleParam(kParamTransformRotateOld);
        _skewX = effect->fetchDoubleParam(kParamTransformSkewXOld);
        _skewY = effect->fetchDoubleParam(kParamTransformSkewYOld);
        _autoSize = effect->fetchBooleanParam(kParamAutoSize);
        assert(_center && _scale && _rotate && _skewX && _skewY && _autoSize);
        interact->addParamToSlaveTo(_autoSize); // it hides the handles
        _dragFrame.x1 = _dragFrame.y1 = _dragFrame.x2 = _dragFrame.y2 = 0.;
        _dragShift.x = _dragShift.y = 0.;
        _dragCenter.x = _dragCenter.y = 0.;
    }

protected:
    // The render uses nothing that the handles set if Auto size is checked. If it isn't, the Center is
    // always used: where the text is, or, if Transform is unchecked, the pivot of Rotate, Scale and Skew.
    virtual bool isShown(double time) const OVERRIDE
    {
        return TransformInteractHelperOldParams::isShown(time) && !_autoSize->getValueAtTime(time);
    }

    // the overlay is hidden, or the focus is lost
    virtual void abandonDrag() OVERRIDE
    {
        _relativeDrag = false;
        TransformInteractHelperOldParams::abandonDrag();
    }

    // The helper's draw() calls this with its OverlayDraw d once d.canDraw() is true. The shift
    // must go through that d, not OpenGL: a V2 draw must use the DrawSuite only, and the
    // DrawSuite backend emulates the modelview matrix inside d. This draws nothing itself,
    // so it has no shadow to skip with the DrawSuite. With OpenGL, the calls are as before.
    virtual bool drawOverlay(OFX::OverlayDraw &d,
                             const OFX::DrawArgs &args) OVERRIDE
    {
        OfxRectD frame;
        OfxPointD shift;
        if (_relativeDrag) {
            shift = _dragShift;
        } else if ( (_mouseState != eReleased) || !getRelativeShift(args.time, &frame, &shift) ) {
            return TransformInteractHelperOldParams::drawOverlay(d, args);
        }
        d.glMatrixMode(GL_MODELVIEW);
        d.glPushMatrix();
        d.glTranslated(shift.x, shift.y, 0.);
        bool ret = TransformInteractHelperOldParams::drawOverlay(d, args);
        d.glPopMatrix();

        return ret;
    }

public:

    virtual bool penDown(const OFX::PenArgs &args) OVERRIDE
    {
        OfxRectD frame;
        OfxPointD shift;
        if (_relativeDrag) {
            shift = _dragShift;
            frame = _dragFrame;
        } else if ( (_mouseState != eReleased) || !getRelativeShift(args.time, &frame, &shift) ) {
            return TransformInteractHelperOldParams::penDown(args);
        }
        OFX::PenArgs shiftedArgs = shiftArgs(args, shift);
        bool ret = TransformInteractHelperOldParams::penDown(shiftedArgs);
        if ( (_mouseState != eReleased) && !_relativeDrag ) {
            _relativeDrag = true;
            _dragFrame = frame;
            _dragShift = shift;
            _center->getValueAtTime(args.time, _dragCenter.x, _dragCenter.y);
        }

        return ret;
    }

    virtual bool penMotion(const OFX::PenArgs &args) OVERRIDE
    {
        OfxRectD frame;
        OfxPointD shift;
        if (_relativeDrag) {
            shift = _dragShift;
        } else if ( (_mouseState != eReleased) || !getRelativeShift(args.time, &frame, &shift) ) {
            return TransformInteractHelperOldParams::penMotion(args);
        }
        OFX::PenArgs shiftedArgs = shiftArgs(args, shift);
        const bool centerDrag = _relativeDrag && (_mouseState == eDraggingCenter);
        const bool interactiveDrag = _interactiveDrag;
        bool ret;
        {
            const RestoreInteractiveDrag restore = { _interactiveDrag, interactiveDrag };
            if (centerDrag) {
                // the helper would set the Center in its own space: set it ourselves below
                _interactiveDrag = false;
            }
            ret = TransformInteractHelperOldParams::penMotion(shiftedArgs);
        }
        if (centerDrag && interactiveDrag && ret) {
            // the unrounded Center: toRelative() rounds the relative value (rounding it in the
            // helper's space first, with roundedDragParams(), would move an unmoved Center)
            const OfxPointD center = toRelative(_tpDrag.center, args.pixelScale);
            OfxPointD current;
            _center->getValueAtTime(args.time, current.x, current.y);
            if ( (current.x != center.x) || (current.y != center.y) ) {
                _center->setValue(center.x, center.y);
            }
        }

        return ret;
    }

    virtual bool penUp(const OFX::PenArgs &args) OVERRIDE
    {
        if ( !_relativeDrag || !isShown(args.time) ) {
            return TransformInteractHelperOldParams::penUp(args); // abandons the drag if hidden
        }
        // Leave the drag state when this function exits, even if a setValue below throws
        // (OFX::Exception::Suite) before the helper's penUp resets it: otherwise the next hover
        // would keep dragging.
        struct EndDrag
        {
            bool& relativeDrag;
            MouseStateEnum& mouseState;
            ~EndDrag() { relativeDrag = false; mouseState = eReleased; }
        } endDrag = { _relativeDrag, _mouseState };
        // The helper's penUp ends with a hover penMotion at its args, a virtual call that comes
        // back here: give it the unshifted args, with the relative drag ended, so that penMotion
        // shifts them once, as a hover, by the shift of the Center after the drag.
        bool ret;
        if ( (_mouseState != eReleased) && !_interactiveDrag && _dragMoved ) {
            // Set the params as the helper would, but with the Center converted. A click, or a
            // motion that leaves the values those at penDown (a sub-pixel or pressure-only
            // motion), sets nothing (no keyframe, no undo step), as in the helper's penUp. The
            // Center is compared after toRelative(), which rounds it in the relative frame:
            // roundedDragParams() rounds in the helper's space, so it doesn't apply here.
            const TransformParams& tp = _tpDrag; // unrounded: toRelative() rounds the Center
            OfxPointD scale;
            ofxsTransformGetScale(tp.scale, tp.scaleUniform, &scale);
            const OfxPointD center = toRelative(tp.center, args.pixelScale);
            const bool changed = (center.x != _dragCenter.x) || (center.y != _dragCenter.y) ||
                                 (tp.scale.x != _tpWritten.scale.x) || (tp.scale.y != _tpWritten.scale.y) ||
                                 (tp.rotate != _tpWritten.rotate) ||
                                 (tp.skewX != _tpWritten.skewX) || (tp.skewY != _tpWritten.skewY);
            if (changed) {
                ImageEffect::EditBlock eb(*_effect, "Set Transform");
                _center->setValue(center.x, center.y);
                _scale->setValue(scale.x, scale.y);
                _rotate->setValue(tp.rotate);
                _skewX->setValue(tp.skewX);
                _skewY->setValue(tp.skewY);
            }
            const RestoreInteractiveDrag restore = { _interactiveDrag, _interactiveDrag };
            _interactiveDrag = true; // so that the helper does not set the params again
            _relativeDrag = false;
            ret = TransformInteractHelperOldParams::penUp(args);
        } else {
            _relativeDrag = false;
            ret = TransformInteractHelperOldParams::penUp(args);
        }

        return ret;
    }

private:
    // Sets _interactiveDrag back to saved when it goes out of scope, even if the helper throws
    // (OFX::Exception::Suite from a param call): otherwise the rest of the drag would keep the
    // temporary value.
    struct RestoreInteractiveDrag
    {
        bool& interactiveDrag;
        const bool saved;
        ~RestoreInteractiveDrag() { interactiveDrag = saved; }
    };

    // If the position is relative, get the frame and the shift from the helper's space to
    // canonical coordinates, and return true.
    bool getRelativeShift(double time, OfxRectD* frame, OfxPointD* shift) const
    {
        if ( !_plugin || !_plugin->isPositionRelative(time) ) {
            return false;
        }
        *frame = _plugin->getRelativeFrame(time);
        if ( (frame->x2 <= frame->x1) || (frame->y2 <= frame->y1) ) {
            return false;
        }
        OfxPointD center;
        _center->getValueAtTime(time, center.x, center.y);
        const OfxPointD canonical = convertPosition(center, *frame, false);
        shift->x = canonical.x - center.x;
        shift->y = canonical.y - center.y;

        return true;
    }

    static OFX::PenArgs shiftArgs(const OFX::PenArgs &args, const OfxPointD& shift)
    {
        OFX::PenArgs shifted = args;
        shifted.penPosition.x -= shift.x;
        shifted.penPosition.y -= shift.y;

        return shifted;
    }

    // Convert a Center in the helper's space during a drag to a relative position.
    OfxPointD toRelative(const OfxPointD& center, const OfxPointD& pixelScale) const
    {
        if ( (center.x == _dragCenter.x) && (center.y == _dragCenter.y) ) {
            // unchanged: avoid rounding errors
            return _dragCenter;
        }
        OfxPointD canonical;
        canonical.x = center.x + _dragShift.x;
        canonical.y = center.y + _dragShift.y;
        OfxPointD ret = convertPosition(canonical, _dragFrame, true);
        // rounded as the helper rounds, at the screen pixel size in the relative frame
        ret.x = Coords::fround( ret.x, pixelScale.x / (_dragFrame.x2 - _dragFrame.x1) );
        ret.y = Coords::fround( ret.y, pixelScale.y / (_dragFrame.y2 - _dragFrame.y1) );

        return ret;
    }

    TextFXPlugin* _plugin;
    OFX::Double2DParam* _center;
    OFX::Double2DParam* _scale;
    OFX::DoubleParam* _rotate;
    OFX::DoubleParam* _skewX;
    OFX::DoubleParam* _skewY;
    OFX::BooleanParam* _autoSize;
    bool _relativeDrag; // a drag started in relative mode is in progress
    OfxRectD _dragFrame;
    OfxPointD _dragShift;
    OfxPointD _dragCenter; // the Center when the drag started (in the helper's space, it is unchanged)
};

typedef OverlayInteractFromHelper<TextTransformInteractHelper> TextTransformInteract;

// V2 descriptor: the overlay draws with the DrawSuite when registered as V2, else with OpenGL
class TextTransformOverlayDescriptorV2
    : public DefaultEffectOverlayDescriptorV2<TextTransformOverlayDescriptorV2, TextTransformInteract>
{
};

mDeclarePluginFactoryVersioned(TextFXPluginFactory, {}, {});

/** @brief The basic describe function, passed a plugin descriptor */
template<unsigned int majorVersion>
void
TextFXPluginFactory<majorVersion>::describe(OFX::ImageEffectDescriptor &desc)
{
    if (majorVersion < kPluginVersionMajor) {
        // hidden from the hosts' menus (e.g. Natron), still loaded by old projects
        desc.setIsObsolete(true);
    }
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if (majorVersion >= 7) {
        // Markdown: in a plain description, Natron's help panel would apply the tags of the example
        desc.setPluginDescription("Advanced text generator node using Pango and Cairo.\n\n"
                                  "To move, rotate or scale the text in the Viewer, open the Transform tab (or group).\n\n"
                                  "If Markup is checked, tags set the style of a part of the text, e.g. `" kMarkupExample "` "
                                  "(Pango's markup language, https://docs.gtk.org/Pango/pango_markup.html). "
                                  "Write `&amp;` for an ampersand and `&lt;` for a less-than sign. "
                                  "Invalid markup is drawn as plain text.");
#ifdef OFX_EXTENSIONS_NATRON
        desc.setDescriptionIsMarkdown(true);
#endif
    } else {
        desc.setPluginDescription("Advanced text generator node using Pango and Cairo.");
    }

    // add the supported contexts
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextGenerator);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthFloat);

    // add other
    desc.setSupportsTiles(kSupportsTiles);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setRenderThreadSafety(kRenderThreadSafety);

    // Text used to call Transform3x3Describe(), which also declared the Filter and Paint contexts
    // (without the Paint context's mandated Brush clip), the Byte and Short depths (render() takes
    // float only) and tiles, and supported the render quality, which Text has no draft mode for.
    // Only what Text needs from it:
    desc.setHostFrameThreading(false); // render() draws the whole RoD
#ifdef OFX_EXTENSIONS_NUKE
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelRenderAllRequestedPlanes);
#endif
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // no channel selector knob in Natron
#endif
    // V2 (OFX 1.5 DrawSuite) on hosts with the DrawSuite, else V1 (OpenGL), as before. The
    // overlay doesn't change what TextOFX 6 renders, so it is converted too.
    if (majorVersion >= 7) {
        ofxsSetOverlayInteractDescriptorV2(desc, new TextTransformOverlayDescriptorV2);
    } else {
        // as 6.14: no relative position
        ofxsSetOverlayInteractDescriptorV2(desc, new TransformOverlayDescriptorOldParamsV2);
    }
}

// The parameters, in functions: version 6 has them in the order of 6.14 on its one page, version 7 in
// pages and groups (see describeInContext()). group may be NULL.

// Transform
template<unsigned int majorVersion>
static void
describeMove(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamPositionMove);
        param->setLabel(kParamPositionMoveLabel);
        param->setHint(majorVersion >= 7 ? kParamPositionMoveHintV7 : kParamPositionMoveHint);
        param->setDefault(kParamPositionMoveDefault);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// Auto size
template<unsigned int majorVersion>
static void
describeAutoSize(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page)
{
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamAutoSize);
        param->setLabel(kParamAutoSizeLabel);
        param->setHint(majorVersion >= 7 ? kParamAutoSizeHintV7 : kParamAutoSizeHint);
        param->setAnimates(false);
        param->setDefault(kParamAutoSizeDefault);
        if (majorVersion < 7) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// how the text is placed on the Center, and the (secret) state
template<unsigned int majorVersion>
static void
describePosition(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamCenterInteract);
        param->setLabel(kParamCenterInteractLabel);
        param->setHint(majorVersion >= 7 ? kParamCenterInteractHintV7 : kParamCenterInteractHint);
        param->setDefault(kParamCenterInteractDefault);
        param->setAnimates(false);
        if (majorVersion >= 7) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1); // next to Relative position
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) { // added in 6.15/6.16, unreleased, now 7.0 only
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamPositionRelative);
            param->setLabel(kParamPositionRelativeLabel);
            param->setHint(kParamPositionRelativeHint);
            param->setDefault(kParamPositionRelativeDefault);
            param->setAnimates(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (majorVersion >= 7) { // added in 6.15/6.16, unreleased, now 7.0 only
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamPositionRelativeState);
            param->setDefault(kParamPositionRelativeDefault);
            param->setIsSecretAndDisabled(true);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
}

// Subtitle File
template<unsigned int majorVersion>
static void
describeSubtitleFile(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page)
{
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamSubtitleFile);
        param->setLabel(kParamSubtitleFileLabel);
        param->setHint(majorVersion >= 7 ? kParamSubtitleFileHintV7 : kParamSubtitleFileHint);
        param->setStringType(eStringTypeFilePath);
        param->setFilePathExists(true);
        param->setAnimates(false);
        if (majorVersion < 7) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1); // next to Frame Rate
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// Frame Rate
template<unsigned int majorVersion>
static void
describeFPS(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page)
{
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamFPS);
        param->setLabel(kParamFPSLabel);
        param->setHint(majorVersion >= 7 ? kParamFPSHintV7 : kParamFPSHint);
        param->setDefault(kParamFPSDefault);
        param->setAnimates(false);
        if (majorVersion >= 7) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1); // next to Subtitle File
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// the canvas and the text
template<unsigned int majorVersion>
static void
describeText(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page)
{
    {
        Int2DParamDescriptor* param = desc.defineInt2DParam(kParamCanvas);
        param->setLabel(kParamCanvasLabel);
        param->setHint(majorVersion >= 7 ? kParamCanvasHintV7 : kParamCanvasHint);
        param->setRange(0, 0, 10000, 10000);
        param->setDisplayRange(0, 0, 4000, 4000);
        param->setDefault(kParamCanvasDefault, kParamCanvasDefault);
        param->setAnimates(false);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamMarkup);
        param->setLabel(kParamMarkupLabel);
        param->setHint(majorVersion >= 7 ? kParamMarkupHintV7 : kParamMarkupHint);
        param->setDefault(kParamMarkupDefault);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamTextFile);
        param->setLabel(kParamTextFileLabel);
        param->setHint(majorVersion >= 7 ? kParamTextFileHintV7 : kParamTextFileHint);
        param->setStringType(eStringTypeFilePath);
        param->setFilePathExists(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) {
        // the rate is used when the file is chosen
        describeFPS<majorVersion>(desc, page);
        describeSubtitleFile<majorVersion>(desc, page);
    } else {
        describeSubtitleFile<majorVersion>(desc, page);
        describeFPS<majorVersion>(desc, page);
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamText);
        param->setLabel(kParamTextLabel);
        param->setHint(majorVersion >= 7 ? kParamTextHintV7 : kParamTextHint);
        param->setStringType(eStringTypeMultiLine);
        param->setAnimates(true);
        param->setDefault("Enter text");
        if (page) {
            page->addChild(*param);
        }
    }
}

// Justify
template<unsigned int majorVersion>
static void
describeJustify(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamJustify);
        param->setLabel(kParamJustifyLabel);
        param->setHint(majorVersion >= 7 ? kParamJustifyHintV7 : kParamJustifyHint);
        param->setDefault(kParamJustifyDefault);
        if (majorVersion < 7) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// Wrap
template<unsigned int majorVersion>
static void
describeWrap(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamWrap);
        param->setLabel(kParamWrapLabel);
        param->setHint(majorVersion >= 7 ? kParamWrapHintV7 : kParamWrapHint);
        param->appendOption("None");
        param->appendOption("Word");
        param->appendOption("Char");
        param->appendOption("Word-Char");
        param->setDefault(kParamWrapDefault);
        param->setAnimates(false);
        if (majorVersion >= 7) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1); // next to Justify
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// the alignments
template<unsigned int majorVersion>
static void
describeAlign(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamAlign);
        param->setLabel(kParamAlignLabel);
        param->setHint(majorVersion >= 7 ? kParamAlignHintV7 : kParamAlignHint);
        param->appendOption("Left");
        param->appendOption("Right");
        param->appendOption("Center");
        param->setDefault(kParamAlignDefault);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamVAlign);
        param->setLabel(kParamVAlignLabel);
        param->setHint(majorVersion >= 7 ? kParamVAlignHintV7 : kParamVAlignHint);
        param->appendOption("Top");
        param->appendOption("Center");
        param->appendOption("Bottom");
        param->setDefault(kParamVAlignDefault);
        param->setAnimates(false);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// the font and its size
template<unsigned int majorVersion>
static void
describeFont(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamFontName);
        param->setLabel(kParamFontNameLabel);
        param->setHint(kParamFontNameHint);
        if (gHostIsNatron) {
            param->setCascading(OFX::getImageEffectHostDescription()->supportsCascadingChoices);
        }
        std::list<std::string>::const_iterator font;
        std::list<std::string> fonts = _genFonts(NULL, NULL, NULL, false, kParamFontNameDefault, kParamFontNameAltDefault);
        int defaultFont = -1; // -1: not found
        int altFont = -1;
        int fontIndex = 0; // the index of the next option
        for(font = fonts.begin(); font != fonts.end(); ++font) {
            std::string fontName = *font;
            if (!fontName.empty()) {
                std::string fontItem;
                if (gHostIsNatron) {
                    fontItem=cascadeOption(fontName);
                } else {
                    fontItem=fontName;
                }
                param->appendOption(fontItem);
                if (fontName == kParamFontNameDefault) {
                    defaultFont=fontIndex;
                }
                if (fontName == kParamFontNameAltDefault) {
                    altFont=fontIndex;
                }
                fontIndex++;
            }
        }
        if (defaultFont >= 0) {
            param->setDefault(defaultFont);
        } else if (altFont >= 0) {
            param->setDefault(altFont);
        }
        param->setAnimates(false); // can not animate, the param is dynamic
        if (fonts.empty()) {
            param->appendOption("N/A");
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamFontOverride);
        param->setLabel(kParamFontOverrideLabel);
        param->setHint(kParamFontOverrideHint);
        param->setStringType(eStringTypeFilePath);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamFont);
        param->setLabel(kParamFontLabel);
        param->setHint(kParamFontHint);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(true);

        /*#ifdef DEBUG
        param->setIsSecret(false);
        #else
        param->setIsSecret(true);
        #endif*/

        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) { // added in 6.15/6.16, unreleased, now 7.0 only
        { // before Size unit, so that a preset sets it first
            IntParamDescriptor *param = desc.defineIntParam(kParamSizeUnitState);
            param->setDefault(kParamSizeUnitDefault);
            param->setIsSecretAndDisabled(true);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamFontSize);
        param->setLabel(kParamFontSizeLabel);
        param->setHint(majorVersion >= 7 ? kParamFontSizeHintV7 : kParamFontSizeHint);
        param->setRange( (int)kParamFontSizeMin, (int)kParamFontSizeMax );
        param->setDisplayRange(1, 500);
        param->setDefault(kParamFontSizeDefault);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) { // added in 6.15/6.16, unreleased, now 7.0 only
        {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamSizeUnit);
            param->setLabel(kParamSizeUnitLabel);
            param->setHint(kParamSizeUnitHint);
            assert(param->getNOptions() == eSizeUnitPixels);
            param->appendOption(kParamSizeUnitOptionPixels);
            assert(param->getNOptions() == eSizeUnitFrameHeight);
            param->appendOption(kParamSizeUnitOptionFrameHeight);
            param->setDefault(kParamSizeUnitDefault);
            param->setAnimates(false);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (majorVersion >= 7) { // added in 6.15/6.16, unreleased, now 7.0 only
        {
            DoubleParamDescriptor* param = desc.defineDoubleParam(kParamFontSizeRelative);
            param->setLabel(kParamFontSizeRelativeLabel);
            param->setHint(kParamFontSizeRelativeHint);
            param->setRange(kParamFontSizeRelativeMin, kParamFontSizeRelativeMax);
            param->setDisplayRange(0., 50.);
            param->setIncrement(0.1);
            param->setDefault(kParamFontSizeRelativeDefault);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
}

// the colors
static void
describeColors(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page)
{
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamTextColor);
        param->setLabel(kParamTextColorLabel);
        param->setHint(kParamTextColorHint);
        param->setDefault(1., 1., 1., 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamBGColor);
        param->setLabel(kParamBGColorLabel);
        param->setHint(kParamBGColorHint);
        param->setDefault(0., 0., 0., 0.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
}

// the letter and line spacing
template<unsigned int majorVersion>
static void
describeSpacing(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamLetterSpace);
        param->setLabel(kParamLetterSpaceLabel);
        param->setHint(majorVersion >= 7 ? kParamLetterSpaceHintV7 : kParamLetterSpaceHint);
        param->setRange(-10000, 10000);
        param->setDisplayRange(-250, 250);
        param->setDefault(kParamLetterSpaceDefault);
        if (majorVersion < 7) {
            param->setLayoutHint(OFX::eLayoutHintDivider); // as 6.14 (v7: after Line spacing)
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) { // added in 6.15/6.16, unreleased, now 7.0 only
        {
            DoubleParamDescriptor* param = desc.defineDoubleParam(kParamLineSpace);
            param->setLabel(kParamLineSpaceLabel);
            param->setHint(kParamLineSpaceHint);
            param->setRange(-10000, 10000);
            param->setDisplayRange(-100, 100);
            param->setDefault(kParamLineSpaceDefault);
            param->setLayoutHint(OFX::eLayoutHintDivider);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
}

// the hinting and the antialiasing
template<unsigned int majorVersion>
static void
describeFontRendering(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamHintStyle);
        param->setLabel(kParamHintStyleLabel);
        param->setHint(kParamHintStyleHint);
        param->appendOption("Default");
        param->appendOption("None");
        param->appendOption("Slight");
        param->appendOption("Medium");
        param->appendOption("Full");
        param->setDefault(kParamHintStyleDefault);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamHintMetrics);
        param->setLabel(kParamHintMetricsLabel);
        param->setHint(kParamHintMetricsHint);
        param->appendOption("Default");
        param->appendOption("Off");
        param->appendOption("On");
        param->setDefault(kParamHintMetricsDefault);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamFontAA);
        param->setLabel(kParamFontAALabel);
        param->setHint(majorVersion >= 7 ? kParamFontAAHintV7 : kParamFontAAHint);
        param->appendOption("Default");
        param->appendOption("None");
        param->appendOption("Gray");
        param->appendOption("Subpixel");
        param->setDefault(kParamFontAADefault);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamSubpixel);
        param->setLabel(kParamSubpixelLabel);
        param->setHint(majorVersion >= 7 ? kParamSubpixelHintV7 : kParamSubpixelHint);
        param->appendOption("Default");
        param->appendOption("RGB");
        param->appendOption("BGR");
        param->appendOption("VRGB");
        param->appendOption("VBGR");
        param->setDefault(kParamSubpixelDefault);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// the style of the font
template<unsigned int majorVersion>
static void
describeFontStyle(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamStyle);
        param->setLabel(kParamStyleLabel);
        param->setHint(majorVersion >= 7 ? kParamStyleHintV7 : kParamStyleHint);
        param->appendOption("Normal");
        param->appendOption("Bold");
        param->appendOption("Italic");
        param->setDefault(kParamStyleDefault);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamWeight);
        param->setLabel(kParamWeightLabel);
        param->setHint(kParamWeightHint);
        param->appendOption("Thin");
        param->appendOption("Ultra light");
        param->appendOption("Light");
        param->appendOption("Semi light");
        param->appendOption("Book");
        param->appendOption("Normal");
        param->appendOption("Medium");
        param->appendOption("Semi bold");
        param->appendOption("Bold");
        param->appendOption("Ultra bold");
        param->appendOption("Heavy");
        param->appendOption("Ultra heavy");
        param->setDefault(kParamWeightDefault);
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamStretch);
        param->setLabel(kParamStretchLabel);
        param->setHint(kParamStretchHint);
        param->appendOption("Ultra condensed");
        param->appendOption("Extra condensed");
        param->appendOption("Condensed");
        param->appendOption("Semi condensed");
        param->appendOption("Normal");
        param->appendOption("Semi expanded");
        param->appendOption("Expanded");
        param->appendOption("Extra expanded");
        param->appendOption("Ultra expanded");
        param->setDefault(kParamStretchDefault);
        if (majorVersion < 7) {
            param->setLayoutHint(OFX::eLayoutHintDivider); // as 6.14 (v7: after Font variations)
        }
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) { // 7.0 only
        StringParamDescriptor* param = desc.defineStringParam(kParamFontVariations);
        param->setLabel(kParamFontVariationsLabel);
        param->setHint(kParamFontVariationsHint);
        param->setStringType(eStringTypeSingleLine);
        param->setDefault("");
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) { // 7.0 only
        // what the plug-in shows: a label (kOfxParamStringIsLabel, not editable), not saved
        // (kOfxParamPropPersistant), that doesn't render (kOfxParamPropEvaluateOnChange) and that
        // the plug-in sets from the font params (not on the undo stack)
        StringParamDescriptor* param = desc.defineStringParam(kParamFontAxes);
        param->setLabel(kParamFontAxesLabel);
        param->setHint(kParamFontAxesHint);
        param->setStringType(eStringTypeLabel);
        param->setDefault("");
        param->setIsPersistent(false);
        param->setEvaluateOnChange(false);
        param->setAnimates(false);
        param->setCanUndo(false);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// the stroke
template<unsigned int majorVersion>
static void
describeStroke(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamStrokeWidth);
        param->setLabel(kParamStrokeWidthLabel);
        param->setHint(majorVersion >= 7 ? kParamStrokeWidthHintV7 : kParamStrokeWidthHint);
        param->setRange(0, 500);
        param->setDisplayRange(0, 100);
        param->setDefault(kParamStrokeWidthDefault);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamStrokeColor);
        param->setLabel(kParamStrokeColorLabel);
        param->setHint(majorVersion >= 7 ? kParamStrokeColorHintV7 : kParamStrokeColorHint);
        param->setDefault(1., 0., 0., 1.);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamStrokeDash);
        param->setLabel(majorVersion >= 7 ? kParamStrokeDashLabelV7 : kParamStrokeDashLabel);
        param->setHint(majorVersion >= 7 ? kParamStrokeDashHintV7 : kParamStrokeDashHint);
        if (majorVersion >= 7) {
            // the pattern has 3 values
            param->setRange(0, 3);
            param->setDisplayRange(0, 3);
        } else {
            param->setRange(0, 100);
            param->setDisplayRange(0, 10);
        }
        param->setDefault(kParamStrokeDashDefault);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double3DParamDescriptor* param = desc.defineDouble3DParam(kParamStrokeDashPattern);
        param->setLabel(kParamStrokeDashPatternLabel);
        param->setHint(majorVersion >= 7 ? kParamStrokeDashPatternHintV7 : kParamStrokeDashPatternHint);
        param->setDefault(1.0, 0.0, 0.0);
        param->setAnimates(true);
        if (majorVersion < 7) {
            param->setLayoutHint(OFX::eLayoutHintDivider);
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// Arc Radius
template<unsigned int majorVersion>
static void
describeArcRadius(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamArcRadius);
        param->setLabel(kParamArcRadiusLabel);
        param->setHint(majorVersion >= 7 ? kParamArcRadiusHintV7 : kParamArcRadiusHint);
        param->setRange(0, 10000);
        param->setDisplayRange(0, 1000);
        param->setDefault(kParamArcRadiusDefault);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// Arc Angle
template<unsigned int majorVersion>
static void
describeArcAngle(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamArcAngle);
        param->setLabel(kParamArcAngleLabel);
        param->setHint(majorVersion >= 7 ? kParamArcAngleHintV7 : kParamArcAngleHint);
        param->setRange(0, 360);
        param->setDisplayRange(0, 360);
        param->setDefault(kParamArcAngleDefault);
        param->setAnimates(true);
        if (majorVersion < 7) {
            param->setLayoutHint(OFX::eLayoutHintDivider);
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// the circle and the arc
template<unsigned int majorVersion>
static void
describeLayout(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamCircleRadius);
        param->setLabel(kParamCircleRadiusLabel);
        param->setHint(majorVersion >= 7 ? kParamCircleRadiusHintV7 : kParamCircleRadiusHint);
        param->setRange(0, 10000);
        param->setDisplayRange(0, 1000);
        param->setDefault(kParamCircleRadiusDefault);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamCircleWords);
        param->setLabel(kParamCircleWordsLabel);
        param->setHint(majorVersion >= 7 ? kParamCircleWordsHintV7 : kParamCircleWordsHint);
        param->setRange(1, 1000);
        param->setDisplayRange(1, 100);
        param->setDefault(kParamCircleWordsDefault);
        param->setAnimates(true);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 7) {
        // the angle turns the arc on
        describeArcAngle<majorVersion>(desc, page, group);
        describeArcRadius<majorVersion>(desc, page, group);
    } else {
        describeArcRadius<majorVersion>(desc, page, group);
        describeArcAngle<majorVersion>(desc, page, group);
    }
}

// the scroll
template<unsigned int majorVersion>
static void
describeScroll(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, GroupParamDescriptor *group)
{
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamScrollX);
        param->setLabel(kParamScrollXLabel);
        param->setHint(majorVersion >= 7 ? kParamScrollXHintV7 : kParamScrollXHint);
        param->setRange(-10000, 10000);
        param->setDisplayRange(-4000, 4000);
        param->setDefault(kParamScrollXDefault);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamScrollY);
        param->setLabel(kParamScrollYLabel);
        param->setHint(majorVersion >= 7 ? kParamScrollYHintV7 : kParamScrollYHint);
        param->setRange(-10000, 10000);
        param->setDisplayRange(-4000, 4000);
        param->setDefault(kParamScrollYDefault);
        param->setAnimates(true);
        if (majorVersion < 7) {
            param->setLayoutHint(OFX::eLayoutHintDivider);
        }
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

// a folded group at the end of page, for version 7
static GroupParamDescriptor*
describeGroup(OFX::ImageEffectDescriptor &desc, PageParamDescriptor *page, const char* name, const char* label, const char* hint)
{
    GroupParamDescriptor *group = desc.defineGroupParam(name);
    group->setLabel(label);
    group->setHint(hint);
    group->setOpen(false);
    if (page) {
        page->addChild(*group);
    }

    return group;
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
template<unsigned int majorVersion>
void
TextFXPluginFactory<majorVersion>::describeInContext(OFX::ImageEffectDescriptor &desc, ContextEnum context)
{
    // natron?
    gHostIsNatron = (OFX::getImageEffectHostDescription()->isNatron);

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
    if (majorVersion >= 7) {
        describeAutoSize<majorVersion>(desc, page);
        describeText<majorVersion>(desc, page);
        describeColors(desc, page);
        GroupParamDescriptor *group = describeGroup(desc, page, kGroupAlignment, kGroupAlignmentLabel, kGroupAlignmentHint);
        describeWrap<majorVersion>(desc, page, group);
        describeJustify<majorVersion>(desc, page, group);
        describeAlign<majorVersion>(desc, page, group);
        describeScroll<majorVersion>(desc, page, group);
        group = describeGroup(desc, page, kGroupLayout, kGroupLayoutLabel, kGroupLayoutHint);
        describeLayout<majorVersion>(desc, page, group);
        group = describeGroup(desc, page, kGroupStroke, kGroupStrokeLabel, kGroupStrokeHint);
        describeStroke<majorVersion>(desc, page, group);
        // Natron shows each page in a tab; other hosts may show one page only, so there it is a group
        PageParamDescriptor *fontPage = page;
        group = NULL;
        if (gHostIsNatron) {
            fontPage = desc.definePageParam(kPageFont);
            fontPage->setLabel(kPageFontLabel);
            fontPage->setHint(kPageFontHint);
        } else {
            group = describeGroup(desc, page, kGroupFont, kPageFontLabel, kPageFontHint);
        }
        describeFont<majorVersion>(desc, fontPage, group);
        describeFontStyle<majorVersion>(desc, fontPage, group);
        describeSpacing<majorVersion>(desc, fontPage, group);
        describeFontRendering<majorVersion>(desc, fontPage, group);
        // the transform: a page too in Natron, a folded group elsewhere, and the overlay is shown while it is open
        const TransformPageDescriptor transform = ofxsTransformDefinePage(desc, page);
        if (transform.group) {
            transform.group->setHint(kParamTransformGroupHint kTransformHintAutoSize);
        } else {
            transform.page->setHint(kParamTransformPageHint kTransformHintAutoSize);
        }
        // how the text is placed comes first, on one line
        describeMove<majorVersion>(desc, transform.page, transform.group);
        describePosition<majorVersion>(desc, transform.page, transform.group);
        ofxsTransformDescribePageParams(desc, transform, /*oldParams=*/ true, /*hasAmount=*/ false, /*noTranslate=*/ true);
        desc.getParamDescriptor(kParamTransformCenterOld)->setHint(kParamTransformCenterHintV7);
        for (const char* name : { kParamTransformRotateOld, kParamTransformScaleOld, kParamTransformScaleUniformOld, kParamTransformSkewXOld,
                                  kParamTransformSkewYOld, kParamTransformSkewOrderOld, kParamTransformCenterOld, kParamTransformResetCenterOld,
                                  kParamTransformInteractOpen, kParamTransformInteractiveOld, kParamPositionRelative }) {
            ParamDescriptor* const param = desc.getParamDescriptor(name);
            std::string hint = param->getPropertySet().propGetString(kOfxParamPropHint);
            hint.erase(hint.find_last_not_of(". ") + 1);
            param->setHint(hint + "." kTransformHintAutoSize);
        }
    } else {
        // v6 has an Amount, which it has never used
        ofxsTransformDescribeParams(desc, page, NULL, /*isOpen=*/ true, /*oldParams=*/ true, /*hasAmount=*/ true, /*noTranslate=*/ true);
        describeMove<majorVersion>(desc, page, NULL);
        describeAutoSize<majorVersion>(desc, page);
        describePosition<majorVersion>(desc, page, NULL);
        describeText<majorVersion>(desc, page);
        describeJustify<majorVersion>(desc, page, NULL);
        describeWrap<majorVersion>(desc, page, NULL);
        describeAlign<majorVersion>(desc, page, NULL);
        describeFont<majorVersion>(desc, page, NULL);
        describeColors(desc, page);
        describeSpacing<majorVersion>(desc, page, NULL);
        describeFontRendering<majorVersion>(desc, page, NULL);
        describeFontStyle<majorVersion>(desc, page, NULL);
        describeStroke<majorVersion>(desc, page, NULL);
        describeLayout<majorVersion>(desc, page, NULL);
        describeScroll<majorVersion>(desc, page, NULL);
    }
    // range
    if (context == eContextGeneral) {
        Int2DParamDescriptor *param = desc.defineInt2DParam(kParamGeneratorRange);
        param->setLabel(kParamGeneratorRangeLabel);
        param->setHint(kParamGeneratorRangeHint);
        param->setDefault(1, 1);
        param->setDimensionLabels("min", "max");
        param->setAnimates(false); // can not animate, because it defines the time domain
        if (page) {
            page->addChild(*param);
        }
    }
}

/** @brief The create instance function, the plugin must return an object derived from the \ref OFX::ImageEffect class */
template<unsigned int majorVersion>
ImageEffect*
TextFXPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle, ContextEnum /*context*/)
{
    return new TextFXPlugin(handle, /*v7=*/ majorVersion >= 7);
}

// Each version is its own factory class: two versions sharing one class would share its uid.
static TextFXPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
static TextFXPluginFactory<kPluginVersionMajorV6> p6(kPluginIdentifier, kPluginVersionMinorV6);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p6)
