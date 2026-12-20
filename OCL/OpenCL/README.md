OpenCL
======

OpenCL headers and libraries for building the plugins.

`CL/cl.hpp` (Khronos C++ bindings 1.2.4) has one local change, to keep when the header is
replaced: the six image constructors (`Image1D`, `Image1DBuffer`, `Image1DArray`, `Image2D`,
`Image2DArray`, `Image3D`) value-initialize their `cl_image_desc`
(`cl_image_desc desc = cl_image_desc();`). They set only some of its fields, and the others
(`image_depth`, `image_array_size`, `image_slice_pitch`) were passed uninitialized to `clCreateImage()`,
which pocl rejects with `CL_INVALID_VALUE`. See https://github.com/NatronGitHub/openfx-arena/pull/409.
