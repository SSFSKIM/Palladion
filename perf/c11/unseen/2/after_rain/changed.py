"""A Terraced Hillside After Rain — 42 s, 60 fps, 16:9, silent 3D shot.

Acts:
  0–10 s  Close aftermath: low oblique glide along flooded middle terraces beside
          dripping bamboo spouts, expanding concentric ripples, mossy fieldstone
          walls and the rain shelter's warm amber lantern beneath a cool sky.
 10–21 s  First sunbreak: sweeping climb past the rain-slick stone stairway,
          timber-and-slate shelter and gnarled pine as low golden sunlight rakes
          across the wet stone and ignites the mirror pools.
 21–33 s  Amphitheater reveal: wide crane ascent unveiling nine curved flooded
          terraces, drifting valley mist and layered distant mountain ridges.
 33–42 s  Post-rain clarity: poised high panorama settling into golden-blue stillness.
"""

import math
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

TAU = 2.0 * math.pi
DURATION = 42.0
CX, CY = 0.0, -14.5  # amphitheater valley bowl center

# Low raking cross-light from front-right (~22 deg elevation): rakes across the
# curved fieldstone walls, casts long diagonal shadows and glints across water.
_SUN_RAW = np.array([0.86, -0.34, 0.37], float)
SUN_DIR = tuple((_SUN_RAW / np.linalg.norm(_SUN_RAW)).tolist())


# ---------------------------------------------------------------------------
# Math & mesh helpers
# ---------------------------------------------------------------------------

