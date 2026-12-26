**The shot.** An astronaut photographs the Moon's far side through Orion's window. She lowers the camera, focus passes from her to the Moon, and the Earth sets behind it at about 7 s.

**Wanted, and what stopped me**
- Lens blur in 3D: "camera.aperture acts on what stands in the world, and of a 3D scene it is not built yet".
- A painted Moon far behind the solids: the guide says the two can't share a scene.
- Reflections in the window glass: nothing in the guide. A painted one looked false; dropped.
- A bending neck, moving fingers: the guide refuses skeletons in model files and offers no other way.
- Skin that light enters, shining hair: nothing in the guide.
- Finer meshes, an all-round fill light: the software renderer's 20 s watchdog aborted. I cut both at once, so either may be to blame.
- The real Moon: no downloads. Mine is invented.

**Faked or computed myself** (`make/`)
- Moon (craters, lava, sunlight, shadows) and Earth.
- Woman, suit and camera, sculpted as distance fields; hair with its light baked in.
- The window shows an over-bright blue, which my shader replaces with Moon and Earth. Focus, glow and grain are shaders too.

**Still poor**
- Waxy hands, smooth face, stiff collar.
- The last second is nearly still.

**Checked:** stills, strips, lint (clean). I haven't seen it play. Motion blur: one frame only; its blue specks are fixed. `scene.py` needs `art/`, `pose.py`, `look.slang`.
