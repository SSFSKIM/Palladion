"""A rig (package.fbs Rig): a program over numbers that a scene tells it, whose numbers bend meshes and may be read by any node. And what a surface
says that is bent by one."""

from __future__ import annotations

from dataclasses import dataclass, replace
from typing import Mapping, Sequence

from palladion.expr import Expr, lift, read
from palladion.ir import schema_fb as fb

from .nodes import P, Node, ReadTarget, Surface


class Rig(Node):
    """`program`: a RigProgram's bytes. `values`: what each of its inputs is told, a number or an expression, by the input's place in the program;
    one that isn't told is at rest. `readings`: `(name, how many numbers, the inputs that reach them)`, in turn all of the program's outputs.
    `rest`: the input, one that is told, that says how far the figure is from its rest (package.fbs Rig.rest), or None."""

    KIND = fb.NodeKind.Rig
    READS = True

    def __init__(self, program: bytes, values: Mapping[int, object], readings: Sequence[tuple] = (), **kw):
        super().__init__(**kw)
        self.program = program
        self.rest: int | None = None
        self.values = {k: lift(values[k]) for k in sorted(values)}
        self.readings = tuple((str(n), int(count), tuple(sorted(waits))) for n, count, waits in readings)

    def expressions(self) -> list[Expr]:
        """What it is told."""
        return list(self.values.values())

    def reading(self, name: str) -> list[Expr]:
        """The numbers of a reading, for the property of another node."""
        at = 0
        for n, count, _ in self.readings:
            if n == name:
                return [read(ReadTarget(self, "rig_number", P.Translation, at + i, False)) for i in range(count)]
            at += count
        raise ValueError(f"the rig has no reading {name!r}: it has {', '.join(n for n, _, _ in self.readings) or 'none'}")

    def copied(self, made: Mapping[int, Node]) -> None:
        """Its values are of what they were of."""


@dataclass(frozen=True)
class Bent:
    """What bends a surface. `skin` a SkinData's bytes, `mesh` a ShapeMesh's or None where the skin divides faces, of which `slot`
    are the surface's; `part` the program's."""

    rig: Rig
    part: int
    skin: bytes
    mesh: bytes | None = None
    slot: int = 0


class BentSurface(Surface):
    """A surface that a rig bends, `bent` by what. `mesh` is how it is at rest."""

    READS = True

    def __init__(self, bent: Bent, *children, **kw):
        super().__init__(*children, **kw)
        self.bent = bent

    def copied(self, made: Mapping[int, Node]) -> None:
        """Of a copy: a rig that was copied with it bends it."""
        self.bent = replace(self.bent, rig=made.get(id(self.bent.rig), self.bent.rig))


def _kept(emitter, data: bytes) -> int:
    """The resource of some bytes, which many nodes may share."""
    r = emitter._mesh_index.get(("bytes", id(data)))
    if r is None:
        r = emitter._mesh_index["bytes", id(data)] = emitter.resource(data)
    return r


def write(emitter, n: Rig) -> tuple[int, int]:
    b = emitter.b
    program = _kept(emitter, n.program)
    told = list(n.values)
    values = emitter.expr_ref(tuple(n.values.values())) if told else None
    readings = []
    for name, count, waits in n.readings:
        s = emitter.string(name)
        w = _uints(b, [told.index(i) for i in waits if i in n.values])
        fb.RigReadingStart(b)
        fb.RigReadingAddName(b, s)
        fb.RigReadingAddCount(b, count)
        fb.RigReadingAddWaits(b, w)
        readings.append(fb.RigReadingEnd(b))
    readings = emitter.vector(fb.RigStartReadingsVector, readings)
    inputs = _uints(b, told)
    fb.RigStart(b)
    fb.RigAddProgram(b, fb.CreateResourceRef(b, program))
    fb.RigAddInputs(b, inputs)
    if values is not None:
        fb.RigAddValues(b, values)
    fb.RigAddReadings(b, readings)
    if n.rest is not None:
        fb.RigAddRest(b, n.rest)
    return n.KIND, fb.RigEnd(b)


def _uints(b, v) -> int:
    import numpy as np

    return b.CreateNumpyVector(np.asarray(v, np.uint32))


def source(emitter, n) -> tuple[int, int]:
    """A bent Surface's source."""
    b, of = emitter.b, n.bent
    mesh = None if of.mesh is None else _kept(emitter, of.mesh)
    skin = _kept(emitter, of.skin)
    fb.SkinnedMeshStart(b)
    if mesh is not None:
        fb.SkinnedMeshAddMesh(b, fb.CreateResourceRef(b, mesh))
    fb.SkinnedMeshAddSkin(b, fb.CreateResourceRef(b, skin))
    fb.SkinnedMeshAddRig(b, emitter.node_index[id(of.rig)])
    fb.SkinnedMeshAddPart(b, of.part)
    fb.SkinnedMeshAddSlot(b, of.slot)
    return fb.SurfaceSource.SkinnedMesh, fb.SkinnedMeshEnd(b)