def facing(back, up=(0.0, 0.0, 1.0)):
    """Quaternion (x, y, z, w) turning local +Z to `back` (lights shine along -Z)."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    up_v = np.asarray(up, float)
    if abs(float(np.dot(b, up_v))) > 0.999:
        up_v = np.array([0.0, 1.0, 0.0])
    r = np.cross(up_v, b)
    r /= np.linalg.norm(r)
    u = np.cross(b, r)
    w = math.sqrt(max(0.0, 1.0 + r[0] + u[1] + b[2])) / 2.0
    return (
        math.copysign(math.sqrt(max(0.0, 1.0 + r[0] - u[1] - b[2])) / 2.0, u[2] - b[1]),
        math.copysign(math.sqrt(max(0.0, 1.0 - r[0] + u[1] - b[2])) / 2.0, b[0] - r[2]),
        math.copysign(math.sqrt(max(0.0, 1.0 - r[0] - u[1] + b[2])) / 2.0, r[1] - u[0]),
        w,
    )


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def smoother(t, t0, t1):
    """C^2 quintic smoothstep over [t0, t1]."""
    u = X.clip((t - t0) / (t1 - t0), 0.0, 1.0)
    return u * u * u * (u * (6.0 * u - 15.0) + 10.0)


def mix(a, b, s):
    return a + (b - a) * s


def mix3(a, b, s):
    return tuple(a[i] + (b[i] - a[i]) * s for i in range(3))


def hex_to_linear(h):
    c = np.array([int(h[i:i + 2], 16) for i in (1, 3, 5)], float) / 255.0
    return tuple(np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4).tolist())


def lattice_faces(rows, cols, closed_u=False):
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(cols if closed_u else cols - 1), indexing="ij")
    a = i * cols + j
    b = i * cols + (j + 1) % cols
    c = b + cols
    d = a + cols
    return np.stack([a, b, c, a, c, d], axis=-1).reshape(-1, 3)


def join_meshes(parts):
    has_uv = len(parts[0]) == 3
    verts, faces, uvs = [], [], []
    offset = 0
    for item in parts:
        v, f = item[0], item[1]
        verts.append(np.asarray(v, float))
        faces.append(np.asarray(f, int) + offset)
        if has_uv:
            uvs.append(np.asarray(item[2], float))
        offset += len(v)
    if has_uv:
        return np.vstack(verts), np.vstack(faces), np.vstack(uvs)
    return np.vstack(verts), np.vstack(faces)


def make_tube(points, radii, sides=10, cap=True):
    p = np.asarray(points, float)
    r = np.broadcast_to(np.asarray(radii, float), (len(p),))
    d = np.gradient(p, axis=0)
    dn = np.linalg.norm(d, axis=1, keepdims=True)
    d = d / np.maximum(dn, 1e-8)
    ref = np.array([0.0, 0.0, 1.0]) if abs(d[0, 2]) < 0.9 else np.array([1.0, 0.0, 0.0])
    u = np.cross(d[0], ref)
    u /= np.linalg.norm(u)
    ang = np.arange(sides) * TAU / sides
    rings = []
    for pt, tan, rad in zip(p, d, r):
        u = u - tan * (u @ tan)
        u /= np.maximum(np.linalg.norm(u), 1e-8)
        v = np.cross(tan, u)
        rings.append(pt + rad * (np.outer(np.cos(ang), u) + np.outer(np.sin(ang), v)))
    verts = np.vstack(rings)
    faces = lattice_faces(len(p), sides, closed_u=True)
    if cap:
        n = len(verts)
        verts = np.vstack([verts, p[:1], p[-1:]])
        k = np.arange(sides)
        k1 = (k + 1) % sides
        cap0 = np.stack([np.full(sides, n), k1, k], axis=1)
        cap1 = np.stack([np.full(sides, n + 1), n - sides + k, n - sides + k1], axis=1)
        faces = np.vstack([faces, cap0, cap1])
    return verts, faces


def make_box_mesh(sx, sy, sz, center=(0.0, 0.0, 0.0), rot_z=0.0):
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    v = np.array([
        [-hx, -hy, -hz], [hx, -hy, -hz], [hx, hy, -hz], [-hx, hy, -hz],
        [-hx, -hy,  hz], [hx, -hy,  hz], [hx, hy,  hz], [-hx, hy,  hz],
    ], float)
    f = np.array([
        [0, 3, 2], [0, 2, 1],
        [4, 5, 6], [4, 6, 7],
        [0, 1, 5], [0, 5, 4],
        [2, 3, 7], [2, 7, 6],
        [0, 4, 7], [0, 7, 3],
        [1, 2, 6], [1, 6, 5],
    ], int)
    if rot_z:
        c, s = math.cos(rot_z), math.sin(rot_z)
        R = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        v = v @ R.T
    v = v + np.asarray(center, float)
    uv = np.column_stack([v[:, 0] * 0.5, v[:, 1] * 0.5 + v[:, 2] * 0.5])
    return v, f, uv


def make_slab_stone(sx, sy, sz, center, rot_z, rng, crisp=True):
    """Hand-hewn fieldstone step or stepping stone with broad flat tread and chamfered edge."""
    n = 12
    ang = np.arange(n) * TAU / n
    ca, sa = np.cos(ang), np.sin(ang)
    p_exp = 0.42 if crisp else 0.58
    rx = np.sign(ca) * (np.abs(ca) ** p_exp) * (sx * 0.5)
    ry = np.sign(sa) * (np.abs(sa) ** p_exp) * (sy * 0.5)
    jitter = 1.0 + rng.uniform(-0.04, 0.04, n)
    rx *= jitter
    ry *= jitter

    hz = sz * 0.5
    rings = [
        np.column_stack([rx * 0.99, ry * 0.99, np.full(n, -hz)]),
        np.column_stack([rx * 1.01, ry * 1.01, np.full(n,  hz * 0.45)]),
        np.column_stack([rx * 0.97, ry * 0.97, np.full(n,  hz * 0.88)]),
        np.column_stack([rx * 0.92, ry * 0.92, np.full(n,  hz + rng.uniform(-0.005, 0.005, n))]),
    ]
    top_c = np.array([[0.0, 0.0, hz - 0.003]])
    bot_c = np.array([[0.0, 0.0, -hz]])
    verts = np.vstack([*rings, top_c, bot_c])
    faces = lattice_faces(4, n, closed_u=True)
    k = np.arange(n)
    k1 = (k + 1) % n
    n_top, n_bot = 4 * n, 4 * n + 1
    cap_top = np.stack([np.full(n, n_top), 3 * n + k, 3 * n + k1], axis=1)
    cap_bot = np.stack([np.full(n, n_bot), k1, k], axis=1)
    faces = np.vstack([faces, cap_top, cap_bot])

    c, s = math.cos(rot_z), math.sin(rot_z)
    R = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
    verts = verts @ R.T + np.asarray(center, float)
    uv = np.column_stack([verts[:, 0] * 0.5, verts[:, 1] * 0.5])
    return verts, faces, uv


# ---------------------------------------------------------------------------
# Hillside contour topography (9 flooded mirror terraces + upper crest + valley)
# ---------------------------------------------------------------------------

N_TIERS = 9
Z_TIERS = np.array([0.0, 1.05, 2.15, 3.30, 4.48, 5.70, 6.95, 8.22, 9.52, 10.65], float)
THETA_MIN, THETA_MAX = -1.18, 1.18


def contour_r(theta, tier_f):
    r0 = 9.5 + 3.25 * tier_f + 0.045 * tier_f * tier_f
    w1 = 1.55 * np.sin(2.05 * theta + 0.42 + 0.15 * tier_f)
    w2 = 0.82 * np.cos(3.6 * theta - 0.55 - 0.11 * tier_f)
    w3 = 0.36 * np.sin(6.1 * theta + 1.05 + 0.22 * tier_f)
    return r0 + w1 + w2 + w3


def polar_xy(r, theta):
    return CX + r * np.sin(theta), CY + r * np.cos(theta)


def stair_theta(tier_f):
    return -0.14 + 0.052 * tier_f + 0.03 * math.sin(0.9 * tier_f)


# ---------------------------------------------------------------------------
# Build terrace meshes (walls, bunds, mirror pools, sealed upper crest & valley)
# ---------------------------------------------------------------------------

def build_terraces():
    n_arc = 148
    thetas = np.linspace(THETA_MIN, THETA_MAX, n_arc)

    wall_parts, bund_parts, water_parts = [], [], []

    # Build N_TIERS + 1 walls (0..8 for the 9 flooded terraces, plus wall 9 sealing the top crest!)
    for i in range(N_TIERS + 1):
        z_bot = Z_TIERS[i - 1] - 0.18 if i > 0 else -1.65
        z_wat = Z_TIERS[i]
        r_out = contour_r(thetas, float(i))

        x_mid, y_mid = polar_xy(r_out, thetas)
        ds = np.hypot(np.diff(x_mid), np.diff(y_mid))
        arc_s = np.concatenate([[0.0], np.cumsum(ds)])

        # 1. Battered hand-laid dry-stone retaining wall
        n_v = 7
        s_v = np.linspace(0.0, 1.0, n_v)
        w_verts = np.zeros((n_v, n_arc, 3), float)
        w_uvs = np.zeros((n_v, n_arc, 2), float)
        h_wall = (z_wat + 0.12) - z_bot
        for k, sv in enumerate(s_v):
            bulge = 0.042 * np.sin(sv * math.pi) + 0.032 * np.sin(arc_s * 1.7 + i * 2.1 + sv * 4.5)
            rk = r_out + 0.30 * sv - bulge
            xk, yk = polar_xy(rk, thetas)
            w_verts[k, :, 0] = xk
            w_verts[k, :, 1] = yk
            w_verts[k, :, 2] = z_bot + sv * h_wall
            w_uvs[k, :, 0] = arc_s
            w_uvs[k, :, 1] = sv * h_wall
        wall_parts.append((w_verts.reshape(-1, 3), lattice_faces(n_v, n_arc), w_uvs.reshape(-1, 2)))

        if i == N_TIERS:
            break

        r_in = contour_r(thetas, float(i + 1))

        # 2. Rounded mossy earthen bund
        bund_prof = [
            (0.25,  0.075, 0.00),
            (0.35,  0.145, 0.22),
            (0.50,  0.165, 0.45),
            (0.66,  0.130, 0.68),
            (0.80,  0.035, 0.88),
            (0.90, -0.10,  1.00),
        ]
        nb = len(bund_prof)
        b_verts = np.zeros((nb, n_arc, 3), float)
        b_uvs = np.zeros((nb, n_arc, 2), float)
        for k, (dr, dz, uvy) in enumerate(bund_prof):
            wobble = 0.028 * np.sin(arc_s * 1.15 + i * 1.7) + 0.015 * np.cos(arc_s * 2.8 - i * 0.9)
            xk, yk = polar_xy(r_out + dr, thetas)
            b_verts[k, :, 0] = xk
            b_verts[k, :, 1] = yk
            b_verts[k, :, 2] = z_wat + dz + wobble * (1.0 - abs(uvy - 0.45))
            b_uvs[k, :, 0] = arc_s
            b_uvs[k, :, 1] = uvy
        bund_parts.append((b_verts.reshape(-1, 3), lattice_faces(nb, n_arc), b_uvs.reshape(-1, 2)))

        # 3. Flooded mirror water basin
        nw = 9
        v_frac = np.linspace(0.0, 1.0, nw)
        p_verts = np.zeros((nw, n_arc, 3), float)
        p_uvs = np.zeros((nw, n_arc, 2), float)
        r_start = r_out + 0.76
        r_end = r_in + 0.08
        for k, vf in enumerate(v_frac):
            rk = r_start + vf * (r_end - r_start)
            xk, yk = polar_xy(rk, thetas)
            p_verts[k, :, 0] = xk
            p_verts[k, :, 1] = yk
            p_verts[k, :, 2] = z_wat
            p_uvs[k, :, 0] = arc_s
            p_uvs[k, :, 1] = vf
        water_parts.append((p_verts.reshape(-1, 3), lattice_faces(nw, n_arc), p_uvs.reshape(-1, 2)))

    # 4. Lower misty grassy valley floor below tier 0
    n_low = 14
    t_low = np.linspace(THETA_MIN - 0.38, THETA_MAX + 0.38, 110)
    r_base = contour_r(t_low, 0.0)
    l_verts = np.zeros((n_low, len(t_low), 3), float)
    l_uvs = np.zeros((n_low, len(t_low), 2), float)
    for k, f in enumerate(np.linspace(0.0, 1.0, n_low)):
        rk = np.maximum(0.4, r_base * (1.0 - 0.94 * f))
        xk, yk = polar_xy(rk, t_low)
        zk = -1.35 - 4.8 * (f ** 1.35) + 0.35 * np.sin(t_low * 3.1) * f
        l_verts[k, :, 0] = xk
        l_verts[k, :, 1] = yk
        l_verts[k, :, 2] = zk
        l_uvs[k, :, 0] = t_low * 8.0
        l_uvs[k, :, 1] = 0.25 + 0.25 * f
    bund_parts.append((l_verts.reshape(-1, 3), lattice_faces(n_low, len(t_low))[:, [0, 2, 1]], l_uvs.reshape(-1, 2)))

    # 5. Upper wooded hillside crest smoothly meeting top of wall 9 (zero gap, gentle brow!)
    n_hi = 16
    t_hi = np.linspace(THETA_MIN - 0.32, THETA_MAX + 0.32, 120)
    r_top0 = contour_r(t_hi, float(N_TIERS)) + 0.22
    u_verts = np.zeros((n_hi, len(t_hi), 3), float)
    u_uvs = np.zeros((n_hi, len(t_hi), 2), float)
    for k, f in enumerate(np.linspace(0.0, 1.0, n_hi)):
        rk = r_top0 + 22.0 * f
        xk, yk = polar_xy(rk, t_hi)
        dip = 0.58 + 0.42 * np.sin(t_hi * 1.35 + 0.25) ** 2  # lower saddle in center opening to distant mountains!
        brow = 2.5 * math.sin(f * math.pi * 0.72) * dip
        undul = (0.55 * np.sin(t_hi * 2.8 + 0.5) + 0.30 * np.cos(t_hi * 5.2 - 0.3)) * math.sin(f * math.pi)
        zk = Z_TIERS[-1] + 0.08 + brow + undul
        u_verts[k, :, 0] = xk
        u_verts[k, :, 1] = yk
        u_verts[k, :, 2] = zk
        u_uvs[k, :, 0] = t_hi * 24.0
        u_uvs[k, :, 1] = 0.18 + 0.24 * f
    bund_parts.append((u_verts.reshape(-1, 3), lattice_faces(n_hi, len(t_hi)), u_uvs.reshape(-1, 2)))

    # 6. Side wing hills
    for side in (-1.0, 1.0):
        t_wing = np.linspace(side * THETA_MAX, side * (THETA_MAX + 0.68), 22)
        if side < 0:
            t_wing = t_wing[::-1]
        r_vals = np.linspace(4.0, 60.0, 24)
        s_verts = np.zeros((len(r_vals), len(t_wing), 3), float)
        s_uvs = np.zeros((len(r_vals), len(t_wing), 2), float)
        for k, rv in enumerate(r_vals):
            tier_est = np.clip((rv - 9.5) / 3.3, -1.0, 11.0)
            base_z = -2.0 + 1.10 * np.maximum(tier_est, 0.0) - 2.2 * np.maximum(-tier_est, 0.0)
            flare = np.abs(t_wing) - THETA_MAX
            zk = base_z + 1.5 * np.sin(rv * 0.08 + side) * flare + 2.0 * flare * (rv / 60.0)
            xk, yk = polar_xy(rv, t_wing)
            s_verts[k, :, 0] = xk
            s_verts[k, :, 1] = yk
            s_verts[k, :, 2] = zk
            s_uvs[k, :, 0] = rv * 0.4
            s_uvs[k, :, 1] = 0.3
        bund_parts.append((s_verts.reshape(-1, 3), lattice_faces(len(r_vals), len(t_wing)), s_uvs.reshape(-1, 2)))

    return join_meshes(wall_parts), join_meshes(bund_parts), join_meshes(water_parts)


def build_distant_ridges():
    parts = []
    specs = [
        # (r_near, r_far, z_base, z_peak, freq1, phase1, theta_span)
        ( 76.0, 118.0,  2.0, 28.0, 3.2, 0.5, 2.05),
        (114.0, 168.0,  1.0, 46.0, 2.4, 2.3, 2.35),
        (164.0, 232.0,  0.0, 66.0, 1.9, 4.1, 2.65),
    ]
    for r0, r1, zb, zp, f1, ph, span in specs:
        nt, nr = 100, 12
        th = np.linspace(-span, span, nt)
        rf = np.linspace(0.0, 1.0, nr)
        v = np.zeros((nr, nt, 3), float)
        for k, f in enumerate(rf):
            rk = r0 + (r1 - r0) * f
            crest = math.sin(f * math.pi) ** 0.85
            valley_dip = 0.64 + 0.36 * np.sin(th * 1.4 - 0.3) ** 2
            ridge = (
                0.56
                + 0.24 * np.sin(f1 * th + ph)
                + 0.14 * np.cos(f1 * 2.1 * th - ph * 0.7)
                + 0.08 * np.sin(f1 * 4.3 * th + 1.2)
            )
            zk = zb + zp * crest * ridge * valley_dip - 4.0 * (1.0 - crest)
            xk, yk = polar_xy(rk, th)
            v[k, :, 0] = xk
            v[k, :, 1] = yk
            v[k, :, 2] = zk
        parts.append((v.reshape(-1, 3), lattice_faces(nr, nt)))
    return join_meshes(parts)


def build_sky_dome(radius=360.0):
    n_el, n_az = 26, 60
    els = np.linspace(-0.18, math.pi * 0.499, n_el)
    azs = np.linspace(0.0, TAU, n_az, endpoint=False)
    E, A = np.meshgrid(els, azs, indexing="ij")
    x = radius * np.cos(E) * np.cos(A)
    y = radius * np.cos(E) * np.sin(A)
    z = radius * np.sin(E)
    verts = np.stack([x, y, z], axis=-1).reshape(-1, 3)
    faces = lattice_faces(n_el, n_az, closed_u=True)[:, [0, 2, 1]]
    return verts, faces


# ---------------------------------------------------------------------------
# Hand-hewn fieldstone stairway climbing tiers 0..6
# ---------------------------------------------------------------------------

def build_stairway(rng):
    steps = []
    for i in range(6):
        th = stair_theta(float(i) + 0.5)
        r_out = float(contour_r(th, float(i)))
        r_in = float(contour_r(th, float(i + 1)))
        z_bot = Z_TIERS[i - 1] if i > 0 else -0.30
        z_top = Z_TIERS[i] + 0.14
        n_steps = 5
        for s in range(n_steps):
            frac = (s + 0.5) / n_steps
            rs = r_out - 0.14 + 0.56 * frac
            zs = z_bot + (z_top - z_bot) * frac
            xs, ys = polar_xy(rs, th + rng.uniform(-0.003, 0.003))
            rot = -th + rng.uniform(-0.025, 0.025)
            steps.append(make_slab_stone(
                rng.uniform(1.06, 1.18), rng.uniform(0.38, 0.44), 0.21,
                (xs, ys, zs), rot, rng, crisp=True,
            ))
        # Natural stepping stones crossing each flooded basin
        for k, f in enumerate(np.linspace(0.18, 0.86, 5)):
            rk = r_out + 0.50 + f * (r_in - r_out - 0.68)
            th_k = th + 0.016 * math.sin(k * 1.45 + i)
            xk, yk = polar_xy(rk, th_k)
            rot = -th_k + rng.uniform(-0.18, 0.18)
            steps.append(make_slab_stone(
                rng.uniform(0.64, 0.84), rng.uniform(0.42, 0.54), 0.16,
                (xk, yk, Z_TIERS[i] - 0.012), rot, rng, crisp=False,
            ))
    return join_meshes(steps)


# ---------------------------------------------------------------------------
# Bamboo water spouts & synchronized falling runoff arcs
# ---------------------------------------------------------------------------

def build_spouts_and_drips():
    spout_specs = [
        (3, -0.03, 0.58, 1.18),
        (4,  0.10, 0.62, 1.42),
        (3,  0.22, 0.54, 1.65),
        (2, -0.15, 0.56, 1.31),
        (5, -0.02, 0.58, 1.54),
        (4, -0.24, 0.55, 1.78),
    ]
    bamboo_parts, stream_parts, drip_records = [], [], []
    g = 9.8

    for tier, th, slen, period in spout_specs:
        r_edge = float(contour_r(th, float(tier)))
        z_top = Z_TIERS[tier] + 0.05
        z_pool_below = Z_TIERS[tier - 1]
        out_dir = np.array([-math.sin(th), -math.cos(th), 0.0])

        p_back = np.array([*polar_xy(r_edge + 0.68, th), z_top + 0.05])
        p_tip = p_back + out_dir * (0.68 + slen) + np.array([0.0, 0.0, -0.14])

        pts = np.linspace(p_back, p_tip, 7)
        bamboo_parts.append(make_tube(pts, 0.044, sides=10))
        for nf in (0.35, 0.72):
            pn = p_back + (p_tip - p_back) * nf
            bamboo_parts.append(make_tube([pn - out_dir * 0.014, pn + out_dir * 0.014], 0.053, sides=10))

        v_horiz = 0.72
        dz = max(p_tip[2] - z_pool_below, 0.25)
        t_hit = math.sqrt(2.0 * dz / g)
        ts = np.linspace(0.0, t_hit, 12)
        arc = np.array([
            p_tip + out_dir * (v_horiz * tau) + np.array([0.0, 0.0, -0.5 * g * tau * tau])
            for tau in ts
        ])
        r_stream = np.linspace(0.015, 0.008, len(ts))
        stream_parts.append(make_tube(arc, r_stream, sides=8, cap=False))

        hit_xy = p_tip[:2] + out_dir[:2] * (v_horiz * t_hit)
        drip_records.append({
            "origin": p_tip.copy(),
            "vel": out_dir * v_horiz,
            "t_hit": t_hit,
            "period": period,
            "hit_xy": hit_xy,
        })

    return join_meshes(bamboo_parts), join_meshes(stream_parts), drip_records


# ---------------------------------------------------------------------------
# Timber-and-slate rain shelter (terrace pavilion) on Tier 5
# ---------------------------------------------------------------------------

def build_pavilion():
    tier = 5
    th = 0.25
    r_mid = float(contour_r(th, float(tier))) + 1.50
    cx, cy = polar_xy(r_mid, th)
    z0 = Z_TIERS[tier] + 0.06
    rot = -th + 0.06
    c, s = math.cos(rot), math.sin(rot)
    R = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])

    def to_world(v, f, uv=None):
        vw = v @ R.T + np.array([cx, cy, z0])
        return (vw, f, uv) if uv is not None else (vw, f)

    wood_parts, stone_parts, roof_parts = [], [], []
    W, D, H = 2.75, 2.10, 2.22

    # Dry-stone deck platform
    stone_parts.append(to_world(*make_box_mesh(W + 0.38, D + 0.38, 0.40, (0.0, 0.0, -0.06))))

    # 4 corner stone plinths + tapered dark wet cedar posts + diagonal braces
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            px, py = sx * (W * 0.42), sy * (D * 0.40)
            stone_parts.append(to_world(*make_box_mesh(0.26, 0.26, 0.16, (px, py, 0.16))))
            wood_parts.append(to_world(*make_tube([(px, py, 0.18), (px, py, H + 0.16)], [0.078, 0.066], sides=10)))
            wood_parts.append(to_world(*make_tube(
                [(px, py, H - 0.34), (px - sx * 0.34, py, H + 0.12)], 0.036, sides=6
            )))

    # Tie beams & low wooden bench
    for sy in (-1.0, 1.0):
        wood_parts.append(to_world(*make_box_mesh(W + 0.42, 0.11, 0.13, (0.0, sy * D * 0.40, H + 0.12))[:2]))
    for sx in (-1.0, 1.0):
        wood_parts.append(to_world(*make_box_mesh(0.11, D + 0.30, 0.13, (sx * W * 0.42, 0.0, H + 0.15))[:2]))
    wood_parts.append(to_world(*make_box_mesh(W * 0.78, 0.48, 0.07, (0.0, D * 0.22, 0.56))[:2]))
    for sx in (-0.75, 0.75):
        wood_parts.append(to_world(*make_box_mesh(0.08, 0.42, 0.42, (sx, D * 0.22, 0.34))[:2]))

    # Sweeping concave wet-slate roof (with curved rafters cleanly tucked UNDERNEATH!)
    rw, rd = W * 0.74, D * 0.78
    ridge_z, eave_z = H + 1.24, H + 0.05
    nx, ny = 20, 12
    xs = np.linspace(-rw, rw, nx)
    fs = np.linspace(0.0, 1.0, ny)

    def roof_z(x_val, f_val):
        sag = -0.14 * math.sin(f_val * math.pi)
        tip = 0.16 * ((abs(x_val) / rw) ** 2.5) * (1.0 - 0.65 * f_val)
        return eave_z + (ridge_z - eave_z) * (f_val ** 1.18) + sag + tip

    for side in (-1.0, 1.0):
        for thick, flip in ((0.0, False), (0.085, True)):
            rv = np.zeros((ny, nx, 3), float)
            ruv = np.zeros((ny, nx, 2), float)
            for k, f in enumerate(fs):
                y_loc = side * rd * (1.0 - f)
                sag = -0.14 * math.sin(f * math.pi)
                z_base = eave_z + (ridge_z - eave_z) * (f ** 1.18) + sag + thick
                tip_lift = 0.16 * ((np.abs(xs) / rw) ** 2.5) * (1.0 - 0.65 * f)
                rv[k, :, 0] = xs
                rv[k, :, 1] = y_loc
                rv[k, :, 2] = z_base + tip_lift
                ruv[k, :, 0] = (xs + rw) / (2.0 * rw) * 1.4
                ruv[k, :, 1] = f
            rf = lattice_faces(ny, nx)
            if (side < 0) ^ flip:
                rf = rf[:, [0, 2, 1]]
            roof_parts.append(to_world(rv.reshape(-1, 3), rf, ruv.reshape(-1, 2)))

    # Ridge beam & curved rafters tucked cleanly 0.06 m BELOW the roof underside!
    wood_parts.append(to_world(*make_box_mesh(rw * 2.10, 0.14, 0.15, (0.0, 0.0, ridge_z + 0.09))[:2]))
    for rx in np.linspace(-rw * 0.85, rw * 0.85, 7):
        for side in (-1.0, 1.0):
            r_pts = [(rx, side * rd * (1.0 - f), roof_z(rx, f) - 0.065) for f in np.linspace(0.02, 0.98, 6)]
            wood_parts.append(to_world(*make_tube(r_pts, 0.030, sides=6)))

    # Warm hanging rain lantern beneath front-left eave
    lan_local = np.array([-W * 0.28, -D * 0.44, H - 0.26])
    lan_world = lan_local @ R.T + np.array([cx, cy, z0])
    wood_parts.append(to_world(*make_tube([lan_local + (0, 0, 0.46), lan_local + (0, 0, 0.16)], 0.010, sides=6)))
    wood_parts.append(to_world(*make_box_mesh(0.25, 0.25, 0.04, lan_local + (0, 0, 0.16))[:2]))
    wood_parts.append(to_world(*make_box_mesh(0.23, 0.23, 0.04, lan_local + (0, 0, -0.17))[:2]))
    lantern_core = to_world(*make_box_mesh(0.19, 0.19, 0.30, lan_local)[:2])

    eave_drips = []
    for ex in (-rw * 0.72, rw * 0.55):
        ep = np.array([ex, -rd * 0.98, eave_z - 0.02]) @ R.T + np.array([cx, cy, z0])
        eave_drips.append(ep)

    return join_meshes(wood_parts), join_meshes(stone_parts), join_meshes(roof_parts), lantern_core, eave_drips, lan_world


# ---------------------------------------------------------------------------
# Hero gnarled hillside pines — organic clustered rosette cloud-pads!
# ---------------------------------------------------------------------------

def make_rosette_tuft(center, rx, ry, rz, rng, n_u=11, n_v=7):
    """Organic irregular botanical tuft (bumpy flattened dome)."""
    us = np.linspace(0.0, TAU, n_u, endpoint=False)
    vs = np.linspace(-math.pi * 0.46, math.pi * 0.46, n_v)
    V, U = np.meshgrid(vs, us, indexing="ij")
    ph1, ph2, ph3 = rng.uniform(0, TAU, 3)
    bump = (
        1.0
        + 0.28 * np.sin(3.0 * U + ph1) * np.cos(V)
        + 0.20 * np.cos(5.0 * U - ph2) * np.cos(V)
        + 0.14 * np.sin(2.0 * V + ph3)
    )
    z_shape = np.where(np.sin(V) < 0, 0.55 * np.sin(V), np.sin(V))
    x = center[0] + rx * bump * np.cos(V) * np.cos(U)
    y = center[1] + ry * bump * np.cos(V) * np.sin(U)
    z = center[2] + rz * bump * z_shape
    verts = np.stack([x, y, z], axis=-1).reshape(-1, 3)
    faces = lattice_faces(n_v, n_u, closed_u=True)
    return verts, faces


def build_hero_trees(rng):
    trunk_parts, foliage_parts = [], []

    def add_sculpted_pine(base_xy, base_z, lean_dir, scale=1.0):
        bx, by = base_xy
        ld = np.asarray(lean_dir, float)
        ld = ld / np.linalg.norm(ld)
        side = np.array([-ld[1], ld[0], 0.0])

        trunk_pts = [
            np.array([bx, by, base_z - 0.28]),
            np.array([bx, by, base_z + 0.55 * scale]) + ld * (0.30 * scale),
            np.array([bx, by, base_z + 1.48 * scale]) + ld * (0.82 * scale) + side * (0.14 * scale),
            np.array([bx, by, base_z + 2.48 * scale]) + ld * (1.08 * scale) + side * (0.04 * scale),
            np.array([bx, by, base_z + 3.48 * scale]) + ld * (0.90 * scale) - side * (0.12 * scale),
            np.array([bx, by, base_z + 4.30 * scale]) + ld * (0.70 * scale),
        ]
        trunk_r = np.array([0.24, 0.185, 0.145, 0.112, 0.078, 0.042]) * scale
        trunk_parts.append(make_tube(trunk_pts, trunk_r, sides=10))

        branch_specs = [
            (2, ld * 1.48 + side * 0.48 + np.array([0, 0, -0.15]), 0.095, 1.05),
            (2, -ld * 0.55 - side * 1.18 + np.array([0, 0, 0.15]), 0.085, 0.90),
            (3, ld * 1.28 - side * 0.92 + np.array([0, 0, 0.10]), 0.080, 0.96),
            (4, side * 1.18 + ld * 0.35 + np.array([0, 0, 0.24]), 0.070, 0.86),
            (5, ld * 0.25 + np.array([0, 0, 0.45]), 0.055, 0.95),
        ]
        for idx, offset, r0, pad_s in branch_specs:
            p0 = trunk_pts[idx]
            p2 = p0 + offset * scale
            p1 = 0.5 * (p0 + p2) + np.array([0.0, 0.0, 0.18 * scale])
            trunk_parts.append(make_tube([p0, p1, p2], [r0 * scale, r0 * 0.65 * scale, 0.024 * scale], sides=7))
            # Build each cloud-pruned pine bough from 11 layered organic rosette clusters!
            for j in range(11):
                ang = j * TAU / 9.0 + rng.uniform(-0.35, 0.35)
                rad = (0.0 if j == 0 else rng.uniform(0.32, 0.92)) * pad_s * scale
                dz = (0.16 if j < 3 else rng.uniform(-0.14, 0.14)) * pad_s * scale
                c = p2 + np.array([rad * math.cos(ang), rad * math.sin(ang), dz])
                rx = rng.uniform(0.30, 0.48) * pad_s * scale
                ry = rng.uniform(0.28, 0.44) * pad_s * scale
                rz = rng.uniform(0.16, 0.26) * pad_s * scale
                foliage_parts.append(make_rosette_tuft(c, rx, ry, rz, rng))

    # 1. Hero leaning pine right beside the rain shelter on Tier 5
    th1 = 0.39
    r1 = float(contour_r(th1, 5.15)) + 0.55
    add_sculpted_pine(polar_xy(r1, th1), Z_TIERS[5] + 0.05, (-math.sin(th1) - 0.5, -math.cos(th1), 0.0), scale=1.16)

    # 2. Secondary framing pine on left wing (Tier 4)
    th2 = -0.58
    r2 = float(contour_r(th2, 4.12)) + 0.45
    add_sculpted_pine(polar_xy(r2, th2), Z_TIERS[4] + 0.08, (-math.sin(th2) + 0.4, -math.cos(th2), 0.0), scale=1.02)

    # 3. Upper-left companion tree on Tier 7
    th3 = -0.34
    r3 = float(contour_r(th3, 7.12)) + 0.55
    add_sculpted_pine(polar_xy(r3, th3), Z_TIERS[7] + 0.05, (-math.sin(th3) + 0.2, -math.cos(th3), 0.0), scale=1.06)

    # 4. Far-right wing pine on Tier 6
    th4 = 0.72
    r4 = float(contour_r(th4, 6.10)) + 0.50
    add_sculpted_pine(polar_xy(r4, th4), Z_TIERS[6] + 0.05, (-math.sin(th4) - 0.3, -math.cos(th4), 0.0), scale=1.10)

    return join_meshes(trunk_parts), join_meshes(foliage_parts)


# ---------------------------------------------------------------------------
# Lean, crisp instanced vegetation meshes
# ---------------------------------------------------------------------------

def build_shoot_tuft_mesh():
    """Graceful 4-blade arching rice/crop shoot tuft (24 triangles, crisp & light)."""
    parts = []
    for k in range(4):
        ang = k * TAU / 4.0 + (0.28 if k % 2 else -0.18)
        h = 0.44 + 0.14 * (k % 2)
        arch = 0.18 + 0.06 * ((k + 1) % 2)
        w0 = 0.028
        ca, sa = math.cos(ang), math.sin(ang)
        n_seg = 4
        verts = []
        for s in range(n_seg):
            f = s / (n_seg - 1)
            r_out = 0.02 + arch * (f ** 1.65)
            z = -0.06 + (h + 0.06) * math.sin(f * math.pi * 0.54)
            w = w0 * (1.0 - 0.88 * (f ** 1.3))
            cx_, cy_ = r_out * ca, r_out * sa
            px, py = -w * sa, w * ca
            verts.append([cx_ - px, cy_ - py, z])
            verts.append([cx_ + px, cy_ + py, z])
        faces = []
        for s in range(n_seg - 1):
            a, b, c, d = 2 * s, 2 * s + 1, 2 * s + 2, 2 * s + 3
            faces.append([a, b, d])
            faces.append([a, d, c])
        parts.append((np.array(verts, float), np.array(faces, int)))
    return join_meshes(parts)


def build_crest_trunk_mesh():
    """Gently leaning, forked dark-bark hillside tree trunk."""
    main = make_tube(
        [(0.0, 0.0, -0.50), (0.05, -0.02, 0.85), (0.12, 0.04, 1.95), (0.08, 0.08, 3.05)],
        [0.16, 0.13, 0.095, 0.052],
        sides=8,
    )
    limb1 = make_tube(
        [(0.09, 0.02, 1.55), (0.48, 0.22, 1.95), (0.82, 0.36, 2.20)],
        [0.068, 0.046, 0.024],
        sides=6,
    )
    limb2 = make_tube(
        [(0.11, 0.05, 2.15), (-0.36, -0.26, 2.48), (-0.68, -0.44, 2.70)],
        [0.056, 0.038, 0.020],
        sides=6,
    )
    return join_meshes([main, limb1, limb2])


def build_crest_pine_canopy(rng):
    """Organic multi-bough mountain pine/cypress crown (no sharp CG cones)."""
    parts = []
    # Staggered, asymmetrical cloud-layered horizontal bough clusters from low skirt to rounded crown
    boughs = [
        (( 0.78,  0.36, 1.05), 1.18, 1.02, 0.44),
        ((-0.72,  0.44, 1.25), 1.12, 0.96, 0.42),
        (( 0.14, -0.78, 1.48), 1.08, 0.98, 0.42),
        (( 0.62, -0.36, 2.15), 1.00, 0.90, 0.40),
        ((-0.64, -0.24, 2.42), 0.96, 0.88, 0.40),
        (( 0.16,  0.58, 2.95), 0.88, 0.82, 0.38),
        ((-0.18, -0.14, 3.55), 0.84, 0.78, 0.42),
        (( 0.10,  0.08, 4.10), 0.58, 0.54, 0.36),
    ]
    for c, rx, ry, rz in boughs:
        parts.append(make_rosette_tuft(c, rx, ry, rz, rng, n_u=9, n_v=5))
    return join_meshes(parts)


def build_broadleaf_canopy(rng):
    """Lush billowing mountain broadleaf crown matching the hero pines' craft."""
    parts = []
    clusters = [
        (( 0.04,  0.04, 2.45), 1.32, 1.22, 0.68),
        (( 0.88,  0.44, 1.75), 1.02, 0.94, 0.52),
        ((-0.84,  0.50, 1.85), 0.98, 0.90, 0.52),
        (( 0.12, -0.86, 1.70), 0.98, 0.90, 0.50),
        ((-0.44, -0.58, 2.28), 0.88, 0.82, 0.48),
        (( 0.46,  0.66, 2.38), 0.86, 0.80, 0.46),
    ]
    for c, rx, ry, rz in clusters:
        parts.append(make_rosette_tuft(c, rx, ry, rz, rng, n_u=9, n_v=5))
    return join_meshes(parts)


