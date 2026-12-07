"""PDL v1 writer and reader. The format is ../PDL-FORMAT.md.

`DisplayList` is the builder the fixture generators use. Its rules are those of the builder
that wrote `S1`'s fixture files, so the generators reproduce those files byte for byte:
every draw gets its own path record, identical paints are stored once (in order of first
use), group 0 is the identity, and all geometry is rounded to float32 once, when a point
enters a path.
"""
import struct
from dataclasses import dataclass, field

MOVE, LINE, QUAD, CUBIC, CLOSE = 0, 1, 2, 3, 4
NPTS = {MOVE: 1, LINE: 1, QUAD: 2, CUBIC: 3, CLOSE: 0}
DRAW, PUSH, POP = 0, 1, 2
NO_CLIP = 0xFFFFFFFF
IDENT = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def f32(x):
    """x rounded to the nearest float32, as a Python float."""
    return struct.unpack('<f', struct.pack('<f', x))[0]


def pt(x, y):
    return (f32(x), f32(y))


class Affine:
    """SVG-order affine [a b c d e f] (x' = a x + c y + e, y' = b x + d y + f), in float64."""
    __slots__ = ('m',)

    def __init__(self, m=IDENT):
        self.m = tuple(float(v) for v in m)

    @staticmethod
    def translate(x, y):
        return Affine((1.0, 0.0, 0.0, 1.0, x, y))

    @staticmethod
    def scale(s, sy=None):
        return Affine((s, 0.0, 0.0, s if sy is None else sy, 0.0, 0.0))

    @staticmethod
    def rotate_deg(deg, sin, cos):
        r = deg * (3.141592653589793 / 180.0)
        s, c = sin(r), cos(r)
        return Affine((c, s, -s, c, 0.0, 0.0))

    def mul(self, o):
        """self after o (o is applied first)."""
        a, b, c, d, e, f = self.m
        oa, ob, oc, od, oe, of = o.m
        return Affine((a * oa + c * ob, b * oa + d * ob, a * oc + c * od, b * oc + d * od,
                       a * oe + c * of + e, b * oe + d * of + f))

    @staticmethod
    def about(m, cx, cy):
        return Affine.translate(cx, cy).mul(m).mul(Affine.translate(-cx, -cy))

    def apply(self, x, y):
        a, b, c, d, e, f = self.m
        return a * x + c * y + e, b * x + d * y + f

    def f32s(self):
        return tuple(f32(v) for v in self.m)


@dataclass
class Path:
    verbs: list = field(default_factory=list)
    points: list = field(default_factory=list)  # float32-valued (x, y)

    def move_to(self, p):
        self.verbs.append(MOVE)
        self.points.append(p)

    def line_to(self, p):
        self.verbs.append(LINE)
        self.points.append(p)

    def quad_to(self, p1, p2):
        self.verbs.append(QUAD)
        self.points += [p1, p2]

    def cubic_to(self, p1, p2, p3):
        self.verbs.append(CUBIC)
        self.points += [p1, p2, p3]

    def close(self):
        self.verbs.append(CLOSE)

    def bbox(self):
        if not self.points:
            return (0.0, 0.0, 0.0, 0.0)
        xs = [p[0] for p in self.points]
        ys = [p[1] for p in self.points]
        return (min(xs), min(ys), max(xs), max(ys))


@dataclass
class Draw:
    path: int
    paint: int
    fill_rule: int
    group: int
    local: tuple
    opacity: float = 1.0
    flags: int = 0
    stroke_width: float = 0.0


class DisplayList:
    def __init__(self, width, height, fps, frame_count, background):
        assert background[3] == 255
        self.width, self.height, self.fps = f32(width), f32(height), f32(fps)
        self.frame_count = frame_count
        self.background = tuple(background)
        self.paths = []
        self.paints = []          # solid rgba tuples; the generators use solid paints only
        self._paint_ix = {}
        self.nodes = []
        self.groups = [[(IDENT, 1.0)] * frame_count]  # groups[g][f] = (f32 matrix, opacity)

    def add_group(self, fn):
        """fn(frame) -> (Affine, opacity). Returns the group index."""
        frames = []
        for fr in range(self.frame_count):
            m, op = fn(fr)
            frames.append((m.f32s(), f32(op)))
        self.groups.append(frames)
        return len(self.groups) - 1

    def draw(self, path, rgba, group, local=None, fill_rule=0, opacity=1.0):
        if not path.verbs or opacity <= 0.0:
            return
        assert sum(NPTS[v] for v in path.verbs) == len(path.points)
        self.paths.append(path)
        key = tuple(rgba)
        if key not in self._paint_ix:
            self._paint_ix[key] = len(self.paints)
            self.paints.append(key)
        local = IDENT if local is None else local
        self.nodes.append(Draw(len(self.paths) - 1, self._paint_ix[key], fill_rule, group,
                               tuple(f32(v) for v in local), f32(opacity)))

    def to_bytes(self):
        out = bytearray(b'PDL1')
        n_verbs = sum(len(p.verbs) for p in self.paths)
        n_points = sum(len(p.points) for p in self.paths)
        out += struct.pack('<I2fIf', 1, self.width, self.height, self.frame_count, self.fps)
        out += struct.pack('<8I', n_verbs, n_points, len(self.paths), 0, len(self.paints),
                           len(self.nodes), len(self.groups), 0)
        out += bytes(self.background) + struct.pack('<I', 0)
        assert len(out) == 64
        for p in self.paths:
            out += bytes(p.verbs)
        out += b'\0' * (-len(out) % 4)
        for p in self.paths:
            for x, y in p.points:
                out += struct.pack('<2f', x, y)
        vs = ps = 0
        for p in self.paths:
            out += struct.pack('<4I4f', vs, len(p.verbs), ps, len(p.points), *p.bbox())
            vs += len(p.verbs)
            ps += len(p.points)
        for rgba in self.paints:
            out += struct.pack('<I4B6f6f4I', 0, *rgba, *(0.0,) * 6, *IDENT, 0, 0, 0, 0)
        for n in self.nodes:
            rec = struct.pack('<5I6ffIf', DRAW, n.path, n.paint, n.fill_rule, n.group, *n.local,
                              n.opacity, n.flags, n.stroke_width)
            out += rec.ljust(64, b'\0')
        for fr in range(self.frame_count):
            for g in self.groups:
                m, op = g[fr]
                out += struct.pack('<7f', *m, op)
        return bytes(out)


def read_draws(data):
    """The draws of a PDL v1 file whose nodes are all DRAWs: [(verbs, points, local)], with
    points and local as float32 bit patterns. Used to extract committed glyph outlines."""
    assert data[:4] == b'PDL1'
    (_v, _w, _h, fc, _fps, nv, npt, npath, ns, npaint, nn, ng, _fl) = struct.unpack_from('<I2fIf8I', data, 4)
    off = 64
    verbs = data[off:off + nv]
    off += nv + (-nv % 4)
    pts = struct.unpack_from(f'<{2 * npt}I', data, off)
    off += 8 * npt
    paths = []
    for _ in range(npath):
        vs, vc, ps, pc = struct.unpack_from('<4I', data, off)
        off += 32
        paths.append((list(verbs[vs:vs + vc]), list(pts[2 * ps:2 * (ps + pc)])))
    off += 8 * ns + 72 * npaint
    out = []
    for _ in range(nn):
        rec = struct.unpack_from('<5I6I', data, off)
        assert rec[0] == DRAW
        out.append((paths[rec[1]][0], paths[rec[1]][1], list(rec[5:11])))
        off += 64
    return out
