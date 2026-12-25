# Classroom through the frame loop

Run from the repository root inside `tools/env` (or on an assigned host through
`tools/on`). Each invocation takes a **new** directory. No daemon, cache or
hardware encoder is required.

```sh
cmake --preset release
cmake --build --preset release --target pld-ir pld_package_source_test pld-first-3d \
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
  refusal of a mesh larger than the budget, not image delivery.
- Lavapipe and hardware run the real view, composite, RGBA8 output and sinks.
  Each `window-{1,3}/` contains `graph.rgba` and `movie.mkv` from **the same
  readback holds**. The check compares decoded FFV1 pixels, not Matroska metadata.
  The peak is the number of live loop attempts observed at a submission,
  not a measurement of simultaneous execution on GPU cores.

The engine loads each frame's meshes before it draws the frame, and keeps them for the next window's job on the same
engine. The source describes each position again in the demand pass; it does not replay preflight descriptions.