def build_bush_mesh(rng):
    """Low undulating mossy hillside undergrowth tucking along the terrace brow."""
    parts = []
    for c, rx, ry, rz in (
        (( 0.00,  0.00, 0.38), 1.15, 0.98, 0.48),
        (( 0.66,  0.24, 0.28), 0.84, 0.74, 0.38),
        ((-0.58, -0.20, 0.26), 0.78, 0.70, 0.36),
    ):
        parts.append(make_rosette_tuft(c, rx, ry, rz, rng, n_u=9, n_v=5))
    return join_meshes(parts)


def make_mist_texture(size=160):
    yy, xx = np.mgrid[0:size, 0:size].astype(float) / (size - 1)
    ex = (xx - 0.5) * 2.0
    ey = (yy - 0.5) * 2.0
    env = np.clip(1.0 - (ex * ex * 1.05 + ey * ey * 1.15), 0.0, 1.0) ** 2.0
    cloud = (
        0.52
        + 0.24 * np.sin(xx * TAU * 2.0 + 0.7) * np.cos(yy * TAU * 1.5 - 0.4)
        + 0.16 * np.cos(xx * TAU * 4.0 - yy * TAU * 2.5 + 1.3)
        + 0.10 * np.sin(xx * TAU * 7.0 + yy * TAU * 5.0 + 2.4)
    )
    alpha = np.clip(env * np.clip(cloud, 0.0, 1.0) * 1.35, 0.0, 1.0)
    rgba = np.zeros((size, size, 4), np.uint8)
    rgba[..., 0] = 232
    rgba[..., 1] = 238
    rgba[..., 2] = 244
    rgba[..., 3] = np.rint(alpha * 255).astype(np.uint8)
    return rgba


