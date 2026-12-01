/*
 * This file is part of openfx-arena <https://github.com/olear/openfx-arena>,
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

const sampler_t sampler = CLK_FILTER_NEAREST | CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE;
// the effect's ellipse: radii radiusX, radiusY in canonical units times the Y render scale,
// its X axis rotated by angle (radians, counter-clockwise)
kernel void filter(__read_only image2d_t input, __write_only image2d_t output, float centerX, float centerY, float radiusX, float radiusY, float angle, float effect, float par) {
   const int2 size = get_image_dim(input);
   int2 coord = (int2)(get_global_id(0),get_global_id(1));
   int2 center = (int2)((int)centerX,(int)centerY);
   float2 coord_center = convert_float2(coord - center);
   float strength = effect;
   // the offset in those units: par is PAR * SY / SX, a pixel's width in them
   float x = coord_center.x * par;
   float y = coord_center.y;
   // in the ellipse's frame, relative to its radii: percent is 1 on the ellipse
   float c = cos(angle);
   float s = sin(angle);
   float percent = length((float2)((c * x + s * y) / radiusX, (-s * x + c * y) / radiusY));

   // the center pixel (percent == 0) stays where it is: 1 / percent below is inf there, and
   // pow(0, e) * inf or 0 * inf gave NaN coordinates (strength < 0)
   if (percent > 0.0f && percent < 1.0f) {
         if (strength > 0.0f) {
              coord_center *= mix(1.0f, smoothstep(0.0f, 1.0f / percent, percent), strength * 0.75f);
         } else {
              coord_center *= mix(1.0f, pow(percent, 1.0f + strength * 0.75f) / percent, 1.0f - percent);
         }
    }
    coord_center += convert_float2(center);
    float4 color = read_imagef(input,sampler,convert_int2(coord_center));
    write_imagef(output,convert_int2(coord),color);
}
