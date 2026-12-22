# Classroom through the frame loop

Run from the repository root inside `tools/env` (or on an assigned host through
`tools/on`). Each invocation takes a **new** directory. No daemon, cache or
hardware encoder is required.

```sh
cmake --preset release
cmake --build --preset release --target pld-ir pld_package_source_test pld-first-3d pld-source-legacy \
  ${PALLADION_BUILD_LOAD:+-- -l "$PALLADION_BUILD_LOAD"}
ctest --preset release -R '^pld_package_source_test$' --output-on-failure
python3 cpp/render/source/tests/classroom.py trace build/classroom-trace
python3 cpp/render/source/tests/classroom.py lavapipe build/classroom-cpu
python3 cpp/render/source/tests/classroom.py hardware build/classroom-gpu
```

Use the last command only on a booked native host. On Metal export
`MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 MTL_DEBUG_LAYER_ERROR_MODE=assert`
before launching. Vulkan requires the Khronos validation layer; the devices
enable synchronization validation with the shader-access heuristic. Vulkan
does not enable GPU-assisted validation; the printed shader flag is Metal's.

The default run uses four moving-camera frames starting at 146, 320×180,
two shutter steps. Add `--full-hd` for twelve frames from the same start at
1920×1080 with eight steps. Both use 4× samples, AgX, sRGB and 30 fps.

- The trace backend runs no shader and cannot produce a view's GPU pool report.
  It checks real package preparation against N1's oracle and the loop's named
  rejection of a missing mesh, not image delivery.
- Lavapipe and hardware run the real view, composite, RGBA8 output and sinks.
  Each `window-{1,3}/` contains `graph.rgba` and `movie.mkv` from **the same
  readback holds**. The check compares decoded FFV1 pixels, not Matroska metadata.
  The peak is the number of live loop attempts observed at a submission,
  not a measurement of simultaneous execution on GPU cores.
- Hardware also renders the same built package with the old delegate into
  `legacy.rgba`. A difference triggers three controls: restore the old
  composite contraction policy, the old output shader's pow-based rounding,
  and both together. Each control must agree across windows and the combined
  control must match **every** legacy byte. Only then can a difference of
  one code in RGB (never alpha) be attributed to these choices.
  The report gives actual minus reference, per-frame counts and bounds,
  and maximum and mean absolute errors per channel over all pixels.

The preloaded store (`palladion/render/source/meshes.h`, the one the daemon uses)
is not a streaming policy. Every mesh referenced anywhere in the requested interval
must fit together and be published before adding the job. The test subtracts the
device's actual charge from its resident limit and forbids additional loads. The source describes each
position again in the demand pass; it does not replay preflight descriptions.

## Every scene, beside today's renderer

`draws.py OUT` builds every C11 shot and every scene of `examples/SUPPORTED`, draws each whole through the loop and
through today's renderer (640×360 and one shutter step unless told otherwise), and prints how many of them the loop
draws, naming each it refuses or draws differently. `--scenes` picks some of them, `--steps 8` arms the shutter. It
needs a GPU and the `palladiond` and tools of this checkout's release build, and times nothing.

```sh
cmake --build --preset release
tools/measure python3 cpp/render/source/tests/draws.py build/draws
```