def make_mist_sheet(width, height, curve_r=24.0):
    nx, ny = 16, 6
    xs = np.linspace(-width * 0.5, width * 0.5, nx)
    zs = np.linspace(-height * 0.5, height * 0.5, ny)
    Z, Xg = np.meshgrid(zs, xs, indexing="ij")
    Yg = (Xg * Xg) / (2.0 * curve_r)
    verts = np.stack([Xg, Yg, Z], axis=-1).reshape(-1, 3)
    uvs = np.stack([(Xg / width) + 0.5, (Z / height) + 0.5], axis=-1).reshape(-1, 2)
    return verts, lattice_faces(ny, nx), uvs


# ---------------------------------------------------------------------------
# Assemble the 42-second scene
# ---------------------------------------------------------------------------

def build_scene():
    rng = np.random.default_rng(42)
    scene = P.Scene(fps=60, background="#688092", look="film")
    t = X.time()

    # Lighting arc:
    #   0..7 s  : cool silver-blue post-rain aftermath
    #   7..23 s : low golden sun breaks through clearing clouds from the right
    #  23..42 s : luminous golden-blue post-rain clarity
    sun_break = smoother(t, 7.0, 23.0)

    # --- 4-act smooth camera choreography ---
    s1 = smoother(t,  0.0, 10.5)
    s2 = smoother(t,  9.5, 22.0)
    s3 = smoother(t, 20.5, 34.5)
    s4 = smoother(t, 33.0, 42.0)

    # Act 1 (0-10s): Intimate low oblique view along Tiers 2-4 toward spouts, ripples, stairs & warm lantern
    # Act 2 (10-21s): Sweeping climb past stairs, pavilion & gnarled pine as sun breaks and rakes the hillside
    # Act 3 (21-33s): Grand crane pull-back & tilt up revealing all 9 curved mirror terraces, valley mist,
    #                 layered distant blue mountains AND the clearing post-rain sky overhead!
    # Act 4 (33-42s): Serene settle into poised high post-rain establishing panorama
    look_x =  1.6 + 1.5 * s1 - 1.1 * s2 - 2.3 * s3 - 0.4 * s4
    look_y =  4.2 + 2.4 * s1 + 2.2 * s2 + 2.4 * s3 + 0.3 * s4
    look_z =  4.4 + 1.1 * s1 + 1.0 * s2 + 1.6 * s3 + 0.2 * s4

    dist =  8.4 + 2.8 * s1 + 6.4 * s2 + 15.8 * s3 + 2.2 * s4
    az   = (-124.0 + 15.0 * s1 + 15.0 * s2 - 14.0 * s3 - 4.0 * s4) * P.DEGREES
    el   = (  8.5  +  4.5 * s1 +  3.2 * s2 -  3.4 * s3 - 0.5 * s4) * P.DEGREES
    fov  = ( 40.0  -  1.0 * s1 +  1.5 * s2 +  3.5 * s3) * P.DEGREES

    cam = scene.camera
    cam.set(look_at=(look_x, look_y, look_z), distance=dist, azimuth=az, elevation=el, fov=fov)
    cam.node.exposure = -0.04 - 0.38 * sun_break

    cam_pos = (
        look_x + dist * X.cos(el) * X.cos(az),
        look_y + dist * X.cos(el) * X.sin(az),
        look_z + dist * X.sin(el),
    )

    # --- Custom 3D Lighting ---
    sky = Light(kind="sky", casts_shadows=True, key="sky")
    sky.color = mix3(hex_to_linear("#3e6288"), hex_to_linear("#3474c8"), sun_break)
    sky.horizon = mix3(hex_to_linear("#9db6c8"), hex_to_linear("#ede2c2"), sun_break)
    sky.ground = mix3(hex_to_linear("#18261c"), hex_to_linear("#2d4224"), sun_break)
    sky.illuminance = mix(1.22, 1.42, sun_break)

    sun = Light(kind="directional", angular_size=0.022, casts_shadows=True, key="sun")
    sun.rotation = facing(SUN_DIR)
    sun.color = mix3((0.84, 0.90, 0.98), (1.0, 0.74, 0.40), sun_break)
    sun.illuminance = mix(0.40, 8.8, sun_break)

    fill = Light(kind="fill", key="fill")
    fill.color = mix3((0.38, 0.50, 0.60), (0.56, 0.62, 0.50), sun_break)
    fill.illuminance = mix(0.16, 0.20, sun_break)

    scene.add(P.Mobject(sky), P.Mobject(sun), P.Mobject(fill))

    # --- Build geometry ---
    (w_v, w_f, w_uv), (b_v, b_f, b_uv), (p_v, p_f, p_uv) = build_terraces()
    st_v, st_f, st_uv = build_stairway(rng)
    bam_m, str_m, drip_records = build_spouts_and_drips()
    pav_wood, pav_stone, pav_roof, lan_core, eave_drips, lan_world = build_pavilion()
    tr_m, fol_m = build_hero_trees(rng)
    ridge_v, ridge_f = build_distant_ridges()
    dome_v, dome_f = build_sky_dome()

    # --- Custom Slang ShaderMaterials ---
    sky_mat = P.ShaderMaterial("look.slang", "ClearingSky", sunDir=SUN_DIR, sunBreak=sun_break, drift=t * 0.06)
    wall_mat = P.ShaderMaterial("look.slang", "WetStoneWall", sunBreak=sun_break, camPos=cam_pos)
    bund_mat = P.ShaderMaterial("look.slang", "WetBund", sunBreak=sun_break, camPos=cam_pos)
    step_mat = P.ShaderMaterial("look.slang", "WetStepStone", sunBreak=sun_break, camPos=cam_pos)
    slate_mat = P.ShaderMaterial("look.slang", "WetSlate", sunBreak=sun_break, camPos=cam_pos)
    fol_mat = P.ShaderMaterial("look.slang", "WetFoliage", sunBreak=sun_break, sunDir=SUN_DIR, camPos=cam_pos)
    ridge_mat = P.ShaderMaterial("look.slang", "DistantRidge", sunBreak=sun_break, camPos=cam_pos)
    lantern_mat = P.ShaderMaterial("look.slang", "LanternPaper", glow=mix(3.6, 1.8, sun_break) + 0.20 * X.sin(t * 3.7))

    drip_params = {
        f"drip{k}": (float(rec["hit_xy"][0]), float(rec["hit_xy"][1]), float(rec["period"]))
        for k, rec in enumerate(drip_records)
    }
    water_mat = P.ShaderMaterial(
        "look.slang", "TerraceWater",
        time=t, sunBreak=sun_break, sunDir=SUN_DIR, camPos=cam_pos,
        **drip_params,
    )

    # --- Core world meshes ---
    sky_dome = P.Mesh(dome_v, dome_f, normals="smooth", double_sided=True, casts_shadows=False, material=sky_mat, color="#84a3bd", key="sky_dome")
    walls = P.Mesh(w_v, w_f, uvs=w_uv, normals="smooth", crease=45 * P.DEGREES, material=wall_mat, color="#495445", key="walls")
    bunds = P.Mesh(b_v, b_f, uvs=b_uv, normals="smooth", crease=60 * P.DEGREES, material=bund_mat, color="#3b5e2d", key="bunds")
    pools = P.Mesh(p_v, p_f, uvs=p_uv, normals="smooth", material=water_mat, color="#4d6e7a", key="pools")
    stairs = P.Mesh(st_v, st_f, uvs=st_uv, normals="smooth", crease=35 * P.DEGREES, material=step_mat, color="#4d5250", key="stairs")
    ridges = P.Mesh(ridge_v, ridge_f, normals="smooth", crease=65 * P.DEGREES, material=ridge_mat, color="#4b685a", casts_shadows=False, key="ridges")

    bamboo = P.Mesh(bam_m[0], bam_m[1], normals="smooth", crease=45 * P.DEGREES, color="#6d7f3e", roughness=0.20, key="bamboo")
    streams = P.Mesh(str_m[0], str_m[1], normals="smooth", crease=60 * P.DEGREES, color="#d2eaf2", roughness=0.04, opacity=0.62, casts_shadows=False, key="streams")

    pav_w = P.Mesh(pav_wood[0], pav_wood[1], normals="smooth", crease=35 * P.DEGREES, color="#342318", roughness=0.32, key="pav_wood")
    pav_s = P.Mesh(pav_stone[0], pav_stone[1], uvs=pav_stone[2], normals="smooth", crease=25 * P.DEGREES, material=step_mat, color="#484b47", key="pav_stone")
    pav_r = P.Mesh(pav_roof[0], pav_roof[1], uvs=pav_roof[2], normals="smooth", crease=28 * P.DEGREES, material=slate_mat, color="#2d343d", key="pav_roof")
    lantern = P.Mesh(lan_core[0], lan_core[1], normals="smooth", material=lantern_mat, color="#ffbe68", casts_shadows=False, key="lantern")

    trunks = P.Mesh(tr_m[0], tr_m[1], normals="smooth", crease=50 * P.DEGREES, color="#2d2119", roughness=0.40, key="trunks")
    foliage = P.Mesh(fol_m[0], fol_m[1], normals="smooth", crease=65 * P.DEGREES, material=fol_mat, color="#244a26", key="foliage")

    scene.add(sky_dome, ridges, walls, bunds, pools, stairs, bamboo, streams, pav_s, pav_w, pav_r, lantern, trunks, foliage)

    # --- Synchronized falling droplets from spouts & eaves (P.Copies) ---
    drop_x0, drop_y0, drop_z0 = [], [], []
    drop_vx, drop_vy, drop_per, drop_ph, drop_thit = [], [], [], [], []
    spout_phase_offs = (0.00, 0.37, 0.71, 0.19, 0.53, 0.88)
    for k, rec in enumerate(drip_records):
        for sub, extra_ph in enumerate((0.0, 0.28)):
            drop_x0.append(rec["origin"][0])
            drop_y0.append(rec["origin"][1])
            drop_z0.append(rec["origin"][2])
            drop_vx.append(rec["vel"][0] * (1.0 + 0.05 * (sub - 0.5)))
            drop_vy.append(rec["vel"][1] * (1.0 + 0.05 * (sub - 0.5)))
            drop_per.append(rec["period"])
            drop_ph.append(spout_phase_offs[k] + rec["t_hit"] + extra_ph * rec["period"])
            drop_thit.append(rec["t_hit"])

    for idx, ep in enumerate(eave_drips):
        dz = max(ep[2] - Z_TIERS[5], 0.5)
        thit = math.sqrt(2.0 * dz / 9.8)
        for sub in range(2):
            drop_x0.append(ep[0] + 0.12 * (sub - 0.5))
            drop_y0.append(ep[1])
            drop_z0.append(ep[2])
            drop_vx.append(0.05)
            drop_vy.append(-0.08)
            drop_per.append(1.85 + 0.36 * sub + 0.2 * idx)
            drop_ph.append(0.41 * sub + 0.7 * idx)
            drop_thit.append(thit)

    def drop_age(r):
        return X.mod(t + r.phase, r.period)

    drop_rows = P.Rows(
        x0=drop_x0, y0=drop_y0, z0=drop_z0,
        vx=drop_vx, vy=drop_vy, period=drop_per, phase=drop_ph, thit=drop_thit,
        place=lambda r: (
            r.x0 + r.vx * drop_age(r),
            r.y0 + r.vy * drop_age(r),
            r.z0 - 4.9 * drop_age(r) * drop_age(r),
        ),
        shown=lambda r: drop_age(r) < r.thit,
        size=lambda r: (0.022, 0.022, 0.038 + 0.048 * drop_age(r)),
    )
    scene.add(P.Copies(P.Sphere(radius=1.0, resolution=8, color="#e6f6fc", roughness=0.04, casts_shadows=False), drop_rows, key="droplets"))

    # --- Curving contour rows of swaying young rice/crop shoots ---
    shoot_places, shoot_yaws, shoot_sizes, shoot_tints = [], [], [], []
    palette_shoots = [
        np.array([0.24, 0.48, 0.14]),
        np.array([0.34, 0.58, 0.17]),
        np.array([0.19, 0.40, 0.12]),
        np.array([0.44, 0.66, 0.19]),
    ]
    for i in range(N_TIERS):
        z_wat = Z_TIERS[i]
        for row_f in (0.28, 0.56, 0.82):
            r_mid_est = 9.5 + 3.25 * (i + 0.5)
            arc_len = (THETA_MAX - THETA_MIN) * r_mid_est
            n_pts = int(arc_len / (0.54 if i < 5 else 0.70))
            ths = np.linspace(THETA_MIN + 0.04, THETA_MAX - 0.04, n_pts)
            for th in ths:
                if i < 6 and abs(th - stair_theta(i + 0.5)) < 0.072:
                    continue
                if i == 5 and abs(th - 0.25) < 0.15:
                    continue
                if i in (2, 3, 4) and row_f < 0.55 and -0.18 < th < 0.28:
                    continue
                r0 = float(contour_r(th, float(i))) + 0.82
                r1 = float(contour_r(th, float(i + 1))) - 0.16
                rk = r0 + row_f * (r1 - r0) + rng.uniform(-0.08, 0.08)
                th_j = th + rng.uniform(-0.007, 0.007)
                xk, yk = polar_xy(rk, th_j)
                shoot_places.append((xk, yk, z_wat))
                shoot_yaws.append(rng.uniform(0.0, TAU))
                s_xy = rng.uniform(0.80, 1.30)
                s_z = rng.uniform(0.76, 1.32) * (1.0 - 0.03 * i)
                shoot_sizes.append((s_xy, s_xy, s_z))
                base_c = palette_shoots[rng.integers(len(palette_shoots))]
                c = np.clip(base_c * rng.uniform(0.82, 1.18), 0.05, 0.95)
                shoot_tints.append("#{:02x}{:02x}{:02x}".format(*(int(v * 255) for v in c)))

    shoot_v, shoot_f = build_shoot_tuft_mesh()
    wind_axis = (-0.52, 0.854, 0.0)
    shoot_rows = P.Rows(
        place=np.array(shoot_places, float),
        yaw=np.array(shoot_yaws, float),
        size=np.array(shoot_sizes, float),
        tint=shoot_tints,
        turn=lambda r: quat_mul(
            P.quaternion(
                0.095 * X.sin(1.45 * t - 0.26 * r.place[0] - 0.19 * r.place[1])
                + 0.045 * X.sin(2.35 * t + 0.41 * r.place[0] - 0.31 * r.place[1]),
                wind_axis,
            ),
            P.quaternion(r.yaw, P.OUT),
        ),
    )
    scene.add(P.Copies(
        lambda r: P.Mesh(shoot_v, shoot_f, normals="smooth", double_sided=True, color=r.tint, roughness=0.26, casts_shadows=False),
        shoot_rows,
        key="shoots",
    ))

    # --- Bund grasses & scattered tiny white wildflowers ---
    bund_places, bund_yaws, bund_sizes, bund_tints = [], [], [], []
    flower_places, flower_sizes = [], []
    for i in range(N_TIERS):
        z_wat = Z_TIERS[i]
        r_est = 9.5 + 3.25 * i
        n_g = int((THETA_MAX - THETA_MIN) * r_est / (0.42 if i < 5 else 0.58))
        for th in np.linspace(THETA_MIN + 0.02, THETA_MAX - 0.02, n_g):
            if i < 6 and abs(th - stair_theta(i + 0.5)) < 0.055:
                continue
            r_edge = float(contour_r(th, float(i))) + rng.uniform(0.32, 0.66)
            th_j = th + rng.uniform(-0.009, 0.009)
            xk, yk = polar_xy(r_edge, th_j)
            bund_places.append((xk, yk, z_wat + 0.13))
            bund_yaws.append(rng.uniform(0.0, TAU))
            sc = rng.uniform(0.60, 1.15)
            bund_sizes.append((sc * 1.25, sc * 1.25, sc * 0.78))
            c = np.clip(np.array([0.21, 0.42, 0.12]) * rng.uniform(0.72, 1.28), 0.05, 0.90)
            bund_tints.append("#{:02x}{:02x}{:02x}".format(*(int(v * 255) for v in c)))
            if rng.random() < 0.10:
                flower_places.append((xk + rng.uniform(-0.14, 0.14), yk + rng.uniform(-0.14, 0.14), z_wat + 0.25 + rng.uniform(0.0, 0.06)))
                flower_sizes.append(rng.uniform(0.024, 0.040))

    bund_grass_rows = P.Rows(
        place=np.array(bund_places, float),
        yaw=np.array(bund_yaws, float),
        size=np.array(bund_sizes, float),
        tint=bund_tints,
        turn=lambda r: quat_mul(
            P.quaternion(0.075 * X.sin(1.6 * t - 0.28 * r.place[0]), wind_axis),
            P.quaternion(r.yaw, P.OUT),
        ),
    )
    scene.add(P.Copies(
        lambda r: P.Mesh(shoot_v, shoot_f, normals="smooth", double_sided=True, color=r.tint, roughness=0.32, casts_shadows=False),
        bund_grass_rows,
        key="bund_grass",
    ))

    if flower_places:
        fl_rows = P.Rows(place=np.array(flower_places, float), size=np.array(flower_sizes, float))
        scene.add(P.Copies(P.Sphere(radius=1.0, resolution=7, color="#f4f2e6", roughness=0.45, casts_shadows=False), fl_rows, key="flowers"))

    # --- Upper hillside mixed wet forest ---
    # Note: P.Copies does not support ShaderMaterial yet (NOT_DRAWN_YET), so we keep
    # trunks as P.Copies and join the static woodland canopies & shrubs into one Mesh
    # wearing our WetFoliage ShaderMaterial for lush procedural needle/leaf detail!
    pine_places, pine_yaws, pine_sizes = [], [], []
    canopy_parts = []
    tr_v, tr_f = build_crest_trunk_mesh()
    pine_v, pine_f = build_crest_pine_canopy(rng)
    broad_v, broad_f = build_broadleaf_canopy(rng)
    bush_v, bush_f = build_bush_mesh(rng)

    def place_mesh(v, f, pos, yaw, scale3):
        c, s = math.cos(yaw), math.sin(yaw)
        R = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        return (v * np.asarray(scale3, float)) @ R.T + np.asarray(pos, float), f

    for k_t in range(130):
        th = rng.uniform(THETA_MIN - 0.30, THETA_MAX + 0.30)
        # Cluster a lush treeline closer to the crest brow while layering deeper trees behind
        f = rng.uniform(0.03, 0.28) if k_t < 46 else rng.uniform(0.18, 0.88)
        r0 = float(contour_r(th, float(N_TIERS))) + 0.50
        rk = r0 + 22.0 * f
        dip = 0.58 + 0.42 * math.sin(th * 1.35 + 0.25) ** 2
        brow = 2.5 * math.sin(f * math.pi * 0.72) * dip
        undul = (0.55 * math.sin(th * 2.8 + 0.5) + 0.30 * math.cos(th * 5.2 - 0.3)) * math.sin(f * math.pi)
        zk = Z_TIERS[-1] - 0.10 + brow + undul
        xk, yk = polar_xy(rk, th)
        yaw = rng.uniform(0.0, TAU)
        is_pine = rng.random() < 0.58
        sc = rng.uniform(0.95, 1.78) if is_pine else rng.uniform(0.90, 1.58)
        sc3 = (sc, sc * rng.uniform(0.90, 1.12), sc * rng.uniform(0.88, 1.24))
        pine_places.append((xk, yk, zk))
        pine_yaws.append(yaw)
        pine_sizes.append(sc3)
        cv, cf = (pine_v, pine_f) if is_pine else (broad_v, broad_f)
        canopy_parts.append(place_mesh(cv, cf, (xk, yk, zk), yaw, sc3))

    for k_b in range(95):
        th = rng.uniform(THETA_MIN - 0.26, THETA_MAX + 0.26)
        f = rng.uniform(0.005, 0.14) if k_b < 42 else rng.uniform(0.08, 0.46)
        r0 = float(contour_r(th, float(N_TIERS))) + 0.42
        rk = r0 + 22.0 * f
        dip = 0.58 + 0.42 * math.sin(th * 1.35 + 0.25) ** 2
        brow = 2.5 * math.sin(f * math.pi * 0.72) * dip
        undul = (0.55 * math.sin(th * 2.8 + 0.5) + 0.30 * math.cos(th * 5.2 - 0.3)) * math.sin(f * math.pi)
        zk = Z_TIERS[-1] - 0.06 + brow + undul
        xk, yk = polar_xy(rk, th)
        yaw = rng.uniform(0.0, TAU)
        sc = rng.uniform(0.95, 1.85)
        sc3 = (sc, sc * rng.uniform(0.82, 1.22), sc * rng.uniform(0.75, 1.15))
        canopy_parts.append(place_mesh(bush_v, bush_f, (xk, yk, zk), yaw, sc3))

    can_v, can_f = join_meshes(canopy_parts)
    trunk_rows = P.Rows(place=np.array(pine_places, float), turn=np.array(pine_yaws, float), size=np.array(pine_sizes, float))
    scene.add(
        P.Copies(P.Mesh(tr_v, tr_f, normals="smooth", crease=45 * P.DEGREES, color="#2b1f17", roughness=0.68, casts_shadows=False), trunk_rows, key="crest_trunks"),
        P.Mesh(can_v, can_f, normals="smooth", crease=72 * P.DEGREES, material=fol_mat, color="#1f4224", casts_shadows=False, key="crest_canopies"),
    )

    # --- Soft feathered valley mist floating freely in open valley & ridge gaps ---
    mist_rgba = make_mist_texture(160)
    mist_specs = [
        (-11.0, -7.5, -0.4, 22.0, 4.6, -18.0, 0.16, 0.045, 0.30),
        (  9.0, -7.0, -0.1, 20.0, 4.4,  20.0, 0.14, 0.040, 0.28),
        (  0.0, 46.0, 12.2, 56.0, 11.0,   3.0, 0.24, 0.045, 0.34),
        (-34.0, 48.0, 12.8, 58.0, 12.0, -24.0, 0.26, 0.040, 0.36),
        ( 32.0, 50.0, 13.0, 56.0, 11.5,  24.0, 0.22, 0.038, 0.34),
    ]
    for k, (mx, my, mz, mw, mh, myaw, dx, dz, op) in enumerate(mist_specs):
        mv, mf, muv = make_mist_sheet(mw, mh, curve_r=mw * 1.6)
        paint = P.ImagePaint(mist_rgba, spread="pad")
        sheet = P.Mesh(
            mv, mf, uvs=muv, normals="smooth",
            color=paint, roughness=0.98,
            opacity=op * mix(1.0, 0.48, sun_break),
            double_sided=True, casts_shadows=False,
            key=f"mist_{k}",
        )
        sheet.node.translation = (mx + dx * t, my + 0.04 * t, mz + dz * t)
        sheet.node.angle = math.radians(myaw)
        scene.add(sheet)

    # --- Post-processing: crisp thresholded bloom + subtle post-rain finish ---
    bloom = P.ShaderEffect("look.slang", "SunBloom", radius=0.36, amount=mix(0.24, 0.42, sun_break), threshold=0.86)
    grade = P.ShaderEffect("look.slang", "PostGrade", sunBreak=sun_break)
    scene.camera.add_effects(bloom, grade)

    scene.wait(DURATION)
    return scene


scene = build_scene()

if __name__ == "__main__":
    P.run(scene)
