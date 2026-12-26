"""Turns, matrices and Blender's own conventions for them, for many moments at once: every array begins with the moments.
A matrix is applied to columns; `M[..., :, i]` is its i-th axis."""
from .tape import V, block, np

ORDERS = {o: tuple("XYZ".index(c) for c in o) for o in ("XYZ", "XZY", "YXZ", "YZX", "ZXY", "ZYX")}
EPS = 1e-300


def eye(n, k=4):
    return np.broadcast_to(np.eye(k), (n, k, k)).copy()


@block("Unit", (3,), 3)
def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), EPS)


def unit(v, other=None):
    if isinstance(v, V) and v.shape == (1, 3):
        return _unit(v) if other is None else np.where(np.linalg.norm(v, axis=-1, keepdims=True) > 0, _unit(v), other)
    n = np.linalg.norm(v, axis=-1, keepdims=True)
    out = v / np.maximum(n, EPS)
    return out if other is None else np.where(n > 0, out, other)


@block("About", ("option", 1), "turn")
def about(axis: int, a):
    c, s, M = np.cos(a), np.sin(a), eye(len(a), 3)
    i, j = (axis + 1) % 3, (axis + 2) % 3
    M[:, i, i], M[:, j, j], M[:, j, i], M[:, i, j] = c, c, s, -s
    return M


@block("FromEuler", (3, "option"), "turn")
def from_euler(e, order="XYZ"):
    """The first letter's turn is done first."""
    i, j, k = ORDERS[order]
    return about(k, e[:, k]) @ about(j, e[:, j]) @ about(i, e[:, i])


def two_eulers(R, order="XYZ"):
    """The two sets of angles in half a turn that give a rotation."""
    i, j, k = ORDERS[order]
    odd = (j - i) % 3 != 1
    cy = np.hypot(R[:, i, i], R[:, j, i])
    a, b = np.zeros((len(R), 3)), np.zeros((len(R), 3))
    ok = cy > 16 * 1.19e-7
    a[:, i], a[:, j], a[:, k] = np.arctan2(R[:, k, j], R[:, k, k]), np.arctan2(-R[:, k, i], cy), np.arctan2(R[:, j, i], R[:, i, i])
    b[:, i], b[:, j], b[:, k] = np.arctan2(-R[:, k, j], -R[:, k, k]), np.arctan2(-R[:, k, i], -cy), np.arctan2(-R[:, j, i], -R[:, i, i])
    flat = np.zeros_like(a)
    flat[:, i], flat[:, j] = np.arctan2(-R[:, j, k], R[:, j, j]), np.arctan2(-R[:, k, i], cy)
    if odd:
        a, b = -a, -b
        flat = -flat
    return np.where(ok[:, None], a, flat), np.where(ok[:, None], b, flat)


@block("ToEuler", ("turn", "option"), 3)
def to_euler(M, order="XYZ"):
    a, b = two_eulers(straight(M[:, :3, :3]), order)
    return np.where((np.abs(a).sum(1) > np.abs(b).sum(1))[:, None], b, a)


@block("Near", (3, 3), 3)
def near(e, old):
    """The same turn with angles near those of another."""
    turn = 2 * np.pi
    e = e.copy()
    d = e - old
    e = np.where(d > 5.1, e - np.floor(d / turn + .5) * turn, np.where(d < -5.1, e + np.floor(-d / turn + .5) * turn, e))
    d, o = e - old, [(1, 2), (2, 0), (0, 1)]
    small = np.stack([(np.abs(d[:, j]) < 1.6) & (np.abs(d[:, k]) < 1.6) for j, k in o], 1)
    return np.where((d > 3.2) & small, e - turn, np.where((d < -3.2) & small, e + turn, e))


@block("ToNearEuler", ("turn", 3, "option"), 3)
def to_near_euler(M, old, order="XYZ"):
    a, b = two_eulers(straight(M[:, :3, :3]), order)
    a, b = near(a, old), near(b, old)
    return np.where((np.abs(a - old).sum(1) > np.abs(b - old).sum(1))[:, None], b, a)


