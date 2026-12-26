**Shows.** Inside a grand piano, in the dark: two notes trill, and each hammer blow runs along its strings as cold light. The F major chord comes, and the camera pulls back over golden strings mirrored in the lid. The voicing is mine. `scene.py` needs `look.slang`.

**Wanted, and what stopped me**
- 88 hammers and dampers as `P.Copies` in my materials: "only surfaces of the engine's own material can be copied yet". I merged meshes.
- Lens blur in 3D: the camera's source says `aperture` "of a 3D scene ... is not built yet". Not tried.
- Glowing strings lighting wood and felt, and a mirroring lid: the guide has nothing.
- Soft corner shadows (`Light(kind="fill")`): the GPU host drew them; the CPU host's 20 s watchdog aborted every run. Removed.

**Faked or computed.** Depth of field from known planes; string light and its spill from a map; the lid's reflection from a flat plan; bloom, dust, grain, wood, felt; string vibration; all geometry.

**Still poor.** Far strings step slightly at 1:1. The reflection has no parallax. Hammers stay half hidden. Bass strings at lower left are flat.

**For the final render.** Checker: no findings. Six full-size frames with the 180° shutter rendered; an earlier run aborted on the busy CPU host, so use a GPU or quiet host. Never watched as video.

**Beyond the brief.** I read source bodies in `python/palladion/`, not only docstrings, and one wait loop printed a few lines of another session's output, unused.
