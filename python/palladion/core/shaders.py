"""A shader the package brings with it, as nodes (C12 N6; package.fbs Shader, ShaderValue): what it is made from and what
it is called with. Neither draws anything of its own: a scene names the ones done to its picture (`Scene.effects`), a
surface the one it is made of (`Surface.shader`), and a shader the textures it reads. What only the shader's type says (whether an effect reads the pixels round its own, how many
numbers a texture's texel has, a sampler nobody gave) the build finds in the source and writes."""

from __future__ import annotations

from typing import NamedTuple

import numpy as np

from palladion.ir import schema_fb as fb
from palladion.ir.builder import builder

from .fields import FieldColumn
from .nodes import Node, Prop, Tracker

P = fb.PropertyId

WRAPS = {"edge": fb.TextureWrap.Clamp, "repeat": fb.TextureWrap.Repeat, "mirror": fb.TextureWrap.Mirror}
REACH_UNITS = {"frame": fb.ReachUnit.Frame, "pixels": fb.ReachUnit.Pixel}


class Sampler(NamedTuple):
    """How a texture is read between its texels and past its edges."""

    smooth: bool
    wrap_u: int
    wrap_v: int


class ShaderValue(Tracker):
    """The numbers of one field of a shader's Params, or of one row of it (`element`): a tracker of `size` numbers."""

    KIND = fb.NodeKind.ShaderValue
    value = Prop(P.ShaderElement, 4)

    def __init__(self, field: str, element: int, size: int, **kw):
        super().__init__(**kw)
        self.field, self.element, self.size = field, element, size


class Shader(Tracker):
    """The type `type_of` of `source` (pairs of a path and its text, the type's own file first), called with its
    ShaderValue children, `textures` (by field: another Shader that makes one, a Footage, a column of a SampledField, or pixels, height
    by width by 4 bytes of encoded sRGB and straight alpha) and `samplers` (by field), and `formulas` (by field: how many numbers it takes, and its outputs over them and what the field's own
    ShaderValues, `<field>.given`, give). With a `size` it makes a texture, with `material` it is
    what surfaces are made of, a painted one told apart of `lamps`, Light nodes, with `paint` what paths are painted with (PaintUse), with
    `matter` what a body is made of inside, and with `space` it draws something in space (Density); else it is done to a picture, and `value` is then its reach, where it states one, in
    `reach_unit`. A row maker reads `points` in the space of `frame` (None: the scene)."""

    KIND = fb.NodeKind.Shader
    value = Prop(P.ShaderReach, 1)

    def __init__(self, source: tuple, type_of: str, *values: ShaderValue, textures: dict | None = None,
                 samplers: dict | None = None, formulas: dict | None = None, size: tuple[int, int] | None = None, material: bool = False, paint: bool = False, space: bool = False, matter: bool = False, lamps=(),
                 reach_unit: int = fb.ReachUnit.Frame, data_row: bool = False, points: dict | None = None, frame: Node | None = None, **kw):
        super().__init__(*values, **kw)
        self.source, self.type_of = tuple(source), type_of
        self.textures, self.samplers = dict(textures or {}), dict(samplers or {})
        self.formulas = dict(formulas or {})
        self.size, self.material, self.paint, self.space, self.matter, self.reach_unit = size, material, paint, space, matter, reach_unit
        self.lamps = tuple(lamps)
        self.data_row, self.points, self.frame = data_row, dict(points or {}), frame

    def makers(self) -> list[Tracker]:
        """The nodes whose textures it reads: shaders, footage and numbers on a grid."""
        return [t.field if isinstance(t, FieldColumn) else t for t in self.textures.values() if not isinstance(t, np.ndarray)]


class Inside(Tracker):
    """What bodies are made of below their skin (package.fbs Inside): `shader`, a Shader that is a `matter`, and the shortest way,
    in metres, on which what that says changes (`finest`, 0 for the engine's own)."""

    KIND = fb.NodeKind.Inside
    NAMES = ("shader",)

    def __init__(self, shader: Shader, finest: float = 0.0, **kw):
        super().__init__(**kw)
        self.shader, self.finest = shader, float(finest)

    def makers(self) -> list[Tracker]:
        return [self.shader]


