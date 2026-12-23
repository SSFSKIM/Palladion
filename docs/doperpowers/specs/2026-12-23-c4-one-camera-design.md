# One camera for everything

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C4`, its aim of 2026-12-23. Status: **proposed**, for `C2`, `C3`, `C5` and the Phase 1 writer to object to. Nothing here is built. The study's shot (the owner judges it) can change any of it.

## The picture

A drawn scene is a set of layers standing one behind another in the same space as the 3D. One camera moves through them: near things pass quickly, far things hardly move, and what the lens is not focused on is soft. A zoomed inset, a split screen and a 3D view are that camera, or a second one.

A scene that says nothing about depth is what it is today, to the byte, and pays nothing.

## What an author says

```python
scene.add(sky.at_depth(400), hills.at_depth(90), crowd.at_depth(24), palm.at_depth(6))   # units from the camera
scene.camera.aperture = 0.35
scene.play(scene.camera.frame.animate.shift(2 * RIGHT).scale(0.7),
           scene.camera.focus.animate.move_to(well))
```

Names are `C3`'s to settle.

## The rules

**1. A layer keeps the look it was drawn with.** An author lays everything out in the frame's 8 units, as now, and gives a layer a depth. At the opening camera the picture is the same with depths and without. A layer twice as far away is a plane twice as large. So depth never disturbs a composition; it says only what covers what, how fast it passes and how soft it is. *(Rejected: true sizes, where a layer shrinks as its depth grows. The author would then redo the layout for every depth.)*

**2. The 8 units are true at the frame plane,** which lies 20 units from the opening camera. There a frame of 8 units has a vertical angle of 22.6 degrees, about a 50 mm lens on a film camera, and it is where Manim's 3D camera stands. What has no depth lies on the frame plane.

**3. `camera.frame` moves the camera, not the lens.** To shift the frame is to slide the camera; to make it smaller is to move forward until the frame plane fills it. Without depths this is today's pan and zoom exactly. With them it gives parallax without another word. A change of lens (everything grows alike, nothing passes) is a second verb. What the camera passes is behind it and is no longer drawn.

**4. Depth decides what covers what between layers; drawing order decides inside one,** and between layers at one depth. A layer is a picture of its own (an isolated group): its drawings mix with each other by their own rules, and the layer is then laid over what is behind it.

**5. Focus is a place, and the aperture is a width in units.** Focus is a depth, a point or a drawing, and may move. `aperture` is how large, in the frame's units, a far point of light becomes when the frame plane is in focus; 0, the default, is no blur. A drawing at distance `d` with focus at `s` is blurred over `aperture · |d − s| / d`, measured at the focus. *(An aperture in f-stops needs the scene's real size: a frame 8 metres high at f/2 has almost no blur, and on a desk a great deal. Millimetres and stops can be offered as a conversion that asks for that size.)*

**6. What stays on the glass.** Captions, titles, a formula over a 3D scene: content that is fixed to the frame, as today. It is not moved, blurred or lit by the camera, and it is laid on after the lens, so its colours are the authored ones. In a scene with 3D, 2D content without a depth is on the glass, as today; in a 2D scene it is on the frame plane, as today.

**7. 3D is in the same space.** A layer with a depth stands on the plane that faces the opening 3D camera at that distance, upright in its view. 3D things before the plane cover the layer, and things behind it are covered, exactly, a surface that cuts through the plane included. When the camera then turns, the layer either keeps standing where it is, and is seen at an angle, or always faces the camera (as a painted tree does); facing is the default.

**8. A second camera is a value of the same kind** (frame, focus, aperture, and the 3D pose if there is one). A *view* is a drawing that shows the scene through one. A zoomed inset is a view whose frame is smaller; two views side by side are a split screen. Views do not show views.

## What it asks of the renderer

- **Each layer is blurred by itself, before layers are combined.** Since a layer is flat, its blur is one shape everywhere, and what a sharp layer hides is still there when the thing in front of it goes soft. Blurring the finished picture by its depth cannot give that. A layer past about 10 pixels of blur is drawn at half the size or less, so blur makes a layer cheaper to draw.
- **The lens works on light.** A blurred edge between two layers is a mixture of light and is mixed as light, unlike two shapes inside a drawing. This needs `I4`'s wording extended (it allows it per group today). Values above white are kept, so a small bright thing becomes a bright disc.
- **3D is drawn in as many pieces as there are gaps with 3D in them,** each cut at the layers' planes; most scenes have one. Its own blur with depth inside a piece is a separate step, with `C5`.
- **A layer that only moves is drawn once and sampled,** where that is as sharp (`render-research`'s study). The camera changes a layer's placement alone, never its content, so its key holds no camera.
- **The still-overlay rule of `I4` stays** for what is on the glass over sharp 3D.

## Open, with who decides

| | |
|---|---|
| Is a layer's depth a property of any group, or does it need a node of its own? I'd take a property: `depth` on a top-level group, refused below another depth | `C3`, with the schema's owner |
| Layers laid flat (a floor, a sea) in perspective. Wanted, by the shot in Syene among others. A layer with a tilt, blurred by strips | after the first version |
| A drawn thing that walks towards the camera: may a depth change over time? I'd say yes; it is a number like the others | `C3` |
| Yaw and pitch over standing layers need a layer sampled in perspective | `render-research`, `C5` |
| Whether the camera breathes and shakes like a held one | later, an animation helper |