@block("FromQuat", (4,), "turn")
def from_quat(q):
    """w, x, y, z; made of length 1."""
    w, x, y, z = unit(q, np.array([1., 0, 0, 0])).T
    return np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
                     2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)], 1).reshape(-1, 3, 3)


@block("ToQuat", ("turn",), 4)
def to_quat(M):
    """Of a matrix without scale: the one with w not below 0."""
    R = straight(M[:, :3, :3])
    R = np.where((np.linalg.det(R) < 0)[:, None, None], -R, R)
    m = lambda i, j: R[:, i, j]  # noqa: E731
    t = np.stack([m(0, 0) + m(1, 1) + m(2, 2), m(0, 0) - m(1, 1) - m(2, 2), m(1, 1) - m(0, 0) - m(2, 2), m(2, 2) - m(0, 0) - m(1, 1)], 1)
    q = np.stack([np.stack([1 + t[:, 0], m(2, 1) - m(1, 2), m(0, 2) - m(2, 0), m(1, 0) - m(0, 1)], 1), np.stack([m(2, 1) - m(1, 2), 1 + t[:, 1], m(0, 1) + m(1, 0), m(0, 2) + m(2, 0)], 1),
                  np.stack([m(0, 2) - m(2, 0), m(0, 1) + m(1, 0), 1 + t[:, 2], m(1, 2) + m(2, 1)], 1), np.stack([m(1, 0) - m(0, 1), m(0, 2) + m(2, 0), m(1, 2) + m(2, 1), 1 + t[:, 3]], 1)], 1)
    q = unit(q[np.arange(len(R)), t.argmax(1)])
    return np.where(q[:, :1] < 0, -q, q)


@block("FromAxis", (3, 1), "turn")
def from_axis(axis, a):
    c, s = np.cos(a)[:, None, None], np.sin(a)[:, None, None]
    x, y, z = axis.T
    o = np.zeros_like(x)
    K = np.stack([o, -z, y, z, o, -x, -y, x, o], 1).reshape(-1, 3, 3)
    return c * np.eye(3) + s * K + (1 - c) * axis[:, :, None] * axis[:, None, :]


@block("Straight", ("turn",), "turn")
def straight(R):
    """Each axis made of length 1."""
    return R / np.maximum(np.linalg.norm(R, axis=1, keepdims=True), EPS)


@block("Size", ("turn",), 3)
def size(M):
    """How long each axis is."""
    return np.linalg.norm(M[:, :3, :3], axis=1)


@block("Volume", ("turn",), 1)
def volume(M):
    return np.linalg.det(M[:, :3, :3])


@block("Split", ("turn",), ("turn", 3))
def _split(M):
    s, R = size(M), straight(M)
    f = np.where(np.linalg.det(R) < 0, -1., 1.)
    return R * f[:, None, None], s * f[:, None]


def split(M):
    """Place, turn and size; a mirrored one has a turn that isn't, and sizes below 0."""
    return M[:, :3, 3].copy(), *_split(M[:, :3, :3])


@block("Columns", ("turn", 3), "turn")
def columns(R, s):
    """Each axis times its own number."""
    return R * s[:, None, :]


def join(loc, R, s=None):
    M = eye(len(R))
    M[:, :3, :3] = R if s is None else columns(R, s)
    M[:, :3, 3] = loc
    return M


def aligned(A, B):
    """B within A, turns and sizes each for themselves, so that nothing shears."""
    _, Ra, sa = split(A)
    lb, Rb, sb = split(B)
    return join((A[:, :3, :3] @ lb[:, :, None])[:, :, 0] + A[:, :3, 3], Ra @ Rb, sa * sb)


def right_angles(M, axis=1, normal=True):
    """Its axes at right angles: `axis` stays, the two others share what has to be turned."""
    M = M.copy()
    M[:, :3, :3] = _right_angles(M[:, :3, :3], axis, normal)
    return M


