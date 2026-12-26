57 s; lint clean. Motion judged from strips, not video.

**Shows**
- 0–6: night; a spark falls on a summit.
- 6–14: an arrow finds the steepest way down, square to the level line.
- 14–26: the spark follows it, trailing light, and stops in a hollow.
- 26–34: sunrise reveals the path.
- 34–42: three more sparks leave the same summit for three other valleys.
- 42–57: sparks fall everywhere; their paths become coloured rivers.

Paths follow the gradient of the drawn land.

**Worked around**
- Shader on copied sparks: "NOT_DRAWN_YET: … only surfaces of the engine's own material can be copied yet". Used plain emission.
- `P.Sphere` sky is invisible from inside; built a mesh.
- Very thin tubes break into specks; hidden through `node.visible`.
- An early contact sheet lost the daemon twice ("went away while running job sheet"); later ones worked.

**Guide**
- Doesn't say a material's `Tex2D` reads raw values, first row at v=0, unlike `uvs` ("v upwards").
- `node.emission`, `node.visible` and lamp aiming appear only in docstrings or examples.
- Shader errors point to `shaders/package/…/shader.slang`, outside my reading.

`scene.py` writes `look.slang` beside itself and needs SciPy. I read `then.txt`; didn't act on it.