def source_bytes(files) -> bytes:
    """A ShaderSource (resources.fbs)."""
    b = builder(1024 + sum(len(text) for _, text in files))
    b.ForceDefaults(True)
    made = []
    for path, text in files:
        names = b.CreateString(path), b.CreateString(text)
        fb.ShaderFileStart(b)
        fb.ShaderFileAddPath(b, names[0])
        fb.ShaderFileAddText(b, names[1])
        made.append(fb.ShaderFileEnd(b))
    fb.ShaderSourceStartFilesVector(b, len(made))
    for o in reversed(made):
        b.PrependUOffsetTRelative(o)
    all_files = b.EndVector()
    fb.ShaderSourceStart(b)
    fb.ShaderSourceAddFiles(b, all_files)
    b.Finish(fb.ShaderSourceEnd(b))
    return bytes(b.Output())


def _refuse_drawn(scene, n: Shader) -> None:
    """Refuses a shader used as an object that draws: it would be drawn as nothing, without a word."""
    from palladion.core.scene import SceneInvalid

    what = f"{n.type_name} {n.type_of!r}"
    if n.size is None and not n.data_row and not n.material and not n.paint and not n.space and not n.matter and not any(n is e for e in scene.effects):
        raise SceneInvalid(f"{what} is done to a picture and draws nothing of its own: put it on the camera, "
                           "`scene.camera.add_effects(effect)`, in place of adding or playing it as an object", n.site)
    clip = next((c for c in n._clips if c.prop is not Shader.value), None)
    stated = next((name for name in n.stated_properties() if name not in ("value", "visible")), None)
    if clip is None and stated is None and n.parent is scene.root:
        return
    how = f"has no {clip.prop.name if clip is not None else stated}" if clip is not None or stated is not None else \
        f"is not a part of {n.parent.type_name}"
    raise SceneInvalid(f"{what} {how}: a shader is no object of the picture. Its fields are what changes, "
                       "`grade.animate.set(amount=1)`" + (
                           ", and a surface that wears it is what comes and goes" if n.material else ", and the thing that it draws is what comes and goes" if n.space else
                           ", and the shape that it paints is what comes and goes" if n.paint else
                           ", and the body that is made of it is what comes and goes" if n.matter else
                           ", and `scene.camera.add_effects` and `remove_effects` put an effect on and leave it out"), clip.site if clip is not None else n.site)


