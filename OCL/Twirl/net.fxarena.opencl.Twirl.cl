/*
 * This file is part of openfx-arena <https://github.com/olear/openfx-arena>,
 * Copyright (C) 2015, 2016 FxArena DA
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

// CLAMP_TO_EDGE: the bicubic stencil reads up to two pixels outside the image
const sampler_t sampler = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE;

float clampRGB( float x ) {
    return x > 1.f ? 1.f
         : x < 0.f   ? 0.f
         : x;
}

// the effect's ellipse: radii radiusX, radiusY in canonical units times the Y render scale,
// its X axis rotated by angle (radians, counter-clockwise)
kernel void filter (read_only image2d_t in, write_only image2d_t out, float centerW, float centerH, float amount, float radiusX, float radiusY, float angle, float par) {

    int2 d = get_image_dim(in);
    int2 pos = (int2)(get_global_id(0),get_global_id(1));
    // the offset in those units: par is PAR * SY / SX, a pixel's width in them
    float x = (pos.x - centerW) * par;
    float y = pos.y - centerH;
    // rotate in the ellipse's frame, relative to its radii, where the ellipse is the unit
    // circle; the radii are not 0 (ofxsTransformGetScale() keeps the scale away from 0)
    float c = cos(angle);
    float s = sin(angle);
    float ex = (c*x + s*y) / radiusX;
    float ey = (-s*x + c*y) / radiusY;

    float a = amount*exp(-(ex*ex+ey*ey));
    float eu = (cos(a)*ex + sin(a)*ey) * radiusX;
    float ev = (-sin(a)*ex + cos(a)*ey) * radiusY;

    float u = (c*eu - s*ev) / par + centerW;
    float v = s*eu + c*ev + centerH;

    // Interpolation
    int2 p11 = (int2)(floor(u),floor(v));
    float dx = u-(float)p11.x;
    float dy = v-(float)p11.y;

    float4 C[4];
    float4 d0,d2,d3,a0,a1,a2,a3;

    // rows and columns p11-1..p11+2 around p11 = floor(u, v)
    for (int i = 0; i < 4; i++) {
        int row = p11.y-1+i;
        d0 = read_imagef(in,sampler,(int2)(p11.x-1,row)) - read_imagef(in,sampler,(int2)(p11.x,row));
        d2 = read_imagef(in,sampler,(int2)(p11.x+1,row)) - read_imagef(in,sampler,(int2)(p11.x,row));
        d3 = read_imagef(in,sampler,(int2)(p11.x+2,row)) - read_imagef(in,sampler,(int2)(p11.x,row));
        a0 = read_imagef(in,sampler,(int2)(p11.x,  row));
        a1 =  -1.0f/3.f*d0 + d2 - 1.0f/6.f*d3;
        a2 = 1.0f/2.f*d0 + 1.0f/2.f*d2;
        a3 = -1.0f/6.f*d0 - 1.0f/2.f*d2 + 1.0f/6.f*d3;

        C[i] = a0 + a1*dx + a2*dx*dx + a3*dx*dx*dx;
    }

    d0 = C[0]-C[1];
    d2 = C[2]-C[1];
    d3 = C[3]-C[1];
    a0 = C[1];
    a1 = -1.0f/3.f*d0 + d2 -1.0f/6.f*d3;
    a2 = 1.0f/2.f*d0 + 1.0f/2.f*d2;
    a3 = -1.0f/6.f*d0 - 1.0f/2.f*d2 + 1.0f/6.f*d3;
    float4 fp = (float4)(a0 + a1*dy + a2*dy*dy + a3*dy*dy*dy);
    fp.x = clampRGB(fp.x);
    fp.y = clampRGB(fp.y);
    fp.z = clampRGB(fp.z);
    fp.w = clampRGB(fp.w);

    write_imagef(out,(int2)(pos.x,pos.y),fp);
}

