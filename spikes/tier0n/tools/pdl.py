"""PDL v1 reader/writer (Python), copied from spike/s1 (spikes/s1/common/pdl.py). Format: tests/reference/PDL-FORMAT.md."""
import struct
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

MOVE, LINE, QUAD, CUBIC, CLOSE = 0, 1, 2, 3, 4
NPTS = {MOVE: 1, LINE: 1, QUAD: 2, CUBIC: 3, CLOSE: 0}
DRAW, PUSH, POP = 0, 1, 2
NO_CLIP = 0xFFFFFFFF
IDENT = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


@dataclass
class Path:
    verbs: List[int]
    points: List[Tuple[float, float]]


@dataclass
class Paint:
    kind: int = 0                      # 0 solid, 1 linear, 2 radial
    rgba: Tuple[int, int, int, int] = (0, 0, 0, 255)
    geom: Tuple[float, ...] = (0,) * 6
    xform: Tuple[float, ...] = IDENT
    stops: List[Tuple[float, Tuple[int, int, int, int]]] = field(default_factory=list)
    spread: int = 0


@dataclass
class Node:
    type: int
    # DRAW
    path: int = 0
    paint: int = 0
    fill_rule: int = 0
    group: int = 0
    local: Tuple[float, ...] = IDENT
    opacity: float = 1.0
    flags: int = 0
    stroke_width: float = 0.0
    # PUSH_LAYER (uses group too)
    layer_opacity: float = 1.0
    filter: int = 0
    sigma: float = 0.0
    dx: float = 0.0
    dy: float = 0.0
    shadow_rgba: Tuple[int, int, int, int] = (0, 0, 0, 0)
    clip_path: int = NO_CLIP
    clip_rule: int = 0
    clip_local: Tuple[float, ...] = IDENT


@dataclass
class DisplayList:
    width: float = 1920.0
    height: float = 1080.0
    fps: float = 60.0
    frame_count: int = 1
    background: Tuple[int, int, int, int] = (0, 0, 0, 255)
    paths: List[Path] = field(default_factory=list)
    paints: List[Paint] = field(default_factory=list)
    nodes: List[Node] = field(default_factory=list)
    n_groups: int = 1
    # groups[f][g] = (m6, opacity)
    groups: List[List[Tuple[Tuple[float, ...], float]]] = field(default_factory=list)


def write(dl: DisplayList, filename: str) -> None:
    verbs, points, path_recs = bytearray(), [], []
    for p in dl.paths:
        vs, ps = len(verbs), len(points)
        verbs.extend(p.verbs)
        points.extend(p.points)
        assert sum(NPTS[v] for v in p.verbs) == len(p.points)
        xs = [q[0] for q in p.points] or [0.0]
        ys = [q[1] for q in p.points] or [0.0]
        path_recs.append(struct.pack('<4I4f', vs, len(p.verbs), ps, len(p.points), min(xs), min(ys), max(xs), max(ys)))
    stops, paint_recs = [], []
    for pt in dl.paints:
        ss = len(stops)
        stops.extend(pt.stops)
        paint_recs.append(struct.pack('<I4B6f6f4I', pt.kind, *pt.rgba, *pt.geom, *pt.xform, ss, len(pt.stops), pt.spread, 0))
    node_recs = []
    for n in dl.nodes:
        if n.type == DRAW:
            b = struct.pack('<5I6f f I f', DRAW, n.path, n.paint, n.fill_rule, n.group, *n.local, n.opacity, n.flags, n.stroke_width)
        elif n.type == PUSH:
            b = struct.pack('<2I f I 3f 4B 2I 6f', PUSH, n.group, n.layer_opacity, n.filter, n.sigma, n.dx, n.dy, *n.shadow_rgba,
                            n.clip_path, n.clip_rule, *n.clip_local)
        else:
            b = struct.pack('<I', POP)
        node_recs.append(b.ljust(64, b'\0'))
    groups = dl.groups or [[(IDENT, 1.0)] * dl.n_groups for _ in range(dl.frame_count)]
    assert len(groups) == dl.frame_count and all(len(g) == dl.n_groups for g in groups)
    out = bytearray()
    out += b'PDL1' + struct.pack('<I2fIf8I4BI', 1, dl.width, dl.height, dl.frame_count, dl.fps, len(verbs), len(points),
                                 len(dl.paths), len(stops), len(dl.paints), len(dl.nodes), dl.n_groups, 0, *dl.background, 0)
    assert len(out) == 64
    out += verbs + b'\0' * (-len(verbs) % 4)
    out += b''.join(struct.pack('<2f', *q) for q in points)
    out += b''.join(path_recs)
    out += b''.join(struct.pack('<f4B', o, *c) for o, c in stops)
    out += b''.join(paint_recs)
    out += b''.join(node_recs)
    for fr in groups:
        for m, op in fr:
            out += struct.pack('<7f', *m, op)
    with open(filename, 'wb') as f:
        f.write(out)


def read(filename: str) -> DisplayList:
    data = open(filename, 'rb').read()
    assert data[:4] == b'PDL1'
    (ver, w, h, fc, fps, nv, npt, npath, ns, npaint, nn, ng, _fl, br, bg, bb, ba, _r) = struct.unpack_from('<I2fIf8I4BI', data, 4)
    assert ver == 1
    off = 64
    verbs = list(data[off:off + nv]); off += nv + (-nv % 4)
    pts = list(struct.unpack_from(f'<{2 * npt}f', data, off)); off += 8 * npt
    points = list(zip(pts[0::2], pts[1::2]))
    paths = []
    for _ in range(npath):
        vs, vc, ps, pc, *_bb = struct.unpack_from('<4I4f', data, off); off += 32
        paths.append(Path(verbs[vs:vs + vc], points[ps:ps + pc]))
    stops = []
    for _ in range(ns):
        o, *c = struct.unpack_from('<f4B', data, off); off += 8
        stops.append((o, tuple(c)))
    paints = []
    for _ in range(npaint):
        v = struct.unpack_from('<I4B6f6f4I', data, off); off += 72
        paints.append(Paint(v[0], tuple(v[1:5]), tuple(v[5:11]), tuple(v[11:17]), stops[v[17]:v[17] + v[18]], v[19]))
    nodes = []
    for _ in range(nn):
        t = struct.unpack_from('<I', data, off)[0]
        if t == DRAW:
            v = struct.unpack_from('<5I6f f I f', data, off)
            nodes.append(Node(DRAW, path=v[1], paint=v[2], fill_rule=v[3], group=v[4], local=tuple(v[5:11]), opacity=v[11],
                              flags=v[12], stroke_width=v[13]))
        elif t == PUSH:
            v = struct.unpack_from('<2I f I 3f 4B 2I 6f', data, off)
            nodes.append(Node(PUSH, group=v[1], layer_opacity=v[2], filter=v[3], sigma=v[4], dx=v[5], dy=v[6],
                              shadow_rgba=tuple(v[7:11]), clip_path=v[11], clip_rule=v[12], clip_local=tuple(v[13:19])))
        else:
            nodes.append(Node(POP))
        off += 64
    groups = []
    for _ in range(fc):
        fr = []
        for _ in range(ng):
            v = struct.unpack_from('<7f', data, off); off += 28
            fr.append((tuple(v[:6]), v[6]))
        groups.append(fr)
    assert off == len(data), 'size mismatch'
    return DisplayList(w, h, fps, fc, (br, bg, bb, ba), paths, paints, nodes, ng, groups)