@block("RightAngles", ("turn", "option", "option"), "turn")
def _right_angles(M, axis, normal):
    M = M.copy()
    a, b, c = (M[:, :3, (axis + k) % 3].copy() for k in range(3))
    dot = lambda x, y: (x * y).sum(1, keepdims=True)  # noqa: E731
    l1 = np.maximum(dot(a, a), EPS)
    b, c = b - a * dot(b, a) / l1, c - a * dot(c, a) / l1
    if normal:
        a = a / np.sqrt(l1)
    lb, lc = (np.linalg.norm(x, axis=1, keepdims=True) for x in (b, c))
    nb, nc = unit(b), unit(c)
    cos = np.clip(dot(nb, nc), -1, 1)
    do = (np.abs(cos) > 1e-4) & (np.abs(cos) < 1 - 1.19e-7)
    ang = np.arccos(cos)
    to = ang + (np.pi / 2 - ang) / 2
    p = unit(nb - nc * cos) * np.sin(to) + nc * np.cos(to)
    q = unit(np.cross(np.cross(p, nc), p))
    f = np.sqrt(np.maximum(np.sin(ang), 0))
    b2, c2 = (p, q) if normal else (p * lb * f, q * lc * f)
    b, c = np.where(do, b2, nb if normal else b), np.where(do, c2, nc if normal else c)
    for k, v in enumerate((a, b, c)):
        M[:, :3, (axis + k) % 3] = v
    return M


@block("Between", ("matrix", "matrix", 1), "matrix")
def between(A, B, t):
    """Some of the way from A to B: the place straight, the turn round, and what each stretches."""
    def polar(M):
        U, S, Vt = np.linalg.svd(M[:, :3, :3])
        R, P = U @ Vt, np.swapaxes(Vt, 1, 2) @ (S[:, :, None] * Vt)
        f = np.where(np.linalg.det(R) < 0, -1., 1.)[:, None, None]
        return R * f, P * f

    (Ra, Pa), (Rb, Pb) = polar(A), polar(B)
    t = np.broadcast_to(np.asarray(t, float), (len(A),))[:, None]
    M = eye(len(A))
    M[:, :3, :3] = from_quat(slerp(to_quat(Ra), to_quat(Rb), t)) @ (Pa + (Pb - Pa) * t[:, :, None])
    M[:, :3, 3] = A[:, :3, 3] + (B[:, :3, 3] - A[:, :3, 3]) * t
    return M


def slerp(a, b, t):
    d = (a * b).sum(1, keepdims=True)
    b, d = np.where(d < 0, -b, b), np.abs(d)
    o = np.arccos(np.clip(d, -1, 1))
    s = np.sin(o)
    w = s > 1e-8
    s = np.where(w, s, 1)
    return np.where(w, np.sin((1 - t) * o) / s, 1 - t) * a + np.where(w, np.sin(t * o) / s, t) * b


@block("AlongY", (3, 1), "turn")
def along_y(v, roll):
    """The turn whose y axis is `v` (of length 1), with the least twist from the upright one, then turned by `roll` about it."""
    x, y, z = v.T
    th, alt = 1 + y, x * x + z * z
    far = (th > 6.1e-3) | (alt > 2.5e-4 ** 2)
    th = np.where(th <= 6.1e-3, alt * .5 + alt * alt * .125, th)
    th = np.where(far, th, 1)
    M = np.stack([1 - x * x / th, x, -x * z / th, -x, y, -z, -x * z / th, z, 1 - z * z / th], 1).reshape(-1, 3, 3)
    M = np.where(far[:, None, None], M, np.diag([-1., -1, 1]))
    return from_axis(v, roll) @ M


def roll_of(R, v):
    """How far `R` is turned about `v` from the turn that has the least twist."""
    m = np.swapaxes(along_y(v, np.zeros(len(v))), 1, 2) @ R
    return np.arctan2(m[:, 0, 2], m[:, 2, 2])