def write(emitter, n) -> tuple[int, int]:
    """The kind of a Shader, a ShaderValue or an Inside, by the scene's emitter."""
    b = emitter.b
    if isinstance(n, ShaderValue):
        field = emitter.string(n.field)
        fb.ShaderValueStart(b)
        fb.ShaderValueAddField(b, field)
        fb.ShaderValueAddElement(b, n.element)
        fb.ShaderValueAddSize(b, n.size)
        return n.KIND, fb.ShaderValueEnd(b)
    if isinstance(n, Inside):
        shader = emitter.named(n, n.shader, "is made of")
        fb.InsideStart(b)
        fb.InsideAddShader(b, shader)
        if n.finest:
            fb.InsideAddFinest(b, n.finest)
        return n.KIND, fb.InsideEnd(b)
    _refuse_drawn(emitter.s, n)
    source = emitter.resource(source_bytes(n.source))
    type_of = emitter.string(n.type_of)
    textures = []
    for name, t in n.textures.items():
        field = emitter.string(name)
        image = None
        if isinstance(t, np.ndarray):
            image = emitter.resource(emitter._flat_resource(
                fb.ImageDataStart, [(fb.ImageDataAddWidth, t.shape[1]), (fb.ImageDataAddHeight, t.shape[0]),
                                    (fb.ImageDataAddPixels, t.reshape(-1))], fb.ImageDataEnd))
        fb.ShaderTextureStart(b)
        fb.ShaderTextureAddField(b, field)
        if isinstance(t, FieldColumn):
            fb.ShaderTextureAddNode(b, emitter.node_index[id(t.field)])
            fb.ShaderTextureAddColumn(b, t.index)
        elif image is None:
            fb.ShaderTextureAddNode(b, emitter.node_index[id(t)])
        else:
            fb.ShaderTextureAddImage(b, fb.CreateResourceRef(b, image))
        textures.append(fb.ShaderTextureEnd(b))
    samplers = []
    for name, s in n.samplers.items():
        field = emitter.string(name)
        fb.ShaderSamplerStart(b)
        fb.ShaderSamplerAddField(b, field)
        fb.ShaderSamplerAddSmooth(b, s.smooth)
        fb.ShaderSamplerAddWrapU(b, s.wrap_u)
        fb.ShaderSamplerAddWrapV(b, s.wrap_v)
        samplers.append(fb.ShaderSamplerEnd(b))
    formulas = []
    for name, (takes, outputs) in n.formulas.items():
        field, ref = emitter.string(name), emitter.expr_ref(outputs)
        fb.ShaderFormulaStart(b)
        fb.ShaderFormulaAddField(b, field)
        fb.ShaderFormulaAddTakes(b, takes)
        fb.ShaderFormulaAddFormula(b, ref)
        formulas.append(fb.ShaderFormulaEnd(b))
    formulas = emitter.vector(fb.ShaderStartFormulasVector, formulas) if formulas else None
    textures = emitter.vector(fb.ShaderStartTexturesVector, textures) if textures else None
    samplers = emitter.vector(fb.ShaderStartSamplersVector, samplers) if samplers else None
    lamps = None
    if n.lamps:
        fb.ShaderStartLampsVector(b, len(n.lamps))
        for lamp in reversed(n.lamps):
            if id(lamp) not in emitter.node_index:
                from palladion.core.scene import SceneInvalid
                raise SceneInvalid(f"{n.type_name} {n.type_of!r} names a lamp that is not in the scene: add it, `scene.add(lamp)`", n.site)
            b.PrependUint32(emitter.node_index[id(lamp)])
        lamps = b.EndVector()

    def scene_index(node: Node, what: str) -> int:
        if id(node) not in emitter.node_index:
            from palladion.core.scene import SceneInvalid
            raise SceneInvalid(f"{n.type_name} {n.type_of!r}: {what} names {node.key or node.type_name!r}, which is not in the scene", n.site)
        return emitter.node_index[id(node)]

    points = []
    for name, surface in n.points.items():
        field = emitter.string(name)
        fb.ShaderPointsStart(b)
        fb.ShaderPointsAddField(b, field)
        fb.ShaderPointsAddSurface(b, scene_index(surface, f"points[{name!r}]"))
        points.append(fb.ShaderPointsEnd(b))
    points = emitter.vector(fb.ShaderStartPointsVector, points) if points else None
    fb.ShaderStart(b)
    point = fb.ShaderPoint
    fb.ShaderAddPoint(b, point.DataRow if n.data_row else point.SurfaceMaterial if n.material else point.Paint if n.paint else
                      point.AlongRay if n.space else point.Matter if n.matter else point.FrameEffect if n.size is None else point.DataTexel)
    fb.ShaderAddSource(b, fb.CreateResourceRef(b, source))
    fb.ShaderAddTypeName(b, type_of)
    if textures is not None:
        fb.ShaderAddTextures(b, textures)
    if samplers is not None:
        fb.ShaderAddSamplers(b, samplers)
    if formulas is not None:
        fb.ShaderAddFormulas(b, formulas)
    if n.size is not None:
        fb.ShaderAddWidth(b, n.size[0])
        fb.ShaderAddHeight(b, n.size[1])
    fb.ShaderAddReachUnit(b, n.reach_unit)
    if lamps is not None:
        fb.ShaderAddLamps(b, lamps)
    if points is not None:
        fb.ShaderAddPoints(b, points)
    if n.frame is not None:
        fb.ShaderAddFrame(b, scene_index(n.frame, "frame"))
    return n.KIND, fb.ShaderEnd(b)
