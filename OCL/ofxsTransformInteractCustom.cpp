/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-supportext <https://github.com/devernay/openfx-supportext>,
 * Copyright (C) 2013-2016 INRIA
 *
 * openfx-supportext is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-supportext is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-supportext.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * OFX TransformInteractCustom.
 *
 * Based on ofxTransformInteract from openfx-supportext, modified for OCL.ofx
 *
 */

#include "ofxsTransformInteractCustom.h"

#include <memory>
#include <cmath>
#include <limits>
#include <algorithm>

#include "ofxsMatrix2D.h"
#include "ofxsTransform3x3.h"
#include "ofxsOverlayDraw.h" // OverlayDraw (OpenGL or DrawSuite), OFXS_HAVE_KEY_MODIFIERS

#define SCALE_MAX 10000.

#define CIRCLE_RADIUS_MIN 15.
#define CIRCLE_RADIUS_MAX 300.
#define POINT_SIZE 7.
#define ELLIPSE_N_POINTS 50.

namespace OFX {
/// add Transform params. page and group are optional
void
ofxsTransformDescribeParams(OFX::ImageEffectDescriptor &desc,
                            OFX::PageParamDescriptor *page,
                            OFX::GroupParamDescriptor *group,
                            bool isOpen,
                            bool oldParams,
                            bool noTranslate,
                            bool uniform,
                            double rotateDefault)
{
    // translate
    if (!noTranslate) {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(oldParams ? kParamTransformTranslateOld : kParamTransformTranslate);
        param->setLabel(kParamTransformTranslateLabel);
        //param->setDoubleType(eDoubleTypeNormalisedXY); // deprecated in OpenFX 1.2
        param->setDoubleType(eDoubleTypeXYAbsolute);
        ofxsSetDefaultCoordinateSystemNormalised(*param); // OFX 1.1 hosts: see the plug-in constructors
        //param->setDimensionLabels("x","y");
        param->setDefault(0, 0);
        param->setRange(-std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max()); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
        param->setIncrement(10.);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // rotate
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(oldParams ? kParamTransformRotateOld : kParamTransformRotate);
        param->setLabel(kParamTransformRotateLabel);
        param->setDoubleType(eDoubleTypeAngle);
        param->setDefault(rotateDefault);
        param->setRange(-std::numeric_limits<double>::max(), std::numeric_limits<double>::max()); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(-180, 180);
        param->setIncrement(0.1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // scale
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(oldParams ? kParamTransformScaleOld : kParamTransformScale);
        param->setLabel(kParamTransformScaleLabel);
        param->setDoubleType(eDoubleTypeScale);
        //param->setDimensionLabels("w","h");
        param->setDefault(1, 1);
        param->setRange(-SCALE_MAX, -SCALE_MAX, SCALE_MAX, SCALE_MAX);
        param->setDisplayRange(0.1, 0.1, 10, 10);
        param->setIncrement(0.01);
        param->setLayoutHint(OFX::eLayoutHintNoNewLine, 1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // scaleUniform
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(oldParams ? kParamTransformScaleUniformOld : kParamTransformScaleUniform);
        param->setLabel(kParamTransformScaleUniformLabel);
        param->setHint(kParamTransformScaleUniformHint);
        param->setDefault(uniform);
        param->setAnimates(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // center
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(oldParams ? kParamTransformCenterOld : kParamTransformCenter);
        param->setLabel(kParamTransformCenterLabel);
        //param->setDoubleType(eDoubleTypeNormalisedXY); // deprecated in OpenFX 1.2
        //param->setDimensionLabels("x","y");
        param->setDoubleType(eDoubleTypeXYAbsolute);
        ofxsSetDefaultCoordinateSystemNormalised(*param); // OFX 1.1 hosts: see the plug-in constructors
        param->setDefault(0.5, 0.5);
        param->setRange(-std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max()); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
        param->setIncrement(1.);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // resetcenter
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(oldParams ? kParamTransformResetCenterOld : kParamTransformResetCenter);
        param->setLabel(kParamTransformResetCenterLabel);
        param->setHint(kParamTransformResetCenterHint);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // interactOpen
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamTransformInteractCustomOpen);
        param->setLabel(kParamTransformInteractCustomOpenLabel);
        param->setHint(kParamTransformInteractCustomOpenHint);
        param->setDefault(isOpen); // open by default
        param->setIsSecret(true); // secret by default, but this can be changed for specific hosts
        param->setAnimates(false);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // interactive
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(oldParams ? kParamTransformInteractCustomiveOld : kParamTransformInteractCustomive);
        param->setLabel(kParamTransformInteractCustomiveLabel);
        param->setHint(kParamTransformInteractCustomiveHint);
        param->setDefault(true);
        param->setEvaluateOnChange(false);
        param->setLayoutHint(OFX::eLayoutHintDivider);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
} // ofxsTransformDescribeParams

////////////////////////////////////////////////////////////////////////////////
// stuff for the interact

TransformInteractCustomHelper::TransformInteractCustomHelper(OFX::ImageEffect* effect,
                                                 OFX::Interact* interact,
                                                 bool oldParams,
                                                 double circleRadius)
    : _drawState(eInActive)
    , _mouseState(eReleased)
    , _modifierStateCtrl(0)
    , _modifierStateShift(0)
    , _orientation(eOrientationAllDirections)
    , _effect(effect)
    , _interact(interact)
    , _lastMousePos()
    , _scaleUniformDrag(0)
    , _rotateDrag(0)
    , _invertedDrag(0)
    , _interactiveDrag(false)
    , _rotationBarAngle(0.)
    , _rotationBarRotate(0.)
    , _circleDragScale()
    , _circleDragDist(0.)
    , _translate(0)
    , _rotate(0)
    , _scale(0)
    , _scaleUniform(0)
    , _center(0)
    , _invert(0)
    , _interactOpen(0)
    , _interactive(0)
    , _drawMode( ofxsOverlayDrawModeForNewInteract() )
    , _circleRadius(circleRadius)
{
    assert(_effect && _interact);
    _lastMousePos.x = _lastMousePos.y = 0.;
    // NON-GENERIC
    if (oldParams) {
        if ( _effect->paramExists(kParamTransformTranslateOld) ) {
            _translate = _effect->fetchDouble2DParam(kParamTransformTranslateOld);
            assert(_translate);
        }
        _rotate = _effect->fetchDoubleParam(kParamTransformRotateOld);
        _scale = _effect->fetchDouble2DParam(kParamTransformScaleOld);
        _scaleUniform = _effect->fetchBooleanParam(kParamTransformScaleUniformOld);
        _center = _effect->fetchDouble2DParam(kParamTransformCenterOld);
        _interactive = _effect->fetchBooleanParam(kParamTransformInteractCustomiveOld);
    } else {
        if ( _effect->paramExists(kParamTransformTranslate) ) {
            _translate = _effect->fetchDouble2DParam(kParamTransformTranslate);
            assert(_translate);
        }
        _rotate = _effect->fetchDoubleParam(kParamTransformRotate);
        _scale = _effect->fetchDouble2DParam(kParamTransformScale);
        _scaleUniform = _effect->fetchBooleanParam(kParamTransformScaleUniform);
        _center = _effect->fetchDouble2DParam(kParamTransformCenter);
        _interactive = _effect->fetchBooleanParam(kParamTransformInteractCustomive);
    }
    _interactOpen = _effect->fetchBooleanParam(kParamTransformInteractCustomOpen);
    if ( _effect->paramExists(kParamTransform3x3Invert) ) {
        _invert = _effect->fetchBooleanParam(kParamTransform3x3Invert);
    }
    assert(_rotate && _scale && _scaleUniform && _center && _interactive);
    if (_translate) {
        _interact->addParamToSlaveTo(_translate);
    }
    if (_rotate) {
        _interact->addParamToSlaveTo(_rotate);
    }
    if (_scale) {
        _interact->addParamToSlaveTo(_scale);
    }
    if (_center) {
        _interact->addParamToSlaveTo(_center);
    }
    if (_invert) {
        _interact->addParamToSlaveTo(_invert);
    }
    if (!_translate) {
        _modifierStateCtrl = 1;
    }
    _centerDrag.x = _centerDrag.y = 0.;
    _translateDrag.x = _translateDrag.y = 0.;
    _centerRounded = _centerDrag;
    _translateRounded = _translateDrag;
    _scaleParamDrag.x = _scaleParamDrag.y = 0.;
}

static void
getTargetCenter(const OfxPointD &center,
                const OfxPointD &translate,
                OfxPointD *targetCenter)
{
    targetCenter->x = center.x + translate.x;
    targetCenter->y = center.y + translate.y;
}

// the caller passes pos with the rotation already undone; returns its distance to center, each
// axis divided by scale
static double
getCircleDragDist(const OFX::Point3D& pos,
                  const OfxPointD& center,
                  const OfxPointD& scale)
{
    return std::hypot( (pos.x - center.x) / scale.x, (pos.y - center.y) / scale.y );
}

static void
getTargetRadius(const OfxPointD& scale,
                const OfxPointD& pixelScale,
                double circleRadius,
                OfxPointD* targetRadius)
{
    // the circle shows the effect's radius, circleRadius * scale in canonical coordinates (the
    // kernel's radius), at any zoom. The clamp below is in screen pixels: a minimum size, and no
    // maximum, which would hide the real radius, except that when one axis is zero the other is
    // drawn at CIRCLE_RADIUS_MAX
    double meanPixelScale = (pixelScale.x + pixelScale.y) / 2.;
    targetRadius->x = scale.x * circleRadius / meanPixelScale;
    targetRadius->y = scale.y * circleRadius / meanPixelScale;
    // don't draw too small. 15 pixels is the limit
    if ( (std::fabs(targetRadius->x) < CIRCLE_RADIUS_MIN) && (std::fabs(targetRadius->y) < CIRCLE_RADIUS_MIN) ) {
        targetRadius->x = targetRadius->x >= 0 ? CIRCLE_RADIUS_MIN : -CIRCLE_RADIUS_MIN;
        targetRadius->y = targetRadius->y >= 0 ? CIRCLE_RADIUS_MIN : -CIRCLE_RADIUS_MIN;
    } else {
        if (std::fabs(targetRadius->x) < CIRCLE_RADIUS_MIN) {
            if ( (targetRadius->x == 0.) && (targetRadius->y != 0.) ) {
                targetRadius->y = targetRadius->y > 0 ? CIRCLE_RADIUS_MAX : -CIRCLE_RADIUS_MAX;
            } else {
                targetRadius->y *= std::fabs(CIRCLE_RADIUS_MIN / targetRadius->x);
            }
            targetRadius->x = targetRadius->x >= 0 ? CIRCLE_RADIUS_MIN : -CIRCLE_RADIUS_MIN;
        }
        if (std::fabs(targetRadius->y) < CIRCLE_RADIUS_MIN) {
            if ( (targetRadius->y == 0.) && (targetRadius->x != 0.) ) {
                targetRadius->x = targetRadius->x > 0 ? CIRCLE_RADIUS_MAX : -CIRCLE_RADIUS_MAX;
            } else {
                targetRadius->x *= std::fabs(CIRCLE_RADIUS_MIN / targetRadius->y);
            }
            targetRadius->y = targetRadius->y >= 0 ? CIRCLE_RADIUS_MIN : -CIRCLE_RADIUS_MIN;
        }
    }
    // the circle axes are not aligned with the images axes, so we cannot use the x and y scales separately
    targetRadius->x *= meanPixelScale;
    targetRadius->y *= meanPixelScale;
}

static void
getTargetPoints(const OfxPointD& targetCenter,
                const OfxPointD& targetRadius,
                OfxPointD *left,
                OfxPointD *bottom,
                OfxPointD *top,
                OfxPointD *right)
{
    left->x = targetCenter.x - targetRadius.x;
    left->y = targetCenter.y;
    right->x = targetCenter.x + targetRadius.x;
    right->y = targetCenter.y;
    top->x = targetCenter.x;
    top->y = targetCenter.y + targetRadius.y;
    bottom->x = targetCenter.x;
    bottom->y = targetCenter.y - targetRadius.y;
}

static void
drawSquare(OverlayDraw& d,
           const OfxRGBColourD& color,
           const OfxPointD& center,
           const OfxPointD& pixelScale,
           bool hovered,
           bool althovered,
           int l)
{
    // we are not axis-aligned
    double meanPixelScale = (pixelScale.x + pixelScale.y) / 2.;

    if (hovered) {
        if (althovered) {
            d.glColor3f(0.f * l, 1.f * l, 0.f * l);
        } else {
            d.glColor3f(1.f * l, 0.f * l, 0.f * l);
        }
    } else {
        d.glColor3f( (float)color.r * l, (float)color.g * l, (float)color.b * l );
    }
    double halfWidth = (POINT_SIZE / 2.) * meanPixelScale;
    double halfHeight = (POINT_SIZE / 2.) * meanPixelScale;
    d.glPushMatrix();
    d.glTranslated(center.x, center.y, 0.);
    d.glBegin(GL_POLYGON);
    d.glVertex2d(-halfWidth, -halfHeight);   // bottom left
    d.glVertex2d(-halfWidth, +halfHeight);   // top left
    d.glVertex2d(+halfWidth, +halfHeight);   // bottom right
    d.glVertex2d(+halfWidth, -halfHeight);   // top right
    d.glEnd();
    d.glPopMatrix();
}

static void
drawEllipse(OverlayDraw& d,
            const OfxRGBColourD& color,
            const OfxPointD& center,
            const OfxPointD& targetRadius,
            bool hovered,
            int l)
{
    if (hovered) {
        d.glColor3f(1.f * l, 0.f * l, 0.f * l);
    } else {
        d.glColor3f( (float)color.r * l, (float)color.g * l, (float)color.b * l );
    }

    d.glPushMatrix();
    //  center the oval at x_center, y_center
    d.glTranslatef( (float)center.x, (float)center.y, 0.f );
    //  draw the oval using line segments
    d.glBegin(GL_LINE_LOOP);
    // we don't need to be pixel-perfect here, it's just an interact!
    // 40 segments is enough.
    for (int i = 0; i < 40; ++i) {
        double theta = i * 2 * OFX::ofxsPi() / 40.;
        d.glVertex2d( targetRadius.x * std::cos(theta), targetRadius.y * std::sin(theta) );
    }
    d.glEnd();

    d.glPopMatrix();
}

static void
drawRotationBar(OverlayDraw& d,
                const OfxRGBColourD& color,
                const OfxPointD& pixelScale,
                double targetRadiusX,
                bool hovered,
                bool inverted,
                int l)
{
    // we are not axis-aligned
    double meanPixelScale = (pixelScale.x + pixelScale.y) / 2.;

    if (hovered) {
        d.glColor3f(1.f * l, 0.f * l, 0.f * l);
    } else {
        d.glColor3f(color.r * l, color.g * l, color.b * l);
    }

    double barExtra = 30. * meanPixelScale;
    d.glBegin(GL_LINES);
    d.glVertex2d(0., 0.);
    d.glVertex2d(0. + targetRadiusX + barExtra, 0.);
    d.glEnd();

    if (hovered) {
        double arrowCenterX = targetRadiusX + barExtra / 2.;

        ///draw an arrow slightly bended. This is an arc of circle of radius 5 in X, and 10 in Y.
        OfxPointD arrowRadius;
        arrowRadius.x = 5. * meanPixelScale;
        arrowRadius.y = 10. * meanPixelScale;

        d.glPushMatrix();
        //  center the oval at x_center, y_center
        d.glTranslatef( (float)arrowCenterX, 0.f, 0 );
        //  draw the oval using line segments
        d.glBegin(GL_LINE_STRIP);
        d.glVertex2d(0, arrowRadius.y);
        d.glVertex2d(arrowRadius.x, 0.);
        d.glVertex2d(0, -arrowRadius.y);
        d.glEnd();


        d.glBegin(GL_LINES);
        ///draw the top head
        d.glVertex2d(0., arrowRadius.y);
        d.glVertex2d(0., arrowRadius.y - 5. * meanPixelScale);

        d.glVertex2d(0., arrowRadius.y);
        d.glVertex2d(4. * meanPixelScale, arrowRadius.y - 3. * meanPixelScale); // 5^2 = 3^2+4^2

        ///draw the bottom head
        d.glVertex2d(0., -arrowRadius.y);
        d.glVertex2d(0., -arrowRadius.y + 5. * meanPixelScale);

        d.glVertex2d(0., -arrowRadius.y);
        d.glVertex2d(4. * meanPixelScale, -arrowRadius.y + 3. * meanPixelScale); // 5^2 = 3^2+4^2

        d.glEnd();

        d.glPopMatrix();
    }
    if (inverted) {
        double arrowXPosition = targetRadiusX + barExtra * 1.5;
        double arrowXHalfSize = 10 * meanPixelScale;
        double arrowHeadOffsetX = 3 * meanPixelScale;
        double arrowHeadOffsetY = 3 * meanPixelScale;

        d.glPushMatrix();
        d.glTranslatef( (float)arrowXPosition, 0, 0 );

        d.glBegin(GL_LINES);
        ///draw the central bar
        d.glVertex2d(-arrowXHalfSize, 0.);
        d.glVertex2d(+arrowXHalfSize, 0.);

        ///left triangle
        d.glVertex2d(-arrowXHalfSize, 0.);
        d.glVertex2d(-arrowXHalfSize + arrowHeadOffsetX, arrowHeadOffsetY);

        d.glVertex2d(-arrowXHalfSize, 0.);
        d.glVertex2d(-arrowXHalfSize + arrowHeadOffsetX, -arrowHeadOffsetY);

        ///right triangle
        d.glVertex2d(+arrowXHalfSize, 0.);
        d.glVertex2d(+arrowXHalfSize - arrowHeadOffsetX, arrowHeadOffsetY);

        d.glVertex2d(+arrowXHalfSize, 0.);
        d.glVertex2d(+arrowXHalfSize - arrowHeadOffsetX, -arrowHeadOffsetY);
        d.glEnd();

        d.glRotated(90., 0., 0., 1.);

        d.glBegin(GL_LINES);
        ///draw the central bar
        d.glVertex2d(-arrowXHalfSize, 0.);
        d.glVertex2d(+arrowXHalfSize, 0.);

        ///left triangle
        d.glVertex2d(-arrowXHalfSize, 0.);
        d.glVertex2d(-arrowXHalfSize + arrowHeadOffsetX, arrowHeadOffsetY);

        d.glVertex2d(-arrowXHalfSize, 0.);
        d.glVertex2d(-arrowXHalfSize + arrowHeadOffsetX, -arrowHeadOffsetY);

        ///right triangle
        d.glVertex2d(+arrowXHalfSize, 0.);
        d.glVertex2d(+arrowXHalfSize - arrowHeadOffsetX, arrowHeadOffsetY);

        d.glVertex2d(+arrowXHalfSize, 0.);
        d.glVertex2d(+arrowXHalfSize - arrowHeadOffsetX, -arrowHeadOffsetY);
        d.glEnd();

        d.glPopMatrix();
    }
} // drawRotationBar

// draw the interact
bool
TransformInteractCustomHelper::draw(const OFX::DrawArgs &args)
{
    if ( !_interactOpen->getValueAtTime(args.time) ) {
        return false;
    }

    // all drawing goes through d: OpenGL, or the DrawSuite for V2 overlays
    OverlayDraw d(args, _drawMode);
    if ( !d.canDraw() ) {
        return false; // registered as V2 but no draw context: OpenGL is not allowed
    }
    drawOverlay(d, args);

    return true;
}

void
TransformInteractCustomHelper::drawOverlay(OverlayDraw &d,
                                           const OFX::DrawArgs &args)
{
    // the OpenGL sizes (line width) are not scaled by the screen pixel ratio: pass 1, so
    // that the DrawSuite line width is 1.5 screen pixels too (the host adjusts for density)
    (void)d.overlayScreenPixelRatio(1.);

    const OfxPointD &pscale = args.pixelScale;
    const double time = args.time;
    OfxRGBColourD color = { 0.8, 0.8, 0.8 };
    _interact->getSuggestedColour(color);
    GLdouble projection[16];
    d.glGetDoublev( GL_PROJECTION_MATRIX, projection);
    GLint viewport[4];
    d.glGetIntegerv(GL_VIEWPORT, viewport);
    OfxPointD shadow; // how much to translate GL_PROJECTION to get exactly one pixel on screen
    // a degenerate projection or viewport (0) would give an infinite or NaN shadow offset: no
    // offset then (as SupportExt's TransformInteractHelper)
    const double denx = projection[0] * viewport[2];
    const double deny = projection[5] * viewport[3];
    shadow.x = (denx != 0.) ? 2. / denx : 0.;
    shadow.y = (deny != 0.) ? 2. / deny : 0.;

    OfxPointD center = { 0., 0. };
    OfxPointD translate = { 0., 0. };
    OfxPointD scaleParam = { 1., 1. };
    bool scaleUniform = false;
    double rotate = 0.;
    bool inverted = false;

    if (_mouseState == eReleased) {
        if (_center) {
            _center->getValueAtTime(time, center.x, center.y);
        }
        if (_translate) {
            _translate->getValueAtTime(time, translate.x, translate.y);
        }
        if (_scale) {
            _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
        }
        if (_scaleUniform) {
            _scaleUniform->getValueAtTime(time, scaleUniform);
        }
        if (_rotate) {
            _rotate->getValueAtTime(time, rotate);
        }
        if (_invert) {
            _invert->getValueAtTime(time, inverted);
        }
    } else {
        center = _centerDrag;
        translate = _translateDrag;
        scaleParam = _scaleParamDrag;
        scaleUniform = _scaleUniformDrag;
        rotate = _rotateDrag;
        inverted = _invertedDrag;
    }

    OfxPointD targetCenter;
    getTargetCenter(center, translate, &targetCenter);

    OfxPointD scale;
    ofxsTransformGetScale(scaleParam, scaleUniform, &scale);

    OfxPointD targetRadius;
    getTargetRadius(scale, pscale, _circleRadius, &targetRadius);

    OfxPointD left, right, bottom, top;
    getTargetPoints(targetCenter, targetRadius, &left, &bottom, &top, &right);

    //glPushAttrib(GL_ALL_ATTRIB_BITS); // caller is responsible for protecting attribs

    d.glDisable(GL_LINE_STIPPLE);
    d.glEnable(GL_LINE_SMOOTH);
    d.glDisable(GL_POINT_SMOOTH);
    d.glEnable(GL_BLEND);
    d.glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);
    d.glLineWidth(1.5f);
    d.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Draw everything twice
    // l = 0: shadow
    // l = 1: drawing
    // with the DrawSuite, no shadow (the host's job): only the drawing pass
    for (int l = d.usesDrawSuite() ? 1 : 0; l < 2; ++l) {
        // shadow (uses GL_PROJECTION)
        d.glMatrixMode(GL_PROJECTION);
        int direction = (l == 0) ? 1 : -1;
        // translate (1,-1) pixels
        if ( !d.usesDrawSuite() ) {
            d.glTranslated(direction * shadow.x, -direction * shadow.y, 0);
        }
        d.glMatrixMode(GL_MODELVIEW); // Modelview should be used on Nuke

        d.glColor3f(color.r * l, color.g * l, color.b * l);

        d.glPushMatrix();
        d.glTranslated(targetCenter.x, targetCenter.y, 0.);

        d.glRotated(rotate, 0, 0., 1.);
        drawRotationBar(d, color, pscale, targetRadius.x, _mouseState == eDraggingRotationBar || _drawState == eRotationBarHovered, inverted, l);
        //glMultMatrixd(skewMatrix);
        d.glTranslated(-targetCenter.x, -targetCenter.y, 0.);

        drawEllipse(d, color, targetCenter, targetRadius, _mouseState == eDraggingCircle || _drawState == eCircleHovered, l);

        drawSquare(d, color, targetCenter, pscale, _mouseState == eDraggingTranslation || _mouseState == eDraggingCenter || _drawState == eCenterPointHovered, ctrlDown(), l);

        d.glPopMatrix();
    }
    //glPopAttrib();
} // TransformInteractCustomHelper::drawOverlay

static bool
squareContains(const OFX::Point3D& pos,
               const OfxRectD& rect,
               double toleranceX = 0.,
               double toleranceY = 0.)
{
    return ( pos.x >= (rect.x1 - toleranceX) && pos.x < (rect.x2 + toleranceX)
             && pos.y >= (rect.y1 - toleranceY) && pos.y < (rect.y2 + toleranceY) );
}

static bool
isOnEllipseBorder(const OFX::Point3D& pos,
                  const OfxPointD& targetRadius,
                  const OfxPointD& targetCenter,
                  double epsilon = 0.1)
{
    double v = ( (pos.x - targetCenter.x) * (pos.x - targetCenter.x) / (targetRadius.x * targetRadius.x) +
                 (pos.y - targetCenter.y) * (pos.y - targetCenter.y) / (targetRadius.y * targetRadius.y) );

    if ( ( v <= (1. + epsilon) ) && ( v >= (1. - epsilon) ) ) {
        return true;
    }

    return false;
}

static bool
isOnRotationBar(const OFX::Point3D& pos,
                double targetRadiusX,
                const OfxPointD& center,
                const OfxPointD& pixelScale,
                double tolerance)
{
    // we are not axis-aligned
    double meanPixelScale = (pixelScale.x + pixelScale.y) / 2.;
    double barExtra = 30. * meanPixelScale;

    if ( ( pos.x >= (center.x - tolerance) ) && ( pos.x <= (center.x + targetRadiusX + barExtra + tolerance) ) &&
         ( pos.y >= (center.y  - tolerance) ) && ( pos.y <= (center.y + tolerance) ) ) {
        return true;
    }

    return false;
}

static OfxRectD
rectFromCenterPoint(const OfxPointD& center,
                    const OfxPointD& pixelScale)
{
    // we are not axis-aligned
    double meanPixelScale = (pixelScale.x + pixelScale.y) / 2.;
    OfxRectD ret;

    ret.x1 = center.x - (POINT_SIZE / 2.) * meanPixelScale;
    ret.x2 = center.x + (POINT_SIZE / 2.) * meanPixelScale;
    ret.y1 = center.y - (POINT_SIZE / 2.) * meanPixelScale;
    ret.y2 = center.y + (POINT_SIZE / 2.) * meanPixelScale;

    return ret;
}

// round to the closest int, 1/10 int, etc
// this make parameter editing easier
// pscale is args.pixelScale.x / args.renderScale.x;
// pscale10 is the power of 10 below pscale
static double
fround(double val,
       double pscale)
{
    if (pscale <= 0.) {
        // log10() of a scale <= 0 is -inf or NaN, and 0 * floor(val / 0) is NaN: don't round
        return val;
    }
    double pscale10 = std::pow( 10., std::floor( std::log10(pscale) ) );

    return pscale10 * std::floor(val / pscale10 + 0.5);
}

// overridden functions from OFX::Interact to do things
bool
TransformInteractCustomHelper::penMotion(const OFX::PenArgs &args)
{
    if ( !_interactOpen->getValueAtTime(args.time) ) {
        return false;
    }
    const OfxPointD &pscale = args.pixelScale;
    const double time = args.time;
    OfxPointD center = { 0., 0. };
    OfxPointD translate = { 0., 0. };
    OfxPointD scaleParam = { 1., 1. };
    bool scaleUniform = false;
    double rotate = 0.;
    bool inverted = false;

    if (_mouseState == eReleased) {
        if (_center) {
            _center->getValueAtTime(time, center.x, center.y);
        }
        if (_translate) {
            _translate->getValueAtTime(time, translate.x, translate.y);
        }
        if (_scale) {
            _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
        }
        if (_scaleUniform) {
            _scaleUniform->getValueAtTime(time, scaleUniform);
        }
        if (_rotate) {
            _rotate->getValueAtTime(time, rotate);
        }
        if (_invert) {
            _invert->getValueAtTime(time, inverted);
        }
    } else {
        center = _centerDrag;
        translate = _translateDrag;
        scaleParam = _scaleParamDrag;
        scaleUniform = _scaleUniformDrag;
        rotate = _rotateDrag;
        inverted = _invertedDrag;
    }

    // the copies of Center and Translate that the drag sets (the drag values are unrounded)
    OfxPointD centerRounded = _centerRounded;
    OfxPointD translateRounded = _translateRounded;
    bool didSomething = false;
    bool centerChanged = false;
    bool translateChanged = false;
    bool scaleChanged = false;
    bool rotateChanged = false;

    OfxPointD targetCenter;
    getTargetCenter(center, translate, &targetCenter);

    OfxPointD scale;
    ofxsTransformGetScale(scaleParam, scaleUniform, &scale);

    OfxPointD targetRadius;
    getTargetRadius(scale, pscale, _circleRadius, &targetRadius);

    OfxPointD left, right, bottom, top;
    getTargetPoints(targetCenter, targetRadius, &left, &bottom, &top, &right);

    OfxRectD centerPoint = rectFromCenterPoint(targetCenter, pscale);
    OfxRectD leftPoint = rectFromCenterPoint(left, pscale);
    OfxRectD rightPoint = rectFromCenterPoint(right, pscale);
    OfxRectD topPoint = rectFromCenterPoint(top, pscale);
    OfxRectD bottomPoint = rectFromCenterPoint(bottom, pscale);


    //double dx = args.penPosition.x - _lastMousePos.x;
    //double dy = args.penPosition.y - _lastMousePos.y;
    double rot = OFX::ofxsToRadians(rotate);
    OFX::Point3D penPos, prevPenPos, rotationPos, transformedPos, previousPos, currentPos;
    penPos.x = args.penPosition.x;
    penPos.y = args.penPosition.y;
    penPos.z = 1.;
    prevPenPos.x = _lastMousePos.x;
    prevPenPos.y = _lastMousePos.y;
    prevPenPos.z = 1.;

    OFX::Matrix3x3 rotation, transform, transformscale;
    ////for the rotation bar/translation/center dragging we dont use the same transform, we don't want to undo the rotation transform
    if ( (_mouseState != eDraggingTranslation) && (_mouseState != eDraggingCenter) ) {
        ///undo skew + rotation to the current position
        rotation = OFX::ofxsMatInverseTransformCanonical(0., 0., 1., 1., 0., 0., false, rot, targetCenter.x, targetCenter.y);
        transform = OFX::ofxsMatInverseTransformCanonical(0., 0., 1., 1., 0, 0, false, rot, targetCenter.x, targetCenter.y);
        transformscale = OFX::ofxsMatInverseTransformCanonical(0., 0., scale.x, scale.y, 0, 0, false, rot, targetCenter.x, targetCenter.y);
    } else {
        rotation = OFX::ofxsMatInverseTransformCanonical(0., 0., 1., 1., 0., 0., false, 0., targetCenter.x, targetCenter.y);
        transform = OFX::ofxsMatInverseTransformCanonical(0., 0., 1., 1., 0, 0, false, 0., targetCenter.x, targetCenter.y);
        transformscale = OFX::ofxsMatInverseTransformCanonical(0., 0., scale.x, scale.y, 0, 0, false, 0., targetCenter.x, targetCenter.y);
    }

    rotationPos = rotation * penPos;
    if (rotationPos.z != 0) {
        rotationPos.x /= rotationPos.z;
        rotationPos.y /= rotationPos.z;
    }

    transformedPos = transform * penPos;
    if (transformedPos.z != 0) {
        transformedPos.x /= transformedPos.z;
        transformedPos.y /= transformedPos.z;
    }

    previousPos = transformscale * prevPenPos;
    if (previousPos.z != 0) {
        previousPos.x /= previousPos.z;
        previousPos.y /= previousPos.z;
    }

    currentPos = transformscale * penPos;
    if (currentPos.z != 0) {
        currentPos.x /= currentPos.z;
        currentPos.y /= currentPos.z;
    }

    if (_mouseState == eReleased) {
        // we are not axis-aligned
        double meanPixelScale = (pscale.x + pscale.y) / 2.;
        double hoverTolerance = (POINT_SIZE / 2.) * meanPixelScale;
        if ( squareContains(transformedPos, centerPoint) ) {
            _drawState = eCenterPointHovered;
            didSomething = true;
        } else if ( squareContains(transformedPos, leftPoint) ) {
            _drawState = eLeftPointHovered;
            didSomething = true;
        } else if ( squareContains(transformedPos, rightPoint) ) {
            _drawState = eRightPointHovered;
            didSomething = true;
        } else if ( squareContains(transformedPos, topPoint) ) {
            _drawState = eTopPointHovered;
            didSomething = true;
        } else if ( squareContains(transformedPos, bottomPoint) ) {
            _drawState = eBottomPointHovered;
            didSomething = true;
        } else if ( isOnEllipseBorder(transformedPos, targetRadius, targetCenter) ) {
            _drawState = eCircleHovered;
            didSomething = true;
        } else if ( isOnRotationBar(rotationPos, targetRadius.x, targetCenter, pscale, hoverTolerance) ) {
            _drawState = eRotationBarHovered;
            didSomething = true;
        } else {
            _drawState = eInActive;
        }
    } else if (_mouseState == eDraggingCircle) {
        // the scale at penDown times the ratio of the pen's distances to the center, now and at
        // penDown
        if (_circleDragDist == 0.) {
            // divide-by-zero guard: the distance at penDown is 0 only if the drag started on the
            // center, which can't happen (a circle drag starts on the ellipse border, and the scale
            // is at least 0.0001); the scale stays, and the first motion away becomes the start point
            _circleDragScale = scale;
            _circleDragDist = getCircleDragDist(transformedPos, targetCenter, scale);
        } else {
            double minX, minY, maxX, maxY;
            _scale->getRange(minX, minY, maxX, maxY);
            const double distRatio = getCircleDragDist(transformedPos, targetCenter, _circleDragScale) / _circleDragDist;
            // within the scale param's range, as the other scale handles
            scale.x = (std::max)( minX, (std::min)(_circleDragScale.x * distRatio, maxX) );
            scale.y = (std::max)( minY, (std::min)(_circleDragScale.y * distRatio, maxY) );
            scaleChanged = true;
        }
    } else if ( (_mouseState == eDraggingLeftPoint) || (_mouseState == eDraggingRightPoint) ) {
        // avoid division by zero
        if (targetCenter.x != previousPos.x) {
            double minX, minY, maxX, maxY;
            _scale->getRange(minX, minY, maxX, maxY);
            const double scaleRatio = (targetCenter.x - currentPos.x) / (targetCenter.x - previousPos.x);
            OfxPointD newScale;
            newScale.x = scale.x * scaleRatio;
            newScale.x = (std::max)( minX, (std::min)(newScale.x, maxX) );
            newScale.y = scaleUniform ? newScale.x : scale.y;
            scale = newScale;
            //_scale->setValue(scale.x, scale.y);
            scaleChanged = true;
        }
    } else if ( (_mouseState == eDraggingTopPoint) || (_mouseState == eDraggingBottomPoint) ) {
        // avoid division by zero
        if (targetCenter.y != previousPos.y) {
            double minX, minY, maxX, maxY;
            _scale->getRange(minX, minY, maxX, maxY);
            const double scaleRatio = (targetCenter.y - currentPos.y) / (targetCenter.y - previousPos.y);
            OfxPointD newScale;
            newScale.y = scale.y * scaleRatio;
            newScale.y = (std::max)( minY, (std::min)(newScale.y, maxY) );
            newScale.x = scaleUniform ? newScale.y : scale.x;
            scale = newScale;
            //_scale->setValue(scale.x, scale.y);
            scaleChanged = true;
        }
    } else if (_mouseState == eDraggingTranslation) {
        double dx = args.penPosition.x - _lastMousePos.x;
        double dy = args.penPosition.y - _lastMousePos.y;

        if ( (_orientation == eOrientationNotSet) && shiftDown() ) {
            _orientation = std::abs(dx) > std::abs(dy) ? eOrientationHorizontal : eOrientationVertical;
        }

        dx = _orientation == eOrientationVertical ? 0 : dx;
        dy = _orientation == eOrientationHorizontal ? 0 : dy;
        translate.x += dx;
        translate.y += dy;
        if ( (dx != 0.) || (dy != 0.) ) {
            // round the copy that is set to the closest int, 1/10 int, etc: this makes parameter
            // editing easier
            translateRounded.x = fround(translate.x, pscale.x);
            translateRounded.y = fround(translate.y, pscale.y);
        }
        translateChanged = true;
    } else if (_mouseState == eDraggingCenter) {
        OFX::Matrix3x3 R = ofxsMatScale(1. / scale.x, 1. / scale.y) * ofxsMatRotation(rot);
        double dx = args.penPosition.x - _lastMousePos.x;
        double dy = args.penPosition.y - _lastMousePos.y;

        if ( (_orientation == eOrientationNotSet) && shiftDown() ) {
            _orientation = std::abs(dx) > std::abs(dy) ? eOrientationHorizontal : eOrientationVertical;
        }

        dx = _orientation == eOrientationVertical ? 0 : dx;
        dy = _orientation == eOrientationHorizontal ? 0 : dy;

        double dxrot, dyrot;
        if (!_translate) {
            dxrot = dx;
            dyrot = dy;
        } else {
            // if there is a _translate param (neither Bulge nor Twirl has one),
            // compensate the rotation, because the
            // interact is visualized on the transformed image
            OFX::Point3D dRot;
            dRot.x = dx;
            dRot.y = dy;
            dRot.z = 1.;
            dRot = R * dRot;
            if (dRot.z != 0) {
                dRot.x /= dRot.z;
                dRot.y /= dRot.z;
            }
            dxrot = dRot.x;
            dyrot = dRot.y;
        }
        const bool moved = (dx != 0.) || (dy != 0.);
        center.x += dxrot;
        center.y += dyrot;
        if (moved) {
            // round the copy that is set to the closest int, 1/10 int, etc: this makes parameter
            // editing easier
            centerRounded.x = fround(center.x, pscale.x);
            centerRounded.y = fround(center.y, pscale.y);
        }
        centerChanged = true;
        if (_translate) {
            // the translate that keeps the image in place: Rinv * (dxrot, dyrot) - (dxrot, dyrot)
            // for the unrounded center move, and the copy that is set also compensates the
            // rounding of the center
            OFX::Matrix3x3 Rinv;
            if ( R.inverse(&Rinv) ) {
                translate.x += dx - dxrot;
                translate.y += dy - dyrot;
                if (moved) {
                    OFX::Point3D dRot;
                    dRot.x = centerRounded.x - center.x;
                    dRot.y = centerRounded.y - center.y;
                    dRot.z = 1;
                    dRot = Rinv * dRot;
                    if (dRot.z != 0) {
                        dRot.x /= dRot.z;
                        dRot.y /= dRot.z;
                    }
                    translateRounded.x = translate.x + dRot.x - (centerRounded.x - center.x);
                    translateRounded.y = translate.y + dRot.y - (centerRounded.y - center.y);
                }
                translateChanged = true;
            }
        }
    } else if (_mouseState == eDraggingRotationBar) {
        // add the change of the pen's angle around the center since the last event, wrapped to
        // [-180, 180] degrees: a tap or a pressure-only event leaves rotate exactly unchanged
        const double angle = std::atan2(penPos.y - targetCenter.y, penPos.x - targetCenter.x);
        const double dDegrees = std::remainder(OFX::ofxsToDegrees(angle - _rotationBarAngle), 360.);
        if (dDegrees != 0.) {
            _rotationBarAngle = angle;
            _rotationBarRotate += dDegrees;
            double angledegrees = _rotationBarRotate;
            double closest90 = 90. * std::floor( (angledegrees + 45.) / 90. );
            if (std::fabs(angledegrees - closest90) < 5.) {
                // snap to closest multiple of 90.
                angledegrees = closest90;
            }
            rotate = angledegrees;
            rotateChanged = true;
        }
        // handled even if the pen didn't turn (nothing is written then)
        didSomething = true;
    } else {
        assert(false);
    }

    // With Interactive Update, write only the values that this event changed, and with them,
    // like SupportExt's TransformInteractHelper, the scale that renders (Scale.y = Scale.x with
    // Scale Uniform), even when no scale handle moved. An event that leaves the rounded values as
    // they are (e.g. a sub-pixel motion, a pressure-only event) writes nothing (no keyframe, no
    // undo step), and is still handled.
    const bool centerWrite = centerChanged && ( (centerRounded.x != _centerRounded.x) || (centerRounded.y != _centerRounded.y) );
    const bool translateWrite = translateChanged && ( (translateRounded.x != _translateRounded.x) || (translateRounded.y != _translateRounded.y) );
    const bool rotateWrite = rotateChanged && (rotate != _rotateDrag);
    const bool scaleWrite = (scaleChanged || centerWrite || translateWrite || rotateWrite) &&
                            ( (scale.x != _scaleParamDrag.x) || (scale.y != _scaleParamDrag.y) );
    const bool write = (_mouseState != eReleased) && _interactiveDrag && (centerWrite || translateWrite || scaleWrite || rotateWrite);

    bool valuesChanged = (centerChanged || translateChanged || scaleChanged || rotateChanged);

    if (write) {
        // no need to redraw overlay since it is slave to the paramaters
        ImageEffect::EditBlock eb(*_effect, "setTransform", true);
        if (centerWrite) {
            _center->setValue(centerRounded.x, centerRounded.y);
        }
        if (translateWrite) {
            _translate->setValue(translateRounded.x, translateRounded.y);
        }
        if (scaleWrite) {
            _scale->setValue(scale.x, scale.y);
        }
        if (rotateWrite) {
            _rotate->setValue(rotate);
        }
    } else if (didSomething || valuesChanged) {
        _interact->requestRedraw();
    }

    // Record the drag values only after the write: here they are also the written values
    // (SupportExt keeps a separate _tpWritten, set after a successful write). If a setValue above
    // throws, the next event starts again from the old values and the old pen position, and
    // retries the write (the rotation bar retries on its next angular motion).
    _centerDrag = center;
    _translateDrag = translate;
    _centerRounded = centerRounded;
    _translateRounded = translateRounded;
    // keep the Scale param as it is unless a scale handle changed it or it was written above: the
    // effective scale (y = x with Scale Uniform) would make penUp see a change and write it. After
    // a write, the next events compare with what was written, so the scale is written once.
    _scaleParamDrag = (scaleChanged || write) ? scale : scaleParam;
    _scaleUniformDrag = scaleUniform;
    _rotateDrag = rotate;
    _invertedDrag = inverted;
    _lastMousePos = args.penPosition;

    return didSomething || valuesChanged;
} // TransformInteractCustomHelper::penMotion

bool
TransformInteractCustomHelper::penDown(const OFX::PenArgs &args)
{
    if ( !_interactOpen->getValueAtTime(args.time) ) {
        return false;
    }
    using OFX::Matrix3x3;

    const OfxPointD &pscale = args.pixelScale;
    const double time = args.time;
    OfxPointD center = { 0., 0. };
    OfxPointD translate = { 0., 0. };
    OfxPointD scaleParam = { 1., 1. };
    bool scaleUniform = false;
    double rotate = 0.;
    bool inverted = false;

    if (_mouseState == eReleased) {
        if (_center) {
            _center->getValueAtTime(time, center.x, center.y);
        }
        if (_translate) {
            _translate->getValueAtTime(time, translate.x, translate.y);
        }
        if (_scale) {
            _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
        }
        if (_scaleUniform) {
            _scaleUniform->getValueAtTime(time, scaleUniform);
        }
        if (_rotate) {
            _rotate->getValueAtTime(time, rotate);
        }
        if (_invert) {
            _invert->getValueAtTime(time, inverted);
        }
        if (_interactive) {
            _interactive->getValueAtTime(args.time, _interactiveDrag);
        }
        // a new drag: until the pen moves, it sets the params' own values
        _centerRounded = center;
        _translateRounded = translate;
    } else {
        center = _centerDrag;
        translate = _translateDrag;
        scaleParam = _scaleParamDrag;
        scaleUniform = _scaleUniformDrag;
        rotate = _rotateDrag;
        inverted = _invertedDrag;
    }

    OfxPointD targetCenter;
    getTargetCenter(center, translate, &targetCenter);

    OfxPointD scale;
    ofxsTransformGetScale(scaleParam, scaleUniform, &scale);

    OfxPointD targetRadius;
    getTargetRadius(scale, pscale, _circleRadius, &targetRadius);

    OfxPointD left, right, bottom, top;
    getTargetPoints(targetCenter, targetRadius, &left, &bottom, &top, &right);

    OfxRectD centerPoint = rectFromCenterPoint(targetCenter, pscale);
    OfxRectD leftPoint = rectFromCenterPoint(left, pscale);
    OfxRectD rightPoint = rectFromCenterPoint(right, pscale);
    OfxRectD topPoint = rectFromCenterPoint(top, pscale);
    OfxRectD bottomPoint = rectFromCenterPoint(bottom, pscale);
    OFX::Point3D transformedPos, rotationPos;
    transformedPos.x = args.penPosition.x;
    transformedPos.y = args.penPosition.y;
    transformedPos.z = 1.;

    double rot = OFX::ofxsToRadians(rotate);

    ///now undo skew + rotation to the current position
    OFX::Matrix3x3 rotation, transform;
    rotation = OFX::ofxsMatInverseTransformCanonical(0., 0., 1., 1., 0., 0., false, rot, targetCenter.x, targetCenter.y);
    transform = OFX::ofxsMatInverseTransformCanonical(0., 0., 1., 1., 0, 0, false, rot, targetCenter.x, targetCenter.y);

    rotationPos = rotation * transformedPos;
    if (rotationPos.z != 0) {
        rotationPos.x /= rotationPos.z;
        rotationPos.y /= rotationPos.z;
    }
    transformedPos = transform * transformedPos;
    if (transformedPos.z != 0) {
        transformedPos.x /= transformedPos.z;
        transformedPos.y /= transformedPos.z;
    }

    _orientation = eOrientationAllDirections;

    double pressToleranceX = 5 * pscale.x;
    double pressToleranceY = 5 * pscale.y;
    bool didSomething = false;
    if ( squareContains(transformedPos, centerPoint, pressToleranceX, pressToleranceY) ) {
        _mouseState = ( ctrlDown() ? eDraggingCenter : eDraggingTranslation );
        if ( shiftDown() ) {
            _orientation = eOrientationNotSet;
        }
        didSomething = true;
    } else if ( squareContains(transformedPos, leftPoint, pressToleranceX, pressToleranceY) ) {
        _mouseState = eDraggingLeftPoint;
        didSomething = true;
    } else if ( squareContains(transformedPos, rightPoint, pressToleranceX, pressToleranceY) ) {
        _mouseState = eDraggingRightPoint;
        didSomething = true;
    } else if ( squareContains(transformedPos, topPoint, pressToleranceX, pressToleranceY) ) {
        _mouseState = eDraggingTopPoint;
        didSomething = true;
    } else if ( squareContains(transformedPos, bottomPoint, pressToleranceX, pressToleranceY) ) {
        _mouseState = eDraggingBottomPoint;
        didSomething = true;
    } else if ( isOnEllipseBorder(transformedPos, targetRadius, targetCenter) ) {
        if (_mouseState != eDraggingCircle) {
            // a new drag (a penDown during the drag, e.g. from a tablet, keeps its start, as
            // SupportExt's TransformInteractHelper: re-anchoring would forget a Scale clamped
            // at its range limit)
            _circleDragScale = scale;
            _circleDragDist = getCircleDragDist(transformedPos, targetCenter, scale);
        }
        _mouseState = eDraggingCircle;
        didSomething = true;
    } else if ( isOnRotationBar(rotationPos, targetRadius.x, targetCenter, pscale, pressToleranceY) ) {
        if (_mouseState != eDraggingRotationBar) {
            // a new drag (a penDown during the drag, e.g. from a tablet, keeps the unsnapped rotate)
            _rotationBarAngle = std::atan2(args.penPosition.y - targetCenter.y, args.penPosition.x - targetCenter.x);
            _rotationBarRotate = rotate;
        }
        _mouseState = eDraggingRotationBar;
        didSomething = true;
    } else {
        _mouseState = eReleased;
    }

    _lastMousePos = args.penPosition;

    _centerDrag = center;
    _translateDrag = translate;
    _scaleParamDrag = scaleParam;
    _scaleUniformDrag = scaleUniform;
    _rotateDrag = rotate;
    _invertedDrag = inverted;

    if (didSomething) {
        _interact->requestRedraw();
    }

    return didSomething;
} // TransformInteractCustomHelper::penDown

bool
TransformInteractCustomHelper::penUp(const OFX::PenArgs &args)
{
    bool ret = _mouseState != eReleased;
    // Leave the drag state when this function exits, even if the overlay was hidden during the
    // drag (the drag is abandoned, nothing is set) or a setValue below throws: otherwise the next
    // pen-down would continue this drag (e.g. the rotation bar would not re-anchor).
    struct ResetMouseState
    {
        MouseStateEnum& state;
        ~ResetMouseState() { state = eReleased; }
    } resetMouseState = { _mouseState };

    if ( !_interactOpen->getValueAtTime(args.time) ) {
        return false;
    }

    // A click, or a drag that leaves the values those of the params, writes nothing (no
    // keyframe, no undo step).
    bool changed = false;
    if ( !_interactiveDrag && (_mouseState != eReleased) ) {
        OfxPointD center = _centerRounded;
        OfxPointD translate = _translateRounded;
        OfxPointD scale = _scaleParamDrag;
        double rotate = _rotateDrag;
        if (_center) {
            _center->getValueAtTime(args.time, center.x, center.y);
        }
        if (_translate) {
            _translate->getValueAtTime(args.time, translate.x, translate.y);
        }
        if (_scale) {
            _scale->getValueAtTime(args.time, scale.x, scale.y);
        }
        if (_rotate) {
            _rotate->getValueAtTime(args.time, rotate);
        }
        changed = (center.x != _centerRounded.x) || (center.y != _centerRounded.y) ||
                  (translate.x != _translateRounded.x) || (translate.y != _translateRounded.y) ||
                  (scale.x != _scaleParamDrag.x) || (scale.y != _scaleParamDrag.y) ||
                  (rotate != _rotateDrag);
    }
    if (changed) {
        // no need to redraw overlay since it is slave to the paramaters
        ImageEffect::EditBlock eb(*_effect, "setTransform");
        if (_center) {
            _center->setValue(_centerRounded.x, _centerRounded.y);
        }
        if (_translate) {
            _translate->setValue(_translateRounded.x, _translateRounded.y);
        }
        if (_scale) {
            // like SupportExt's TransformInteractHelper, the scale that renders (Scale.y = Scale.x
            // with Scale Uniform)
            OfxPointD scale;
            ofxsTransformGetScale(_scaleParamDrag, _scaleUniformDrag, &scale);
            _scale->setValue(scale.x, scale.y);
        }
        if (_rotate) {
            _rotate->setValue(_rotateDrag);
        }
    } else if (_mouseState != eReleased) {
        _interact->requestRedraw();
    }

    _lastMousePos = args.penPosition;

    return ret;
}

// keyDown just updates the modifier state
bool
TransformInteractCustomHelper::keyDown(const OFX::KeyArgs &args)
{
    // Always process, even if interact is not open, since this concerns modifiers
    //if (!_interactOpen->getValueAtTime(args.time)) {
    //    return false;
    //}

    // Note that on the Mac:
    // cmd/apple/cloverleaf is kOfxKey_Control_L
    // ctrl is kOfxKey_Meta_L
    // alt/option is kOfxKey_Alt_L
    bool mustRedraw = false;

    // the two control keys may be pressed consecutively, be aware about this
    if ( _translate && ( (args.keySymbol == kOfxKey_Control_L) || (args.keySymbol == kOfxKey_Control_R) ) ) {
        mustRedraw = (_modifierStateCtrl == 0);
        ++_modifierStateCtrl;
    }
    if ( (args.keySymbol == kOfxKey_Shift_L) || (args.keySymbol == kOfxKey_Shift_R) ) {
        mustRedraw = (_modifierStateShift == 0);
        ++_modifierStateShift;
        if (_modifierStateShift > 0) {
            _orientation = eOrientationNotSet;
        }
    }
#ifdef OFXS_HAVE_KEY_MODIFIERS
    // the drawn state comes from Support's modifiers, which the counters may not follow (a
    // modifier pressed before the overlay got the focus): redraw on every modifier event
    if ( ( _translate && ( (args.keySymbol == kOfxKey_Control_L) || (args.keySymbol == kOfxKey_Control_R) ) ) ||
         (args.keySymbol == kOfxKey_Shift_L) || (args.keySymbol == kOfxKey_Shift_R) ) {
        mustRedraw = true;
    }
#endif
    if (mustRedraw) {
        _interact->requestRedraw();
    }
    //std::cout << std::hex << args.keySymbol << std::endl;

    // modifiers are not "caught"
    return false;
}

bool
TransformInteractCustomHelper::ctrlDown() const
{
    if (!_translate) {
        return true;
    }
#ifdef OFXS_HAVE_KEY_MODIFIERS
    return (_interact->getKeyModifiers() & kNatronOfxKeyModifierControl) != 0;
#else
    return _modifierStateCtrl > 0;
#endif
}

bool
TransformInteractCustomHelper::shiftDown() const
{
#ifdef OFXS_HAVE_KEY_MODIFIERS
    return (_interact->getKeyModifiers() & kNatronOfxKeyModifierShift) != 0;
#else
    return _modifierStateShift > 0;
#endif
}

// keyUp just updates the modifier state
bool
TransformInteractCustomHelper::keyUp(const OFX::KeyArgs &args)
{
    // Always process, even if interact is not open, since this concerns modifiers
    //if (!_interactOpen->getValueAtTime(args.time)) {
    //    return false;
    //}

    bool mustRedraw = false;

    if ( _translate && ( (args.keySymbol == kOfxKey_Control_L) || (args.keySymbol == kOfxKey_Control_R) ) ) {
        // we may have missed a keypress
        if (_modifierStateCtrl > 0) {
            --_modifierStateCtrl;
            mustRedraw = (_modifierStateCtrl == 0);
        }
    }
    if ( (args.keySymbol == kOfxKey_Shift_L) || (args.keySymbol == kOfxKey_Shift_R) ) {
        if (_modifierStateShift > 0) {
            --_modifierStateShift;
            mustRedraw = (_modifierStateShift == 0);
        }
#ifdef OFXS_HAVE_KEY_MODIFIERS
        // (the modifiers are already updated in keyUp: the other Shift key may still be down)
        if ( !shiftDown() ) {
#else
        if (_modifierStateShift == 0) {
#endif
            _orientation = eOrientationAllDirections;
        }
    }
#ifdef OFXS_HAVE_KEY_MODIFIERS
    // the drawn state comes from Support's modifiers, which the counters may not follow (a
    // modifier pressed before the overlay got the focus): redraw on every modifier event
    if ( ( _translate && ( (args.keySymbol == kOfxKey_Control_L) || (args.keySymbol == kOfxKey_Control_R) ) ) ||
         (args.keySymbol == kOfxKey_Shift_L) || (args.keySymbol == kOfxKey_Shift_R) ) {
        mustRedraw = true;
    }
#endif
    if (mustRedraw) {
        _interact->requestRedraw();
    }

    // modifiers are not "caught"
    return false;
}

/** @brief Called when the interact is loses input focus */
void
TransformInteractCustomHelper::loseFocus(const FocusArgs & /*args*/)
{
    // reset the modifiers state
    if (_translate) {
        _modifierStateCtrl = 0;
    }
    _modifierStateShift = 0;
    _interactiveDrag = false;
    _mouseState = eReleased;
    _drawState = eInActive;
}
} // namespace OFX
