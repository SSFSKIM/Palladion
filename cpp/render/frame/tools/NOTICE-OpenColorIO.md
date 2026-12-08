# Notice: OpenColorIO's code and data in the frame pipeline

`pld-ocio-views` (`pld_ocio_views.cpp`, beside this file) runs OpenColorIO 2.6.0 at build time
(pinned in `deps.lock` as the `opencolorio` entry) and writes its output into the build:

- `view_transforms.slang`: each view's function, the HLSL that OpenColorIO's GPU shader generator
  writes, with its texture and sampler declarations replaced by reads of one table;
- `ocio_views.gen.cpp`: that table (OpenColorIO's lookup-table values for the views) and each
  view's record.

Both are compiled into the frame pipeline's shaders and executable, so OpenColorIO's generated code
and data ship in the engine image. OpenColorIO is Copyright Contributors to the OpenColorIO
Project and licensed under the BSD-3-Clause licence (`LICENSE-OpenColorIO.txt` beside this file),
whose terms apply to a redistribution in binary form: the copyright notice, the conditions and the
disclaimer go with it. What changed: the generated code's texture and sampler declarations are
replaced by constants of structs that read the table (`kSlangPrelude` in `pld_ocio_views.cpp`).
OpenColorIO's library itself is linked only by `pld-ocio-views`, never by anything that renders.
