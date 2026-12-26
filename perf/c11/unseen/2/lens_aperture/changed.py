"""A 50mm f/1.4 camera lens and its 9-blade iris aperture — 42 s, 60 fps, 16:9, silent.

Viewer-requested revision (`changed.py`): adds a live face-on 3:2 Sensor View inset during Part 4,
linked by a projected leader line to the 3D CMOS wafer, showing overall exposure darkening, the
sharp in-focus gold point, and the shrinking 9-sided curved-blade cyan bokeh polygon as the
aperture stops down from f/1.4 to f/16 and reopens.
"""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

HERE = Path(__file__).resolve().parent
SHADER = HERE / "lens.slang"

TAU = 2.0 * math.pi
FPS = 60

# ------------------------------------------------------------------ Optical & mechanical constants
R_BARREL = 1.48        # outer radius of anodized lens barrel
R_IRIS_MAX = 0.84      # clear optical opening at f/1.4
R_IRIS_MIN = 0.088     # clear optical opening at f/16
R_PIVOT = 1.07         # stationary pivot pin radius for the 9 iris blades
N_BLADES = 9

# Blade rotation phi (radians): r(phi) = R_IRIS_MAX - 2 * R_PIVOT * sin(phi / 2)
PHI_MAX = 2.0 * math.asin((R_IRIS_MAX - R_IRIS_MIN) / (2.0 * R_PIVOT))

# Actuator cam pin offset in canonical blade frame (relative to pivot P0 = (R_PIVOT, 0))
PIN_DY = -0.055
PIN_DZ = 0.255
PSI_0 = math.atan2(PIN_DZ, R_PIVOT + PIN_DY)

# Cutaway split angles around +X (0 = +Y back, 90 = +Z top, 180 = -Y camera front, -90 = -Z floor)
CUT_A = math.radians(78.0)     # upper-back seam
CUT_B = math.radians(244.0)    # lower-front seam

FLOOR_Z = -1.78
SENSOR_X = 3.48

# Subject optical coordinates (Part 4)
SRC_A = (-4.05, 0.0, 0.42)     # Warm gold: in focus on sensor
FOC_A = (SENSOR_X, 0.0, -0.24) # Sharp image of A right on the CMOS die

SRC_B = (-2.80, 0.0, -0.35)    # Cool cyan: nearer to lens -> focuses BEHIND sensor
FOC_B = (5.45, 0.0, 0.46)      # True focal point behind sensor (bold CoC shrinkage!)
U_SENS_B = SENSOR_X / FOC_B[0] # ~0.6385
COC_FACTOR = 1.0 - U_SENS_B    # CoC radius = COC_FACTOR * r_iris (~0.3615 -> 0.304 at f/1.4!)
SENS_B_Z = U_SENS_B * FOC_B[2] # Center height of cyan CoC on sensor (~+0.294)


# ------------------------------------------------------------------ Vectorized mesh builders (with exact normals)
def join_meshes(*parts):
    """Concatenate (vertices, faces) or (vertices, faces, normals) tuples."""
    has_n = len(parts[0]) == 3
    verts, faces, norms = [], [], []
    offset = 0
    for p in parts:
        v = np.asarray(p[0], float)
        f = np.asarray(p[1], int)
        verts.append(v)
        faces.append(f + offset)
        if has_n:
            norms.append(np.asarray(p[2], float))
        offset += len(v)
    if has_n:
        return np.vstack(verts), np.vstack(faces), np.vstack(norms)
    return np.vstack(verts), np.vstack(faces)


def _orient_cap(v, tris, want_normal):
    t = tris.copy()
    p0, p1, p2 = v[t[0, 0]], v[t[0, 1]], v[t[0, 2]]
    if np.dot(np.cross(p1 - p0, p2 - p0), want_normal) < 0:
        t = t[:, ::-1]
    return t


def triangulate_polygon_2d(pts):
    """Ear-clipping triangulation for a simple 2D polygon."""
    p = np.asarray(pts, float)
    area = 0.5 * np.sum(p[:, 0] * np.roll(p[:, 1], -1) - np.roll(p[:, 0], -1) * p[:, 1])
    idx = list(range(len(p)))
    if area < 0:
        idx.reverse()
    tris = []
    guard = len(idx) * len(idx) + 10
    while len(idx) > 3 and guard > 0:
        guard -= 1
        clipped = False
        k = len(idx)
        for i in range(k):
            ia, ib, ic = idx[(i - 1) % k], idx[i], idx[(i + 1) % k]
            a, b, c = p[ia], p[ib], p[ic]
            if (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) <= 1e-12:
                continue
            inside = False
            for j in idx:
                if j in (ia, ib, ic):
                    continue
                q = p[j]
                if ((b[0] - a[0]) * (q[1] - a[1]) - (b[1] - a[1]) * (q[0] - a[0]) >= -1e-12 and
                        (c[0] - b[0]) * (q[1] - b[1]) - (c[1] - b[1]) * (q[0] - b[0]) >= -1e-12 and
                        (a[0] - c[0]) * (q[1] - c[1]) - (a[1] - c[1]) * (q[0] - c[0]) >= -1e-12):
                    inside = True
                    break
            if not inside:
                tris.append((ia, ib, ic))
                idx.pop(i)
                clipped = True
                break
        if not clipped:
            break
    if len(idx) == 3:
        tris.append(tuple(idx))
    return np.array(tris, dtype=int)


def revolve_closed_profile(profile_xr, theta0=0.0, theta1=TAU, sides=96,
                           flutes=0, flute_amp=0.0, flute_r_min=0.0, exact_normals=False):
    """Revolve a closed 2D cross-section [(x, r), ...] around the X axis from theta0 to theta1.

    With exact_normals=True, returns (verts, faces, normals) with exact analytical normals per
    profile segment so two mating cutaway halves meet with ZERO visible specular seam!
    """
    prof = np.asarray(profile_xr, float)
    x, r = prof[:, 0], prof[:, 1]
    area2 = np.sum(x * np.roll(r, -1) - np.roll(x, -1) * r)
    if area2 < 0:
        prof = prof[::-1].copy()
        x, r = prof[:, 0], prof[:, 1]
    m = len(prof)
    full = abs((theta1 - theta0) - TAU) < 1e-6

    thetas = np.linspace(theta0, theta1, sides, endpoint=not full)
    n = len(thetas)
    ct, st = np.cos(thetas), np.sin(thetas)

    if flutes > 0 and flute_amp > 0.0:
        wave = np.cos(flutes * thetas)
        ridge = np.clip(wave * 1.4, -1.0, 1.0) * 0.5 + 0.5
        dr_dth = np.where(np.abs(wave * 1.4) < 1.0, -0.7 * flute_amp * flutes * np.sin(flutes * thetas), 0.0)
        r_grid = r[None, :] + (r[None, :] >= flute_r_min) * (flute_amp * ridge[:, None])
    else:
        dr_dth = np.zeros(n)
        r_grid = np.broadcast_to(r[None, :], (n, m))

    if not exact_normals:
        x_grid = np.broadcast_to(x[None, :], (n, m))
        verts = np.stack([x_grid, r_grid * ct[:, None], r_grid * st[:, None]], axis=-1).reshape(-1, 3)
        rings = n if full else n - 1
        i = np.arange(rings)[:, None]
        i1 = (i + 1) % n
        j = np.arange(m)[None, :]
        j1 = (j + 1) % m
        a, b, c, d = i * m + j, i1 * m + j, i1 * m + j1, i * m + j1
        faces = np.vstack([np.stack([a, d, c], -1).reshape(-1, 3), np.stack([a, c, b], -1).reshape(-1, 3)])
        k_max = int(np.argmax(r))
        p0, p1, p2 = verts[k_max], verts[(k_max + 1) % m], verts[m + k_max]
        if np.dot(np.cross(p1 - p0, p2 - p0), np.array([0.0, p0[1], p0[2]])) < 0:
            faces = faces[:, ::-1]
        if not full:
            cap_tris = triangulate_polygon_2d(prof)
            v_s = verts[:m].copy()
            f_s = _orient_cap(v_s, cap_tris, np.array([0.0, math.sin(theta0), -math.cos(theta0)]))
            v_e = verts[(n - 1) * m:n * m].copy()
            f_e = _orient_cap(v_e, cap_tris, np.array([0.0, -math.sin(theta1), math.cos(theta1)]))
            verts, faces = join_meshes((verts, faces), (v_s, f_s), (v_e, f_e))
        return verts, faces

    # Exact analytical normals per segment of the closed profile (crisp corners, seamless at theta0/theta1!)
    parts = []
    rings = n if full else n - 1
    i = np.arange(rings)
    i1 = (i + 1) % n
    for seg in range(m):
        j0, j1 = seg, (seg + 1) % m
        dx, dr = x[j1] - x[j0], r[j1] - r[j0]
        seg_len = math.hypot(dx, dr)
        if seg_len < 1e-9:
            continue
        nx_p, nr_p = dr / seg_len, -dx / seg_len
        r0_arr, r1_arr = r_grid[:, j0], r_grid[:, j1]
        v0 = np.column_stack([np.full(n, x[j0]), r0_arr * ct, r0_arr * st])
        v1 = np.column_stack([np.full(n, x[j1]), r1_arr * ct, r1_arr * st])
        verts_seg = np.vstack([v0, v1])

        is_fluted = (flutes > 0 and flute_amp > 0.0 and r[j0] >= flute_r_min and r[j1] >= flute_r_min)
        if is_fluted:
            r_mid = 0.5 * (r0_arr + r1_arr)
            t_th_y = dr_dth * ct - r_mid * st
            t_th_z = dr_dth * st + r_mid * ct
            n_rad_y = t_th_z / np.maximum(np.hypot(t_th_y, t_th_z), 1e-9)
            n_rad_z = -t_th_y / np.maximum(np.hypot(t_th_y, t_th_z), 1e-9)
            sign_out = np.where(n_rad_y * ct + n_rad_z * st >= 0, 1.0, -1.0)
            ny, nz = nr_p * sign_out * n_rad_y, nr_p * sign_out * n_rad_z
        else:
            ny, nz = nr_p * ct, nr_p * st
        n_ring = np.column_stack([np.full(n, nx_p), ny, nz])
        n_ring /= np.maximum(np.linalg.norm(n_ring, axis=1, keepdims=True), 1e-9)
        norms_seg = np.vstack([n_ring, n_ring])

        f1 = np.stack([i, i + n, i1 + n], -1)
        f2 = np.stack([i, i1 + n, i1], -1)
        f_seg = np.vstack([f1, f2])
        p0, p1, p2 = verts_seg[f_seg[0, 0]], verts_seg[f_seg[0, 1]], verts_seg[f_seg[0, 2]]
        if np.dot(np.cross(p1 - p0, p2 - p0), norms_seg[f_seg[0, 0]]) < 0:
            f_seg = f_seg[:, ::-1]
        parts.append((verts_seg, f_seg, norms_seg))

    if not full:
        cap_tris = triangulate_polygon_2d(prof)
        r_s = r_grid[0]
        v_s = np.column_stack([x, r_s * math.cos(theta0), r_s * math.sin(theta0)])
        n_s_vec = np.array([0.0, math.sin(theta0), -math.cos(theta0)])
        f_s = _orient_cap(v_s, cap_tris, n_s_vec)
        parts.append((v_s, f_s, np.tile(n_s_vec, (m, 1))))
        r_e = r_grid[-1]
        v_e = np.column_stack([x, r_e * math.cos(theta1), r_e * math.sin(theta1)])
        n_e_vec = np.array([0.0, -math.sin(theta1), math.cos(theta1)])
        f_e = _orient_cap(v_e, cap_tris, n_e_vec)
        parts.append((v_e, f_e, np.tile(n_e_vec, (m, 1))))

    return join_meshes(*parts)


def make_cylinder_x(x0, x1, radius, cy=0.0, cz=0.0, sides=24):
    """Watertight cylinder parallel to X from x0 to x1 at (cy, cz)."""
    thetas = np.linspace(0.0, TAU, sides, endpoint=False)
    ct, st = np.cos(thetas), np.sin(thetas)
    r0 = np.column_stack([np.full(sides, x0), cy + radius * ct, cz + radius * st])
    r1 = np.column_stack([np.full(sides, x1), cy + radius * ct, cz + radius * st])
    c0 = np.array([[x0, cy, cz]])
    c1 = np.array([[x1, cy, cz]])
    verts = np.vstack([r0, r1, c0, c1])
    k = np.arange(sides)
    k1 = (k + 1) % sides
    q1 = np.stack([k, k1, sides + k1], -1)
    q2 = np.stack([k, sides + k1, sides + k], -1)
    p0, p1, p2 = verts[0], verts[1], verts[sides]
    if np.dot(np.cross(p1 - p0, p2 - p0), np.array([0.0, ct[0], st[0]])) < 0:
        q1, q2 = q1[:, ::-1], q2[:, ::-1]
    f0 = np.stack([np.full(sides, 2 * sides), k1, k], -1)
    if np.dot(np.cross(verts[f0[0, 1]] - verts[f0[0, 0]], verts[f0[0, 2]] - verts[f0[0, 0]]), (-1, 0, 0)) < 0:
        f0 = f0[:, ::-1]
    f1 = np.stack([np.full(sides, 2 * sides + 1), sides + k, sides + k1], -1)
    if np.dot(np.cross(verts[f1[0, 1]] - verts[f1[0, 0]], verts[f1[0, 2]] - verts[f1[0, 0]]), (1, 0, 0)) < 0:
        f1 = f1[:, ::-1]
    return verts, np.vstack([q1, q2, f0, f1])


def make_tube_segment(p_a, p_b, radius, sides=10):
    """Watertight thin 3D rod from p_a to p_b (for joined optical ray bundles)."""
    a = np.asarray(p_a, float)
    b = np.asarray(p_b, float)
    d = b - a
    length = float(np.linalg.norm(d))
    if length < 1e-8:
        return np.zeros((0, 3)), np.zeros((0, 3), int)
    d /= length
    ref = np.array([0.0, 0.0, 1.0]) if abs(d[2]) < 0.9 else np.array([0.0, 1.0, 0.0])
    u = np.cross(d, ref)
    u /= np.linalg.norm(u)
    v = np.cross(d, u)
    ang = np.linspace(0.0, TAU, sides, endpoint=False)
    ring = radius * (np.outer(np.cos(ang), u) + np.outer(np.sin(ang), v))
    v0, v1 = a + ring, b + ring
    verts = np.vstack([v0, v1])
    k = np.arange(sides)
    k1 = (k + 1) % sides
    f1 = np.stack([k, k1, sides + k1], -1)
    f2 = np.stack([k, sides + k1, sides + k], -1)
    if np.dot(np.cross(verts[f1[0, 1]] - verts[f1[0, 0]], verts[f1[0, 2]] - verts[f1[0, 0]]), ring[0]) < 0:
        f1, f2 = f1[:, ::-1], f2[:, ::-1]
    return verts, np.vstack([f1, f2])


def make_box_raw(w, d, h, center=(0.0, 0.0, 0.0)):
    """Raw box mesh (verts, faces) for joining into static consolidated meshes."""
    cx, cy, cz = center
    verts = np.array([
        (cx + sx * w * 0.5, cy + sy * d * 0.5, cz + sz * h * 0.5)
        for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)
    ], float)
    faces = np.array([
        (0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6),
        (0, 1, 5), (0, 5, 4), (2, 6, 7), (2, 7, 3),
        (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5),
    ], int)
    return verts, faces


def make_sphere_raw(center, radius, stacks=10, slices=16):
    """Small UV sphere mesh for joining f-stop pips into one rotating mesh."""
    cx, cy, cz = center
    phi = np.linspace(-math.pi * 0.5, math.pi * 0.5, stacks + 1)
    th = np.linspace(0.0, TAU, slices, endpoint=False)
    P_g, T_g = np.meshgrid(phi, th, indexing="ij")
    verts = np.stack([
        cx + radius * np.cos(P_g) * np.cos(T_g),
        cy + radius * np.cos(P_g) * np.sin(T_g),
        cz + radius * np.sin(P_g),
    ], axis=-1).reshape(-1, 3)
    i = np.arange(stacks)[:, None]
    j = np.arange(slices)[None, :]
    j1 = (j + 1) % slices
    a, b, c, d = i * slices + j, i * slices + j1, (i + 1) * slices + j1, (i + 1) * slices + j
    faces = np.vstack([np.stack([a, b, c], -1).reshape(-1, 3), np.stack([a, c, d], -1).reshape(-1, 3)])
    mid = (stacks // 2) * slices
    p0, p1, p2 = verts[faces[mid, 0]], verts[faces[mid, 1]], verts[faces[mid, 2]]
    if np.dot(np.cross(p1 - p0, p2 - p0), p0 - np.array(center)) < 0:
        faces = faces[:, ::-1]
    return verts, faces


def make_glass_lens_mesh(x_front_rim, x_back_rim, r_outer, bulge_front, bulge_back,
                         n_radial=16, sides=72):
    """Smooth optical lens solid of revolution along X: returns ((body_v, body_f), (rim_v, rim_f))."""
    u = np.linspace(0.0, 1.0, n_radial)
    r_f = r_outer * u
    x_f = x_front_rim - bulge_front * (1.0 - u * u)

    u_b = np.linspace(1.0, 0.0, n_radial)
    r_b = r_outer * u_b
    x_b = x_back_rim + bulge_back * (1.0 - u_b * u_b)

    bevel = 0.014
    prof = [(xi, max(ri, 1e-4)) for xi, ri in zip(x_f, r_f)]
    prof.append((x_front_rim + bevel, r_outer))
    prof.append((x_back_rim - bevel, r_outer))
    prof.extend((xi, max(ri, 1e-4)) for xi, ri in zip(x_b, r_b))

    prof = np.asarray(prof, float)
    m = len(prof)
    thetas = np.linspace(0.0, TAU, sides, endpoint=False)
    ct, st = np.cos(thetas)[:, None], np.sin(thetas)[:, None]
    x_g = np.broadcast_to(prof[:, 0][None, :], (sides, m))
    r_g = np.broadcast_to(prof[:, 1][None, :], (sides, m))
    verts = np.stack([x_g, r_g * ct, r_g * st], axis=-1).reshape(-1, 3)

    i = np.arange(sides)[:, None]
    i1 = (i + 1) % sides
    j = np.arange(m - 1)[None, :]
    j1 = j + 1
    a, b, c, d = i * m + j, i1 * m + j, i1 * m + j1, i * m + j1
    faces = np.vstack([np.stack([a, c, b], -1).reshape(-1, 3), np.stack([a, d, c], -1).reshape(-1, 3)])
    rim_j = n_radial
    p0, p1, p2 = verts[rim_j], verts[rim_j + 1], verts[m + rim_j]
    if np.dot(np.cross(p1 - p0, p2 - p0), np.array([0.0, p0[1], p0[2]])) < 0:
        faces = faces[:, ::-1]

    rim_prof = [
        (x_front_rim + bevel * 0.5, r_outer - 0.014),
        (x_front_rim + bevel * 0.5, r_outer + 0.004),
        (x_back_rim - bevel * 0.5, r_outer + 0.004),
        (x_back_rim - bevel * 0.5, r_outer - 0.014),
    ]
    rim_v, rim_f = revolve_closed_profile(rim_prof, 0.0, TAU, sides=sides)
    return (verts, faces), (rim_v, rim_f)


def make_iris_blade_mesh():
    """Canonical curved beveled iris blade in local coords relative to pivot (0, 0, 0)."""
    n_arc = 20
    a_in = np.linspace(math.radians(12.0), math.radians(128.0), n_arc)
    in_pts = np.column_stack([R_IRIS_MAX * np.cos(a_in), R_IRIS_MAX * np.sin(a_in)])

    r_out = 1.21
    p_tip_in = in_pts[-1]
    p_tip_out = np.array([r_out * math.cos(math.radians(120.0)), r_out * math.sin(math.radians(120.0))])
    tip_dir = p_tip_out - p_tip_in
    tip_r = 0.5 * np.linalg.norm(tip_dir)
    tip_perp = np.array([-tip_dir[1], tip_dir[0]]) / np.linalg.norm(tip_dir)
    if np.dot(tip_perp, np.array([-math.sin(math.radians(124.0)), math.cos(math.radians(124.0))])) < 0:
        tip_perp = -tip_perp
    tip_pts = np.array([
        p_tip_in * (1.0 - t) + p_tip_out * t + tip_perp * (0.35 * tip_r * math.sin(math.pi * t))
        for t in np.linspace(0.18, 0.82, 5)
    ])

    a_out = np.linspace(math.radians(120.0), math.radians(-5.0), n_arc)
    out_pts = np.column_stack([r_out * np.cos(a_out), r_out * np.sin(a_out)])

    heel_angles = np.linspace(math.radians(-22.0), math.radians(-155.0), 7)
    heel_pts = np.column_stack([R_PIVOT + 0.145 * np.cos(heel_angles), 0.145 * np.sin(heel_angles)])

    poly_global = np.vstack([in_pts, tip_pts, out_pts, heel_pts])
    poly_local = poly_global - np.array([R_PIVOT, 0.0])

    alpha = np.arctan2(poly_global[:, 1], poly_global[:, 0])
    alpha = np.where(alpha < -0.5, alpha + TAU, alpha)
    shingle_x = -0.020 + 0.044 * np.clip(alpha / math.radians(130.0), 0.0, 1.0)

    thick = 0.011
    bevel_in = 0.004
    n = len(poly_local)
    centroid = poly_local.mean(axis=0)
    inset = poly_local + (centroid - poly_local) * 0.014

    v_front = np.column_stack([shingle_x - thick * 0.5 - bevel_in, inset[:, 0], inset[:, 1]])
    v_mid_f = np.column_stack([shingle_x - thick * 0.5, poly_local[:, 0], poly_local[:, 1]])
    v_mid_b = np.column_stack([shingle_x + thick * 0.5, poly_local[:, 0], poly_local[:, 1]])
    v_back = np.column_stack([shingle_x + thick * 0.5 + bevel_in, inset[:, 0], inset[:, 1]])

    tris_2d = triangulate_polygon_2d(poly_local)
    f_front = _orient_cap(v_front, tris_2d, np.array([-1.0, 0.0, 0.0]))
    f_back = _orient_cap(v_back, tris_2d, np.array([1.0, 0.0, 0.0]))

    verts = np.vstack([v_front, v_mid_f, v_mid_b, v_back])
    k = np.arange(n)
    k1 = (k + 1) % n
    side_faces = []
    for ring in range(3):
        r0, r1 = ring * n, (ring + 1) * n
        q1 = np.stack([r0 + k, r0 + k1, r1 + k1], axis=-1)
        q2 = np.stack([r0 + k, r1 + k1, r1 + k], axis=-1)
        p0, p1, p2 = verts[r0], verts[r0 + 1], verts[r1]
        out_dir = np.array([0.0, poly_local[0, 0] - centroid[0], poly_local[0, 1] - centroid[1]])
        if np.dot(np.cross(p1 - p0, p2 - p0), out_dir) < 0:
            q1, q2 = q1[:, ::-1], q2[:, ::-1]
        side_faces.extend([q1, q2])

    return verts, np.vstack([f_front, f_back + 3 * n, *side_faces])


def make_slotted_cam_ring_mesh():
    """Machined brass slotted cam ring behind the iris blades (x in [0.055, 0.128])."""
    r_in, r_slot_out, r_out = 0.90, 1.13, 1.24
    x0, x1 = 0.055, 0.128
    half_slot = 0.038
    parts = [revolve_closed_profile([(x0, r_slot_out), (x1, r_slot_out), (x1, r_out), (x0, r_out)], 0.0, TAU, sides=96)]
    inner_prof = [(x0, r_in), (x1, r_in), (x1, r_slot_out + 0.008), (x0, r_slot_out + 0.008)]
    step = TAU / N_BLADES
    for k in range(N_BLADES):
        parts.append(revolve_closed_profile(inner_prof, k * step + PSI_0 + half_slot,
                                            (k + 1) * step + PSI_0 - half_slot, sides=10))
    return join_meshes(*parts)


def make_studio_sweep():
    """Seamless infinity-cyc architectural studio plinth below the optical bench."""
    ys_flat = np.linspace(-26.0, 9.0, 10)
    sweep_pts = [(y, FLOOR_Z) for y in ys_flat]
    r_curve = 9.5
    for q in np.linspace(0.05, math.pi * 0.5, 22):
        sweep_pts.append((9.0 + r_curve * math.sin(q), FLOOR_Z + r_curve * (1.0 - math.cos(q))))
    sweep_pts.append((9.0 + r_curve, FLOOR_Z + r_curve + 24.0))

    verts = np.array([(x, y, z) for y, z in sweep_pts for x in (-42.0, 42.0)], float)
    faces = [(2 * i, 2 * i + 1, 2 * i + 3) for i in range(len(sweep_pts) - 1)] + \
            [(2 * i, 2 * i + 3, 2 * i + 2) for i in range(len(sweep_pts) - 1)]
    return verts, np.array(faces, int)


def make_cradle_bracket_mesh(x_center, width, r_saddle, z_floor):
    """Machined U-saddle cradle resting on the studio plinth and hugging the lower barrel."""
    ang = np.linspace(math.radians(-148.0), math.radians(-32.0), 22)
    arc_y, arc_z = r_saddle * np.cos(ang), r_saddle * np.sin(ang)
    foot_w = 1.48
    poly = [(-foot_w, z_floor), (-foot_w, z_floor + 0.16), (-1.26, z_floor + 0.22), (-1.26, arc_z[0] - 0.02)]
    poly.extend(zip(arc_y, arc_z))
    poly += [(1.26, arc_z[-1] - 0.02), (1.26, z_floor + 0.22), (foot_w, z_floor + 0.16), (foot_w, z_floor)]
    poly = np.asarray(poly, float)
    n = len(poly)
    x0, x1 = x_center - width * 0.5, x_center + width * 0.5
    v0 = np.column_stack([np.full(n, x0), poly[:, 0], poly[:, 1]])
    v1 = np.column_stack([np.full(n, x1), poly[:, 0], poly[:, 1]])
    tris = triangulate_polygon_2d(poly)
    f0 = _orient_cap(v0, tris, np.array([-1.0, 0.0, 0.0]))
    f1 = _orient_cap(v1, tris, np.array([1.0, 0.0, 0.0])) + n
    k = np.arange(n)
    k1 = (k + 1) % n
    q1 = np.stack([k, k1, n + k1], -1)
    q2 = np.stack([k, n + k1, n + k], -1)
    c_yz = poly.mean(axis=0)
    if np.dot(np.cross(v0[1] - v0[0], v1[0] - v0[0]), np.array([0.0, poly[0, 0] - c_yz[0], poly[0, 1] - c_yz[1]])) < 0:
        q1, q2 = q1[:, ::-1], q2[:, ::-1]
    return np.vstack([v0, v1]), np.vstack([f0, f1, q1, q2])


# ------------------------------------------------------------------ Scene assembly
def build() -> P.Scene:
    scene = P.Scene(fps=FPS, background="#0d1016", look="film")

    # -------------------------------------------------------------- Studio Lighting Rig
    key_light = Light(kind="rectangle", size=(4.4, 3.4), casts_shadows=True, key="key_light")
    key_light.translation = (-4.8, -5.6, 6.2)
    key_light.color = (1.0, 0.94, 0.85)
    key_light.aim((0.2, 0.0, -0.2), illuminance=4.8)

    rim_light = Light(kind="rectangle", size=(7.2, 1.4), casts_shadows=False, key="rim_light")
    rim_light.translation = (3.8, 5.4, 4.8)
    rim_light.color = (0.58, 0.78, 1.0)
    rim_light.aim((0.0, 0.0, 0.1), illuminance=2.6)

    spec_card = Light(kind="rectangle", size=(3.8, 2.8), casts_shadows=False, key="spec_card")
    spec_card.translation = (-5.6, -4.8, 1.35)
    spec_card.color = (0.96, 0.96, 1.0)
    spec_card.aim((0.0, 0.0, 0.0), illuminance=2.3)

    rear_fill = Light(kind="rectangle", size=(3.4, 2.6), casts_shadows=False, key="rear_fill")
    rear_fill.translation = (1.0, -5.8, 1.8)
    rear_fill.color = (0.86, 0.92, 1.0)
    rear_fill.aim((2.9, 0.0, 0.0), illuminance=1.65)

    ambient = Light(kind="fill", key="ambient_fill")
    ambient.color, ambient.illuminance = (0.80, 0.86, 0.96), 0.17

    scene.add(*(P.Mobject(l) for l in (key_light, rim_light, spec_card, rear_fill, ambient)))

    # -------------------------------------------------------------- Procedural Slang Materials
    mat_barrel = P.ShaderMaterial(SHADER, "AnodizedMetal", albedo="#1c2028", metal=0.80, rough=0.30, pitch=0.022)
    mat_knurl = P.ShaderMaterial(SHADER, "AnodizedMetal", albedo="#14171e", metal=0.84, rough=0.25, pitch=0.015)
    mat_brass = P.ShaderMaterial(SHADER, "BrushedBrass", albedo="#d4a74b", rough=0.22, pitch=0.020)
    mat_sensor = P.ShaderMaterial(SHADER, "SensorSilicon", deep="#122034", tintA="#287a92", tintB="#4f398a", cell=0.030)

    PBR_CUTAWAY_BARREL = dict(color="#1c2028", metalness=0.80, roughness=0.30)
    PBR_CUTAWAY_KNURL = dict(color="#14171e", metalness=0.84, roughness=0.25)
    PBR_CHROME = dict(color="#d2d9e2", metalness=0.95, roughness=0.16)
    PBR_CRIMSON = dict(color="#c92b2b", metalness=0.36, roughness=0.30)
    PBR_BLADE = dict(color="#637084", metalness=0.87, roughness=0.22)
    PBR_CERAMIC = dict(color="#1e222a", metalness=0.25, roughness=0.52)

    # -------------------------------------------------------------- Trackers
    iris_close = P.ValueTracker(0.0, key="iris_close")
    front_explode = P.ValueTracker(0.0, key="front_explode")
    cutaway_lift = P.ValueTracker(0.0, key="cutaway_lift")
    rays_alpha = P.ValueTracker(0.0, key="rays_alpha")
    hud_alpha = P.ValueTracker(0.0, key="hud_alpha")

    f_number = 1.4 * (16.0 / 1.4) ** iris_close.value
    r_iris = X.maximum(
        R_IRIS_MIN,
        R_IRIS_MAX - (R_IRIS_MAX - R_IRIS_MIN) * (1.0 - (1.4 / f_number) ** 0.92) / (1.0 - (1.4 / 16.0) ** 0.92),
    )
    phi_blade = 2.0 * X.arcsin(X.clip((R_IRIS_MAX - r_iris) / (2.0 * R_PIVOT), 0.0, 0.99))

    pin_y = R_PIVOT + PIN_DY * X.cos(phi_blade) - PIN_DZ * X.sin(phi_blade)
    pin_z = PIN_DY * X.sin(phi_blade) + PIN_DZ * X.cos(phi_blade)
    delta_psi = X.arctan2(pin_z, pin_y) - PSI_0
    ring_turn = -math.radians(35.0) * iris_close.value

    half_ring = 0.5 * ring_turn
    ext_rot = (X.sin(half_ring), 0.0, 0.0, X.cos(half_ring))
    half_psi = 0.5 * delta_psi
    cam_rot = (X.sin(half_psi), 0.0, 0.0, X.cos(half_psi))

    # -------------------------------------------------------------- Studio Sweep
    sweep_v, sweep_f = make_studio_sweep()
    scene.add(P.Mesh(sweep_v, sweep_f, normals="smooth", crease=40 * P.DEGREES,
                     color="#1b2029", metalness=0.06, roughness=0.64, casts_shadows=False, key="studio_floor"))

    # -------------------------------------------------------------- Lens Barrel Profiles
    barrel_main_prof = [
        (-2.12, 1.24), (-2.12, 1.44), (-2.04, 1.50), (-1.82, 1.50),
        (-1.82, 1.46), (-0.42, 1.46), (-0.42, 1.42), (-0.06, 1.42),
        (-0.06, 1.24), (-0.45, 1.24), (-0.45, 1.18), (-1.78, 1.18),
        (-1.78, 1.24),
    ]
    barrel_rear_prof = [
        (0.32, 1.24), (0.32, 1.42), (0.48, 1.46), (1.70, 1.46),
        (1.76, 1.38), (1.76, 1.18), (0.38, 1.18), (0.38, 1.24),
    ]
    focus_knurl_prof = [(-1.66, 1.45), (-1.62, 1.515), (-0.64, 1.515), (-0.60, 1.45)]
    crimson_ring_prof = [(-1.81, 1.455), (-1.81, 1.512), (-1.73, 1.512), (-1.73, 1.455)]
    chrome_bezel_prof = [(-2.16, 1.14), (-2.16, 1.24), (-2.11, 1.28), (-2.04, 1.28), (-2.04, 1.14)]

    # Stationary lower-rear cutaway half
    th_lo0, th_lo1 = CUT_B - TAU, CUT_A
    stat_bar_v, stat_bar_f, stat_bar_n = join_meshes(
        revolve_closed_profile(barrel_main_prof, th_lo0, th_lo1, sides=64, exact_normals=True),
        revolve_closed_profile(barrel_rear_prof, th_lo0, th_lo1, sides=64, exact_normals=True),
    )
    stat_knurl_v, stat_knurl_f, stat_knurl_n = revolve_closed_profile(
        focus_knurl_prof, th_lo0, th_lo1, sides=160, flutes=56, flute_amp=0.022, flute_r_min=1.50, exact_normals=True
    )
    stat_crim_v, stat_crim_f, stat_crim_n = revolve_closed_profile(
        crimson_ring_prof, th_lo0, th_lo1, sides=56, exact_normals=True
    )
    stat_bez_v, stat_bez_f, stat_bez_n = revolve_closed_profile(
        chrome_bezel_prof, th_lo0, th_lo1, sides=56, exact_normals=True
    )

    scene.add(
        P.Mesh(stat_bar_v, stat_bar_f, normals=stat_bar_n, material=mat_barrel, color="#1c2028", key="barrel_low"),
        P.Mesh(stat_knurl_v, stat_knurl_f, normals=stat_knurl_n, material=mat_knurl, color="#14171e", key="knurl_low"),
        P.Mesh(stat_crim_v, stat_crim_f, normals=stat_crim_n, **PBR_CRIMSON, key="crimson_low"),
        P.Mesh(stat_bez_v, stat_bez_f, normals=stat_bez_n, **PBR_CHROME, key="bezel_low"),
    )

    # Lift-off upper-front cutaway barrel shell
    cut_bar_v, cut_bar_f, cut_bar_n = join_meshes(
        revolve_closed_profile(barrel_main_prof, CUT_A, CUT_B, sides=64, exact_normals=True),
        revolve_closed_profile(barrel_rear_prof, CUT_A, CUT_B, sides=64, exact_normals=True),
    )
    cut_knurl_v, cut_knurl_f, cut_knurl_n = revolve_closed_profile(
        focus_knurl_prof, CUT_A, CUT_B, sides=160, flutes=56, flute_amp=0.022, flute_r_min=1.50, exact_normals=True
    )
    cut_crim_v, cut_crim_f, cut_crim_n = revolve_closed_profile(
        crimson_ring_prof, CUT_A, CUT_B, sides=56, exact_normals=True
    )
    cut_bez_v, cut_bez_f, cut_bez_n = revolve_closed_profile(
        chrome_bezel_prof, CUT_A, CUT_B, sides=56, exact_normals=True
    )

    cutaway_opacity = X.clip(1.0 - 1.80 * X.maximum(cutaway_lift.value - 0.12, 0.0), 0.0, 1.0)
    cutaway_pos = (0.0, -0.45 * cutaway_lift.value, 2.1 * cutaway_lift.value)
    for key, (v, f, n), pbr in (
        ("cut_barrel", (cut_bar_v, cut_bar_f, cut_bar_n), PBR_CUTAWAY_BARREL),
        ("cut_knurl", (cut_knurl_v, cut_knurl_f, cut_knurl_n), PBR_CUTAWAY_KNURL),
        ("cut_crimson", (cut_crim_v, cut_crim_f, cut_crim_n), PBR_CRIMSON),
        ("cut_bezel", (cut_bez_v, cut_bez_f, cut_bez_n), PBR_CHROME),
    ):
        m = P.Mesh(v, f, normals=n, opacity=cutaway_opacity, **pbr, key=key)
        m.node.translation = cutaway_pos
        scene.add(m)

    # -------------------------------------------------------------- Consolidated Bench, Mount & Sensor Hardware
    rail_y, rail_z = 0.92, FLOOR_Z + 0.14
    dark_hw_parts = [
        make_cradle_bracket_mesh(-0.88, 0.42, R_BARREL + 0.015, FLOOR_Z),
        make_cradle_bracket_mesh(1.18, 0.46, R_BARREL + 0.015, FLOOR_Z),
        make_box_raw(0.32, 0.56, abs(FLOOR_Z) - 0.72, (SENSOR_X + 0.17, 0.0, FLOOR_Z + 0.5 * (abs(FLOOR_Z) - 0.72) + 0.06)),
        make_box_raw(0.68, 2.18, 0.18, (SENSOR_X + 0.17, 0.0, FLOOR_Z + 0.09)),
    ]
    for sy in (-1.0, 1.0):
        for sx in (-5.05, 4.55):
            dark_hw_parts.append(make_box_raw(0.24, 0.34, 0.28, (sx, sy * rail_y, FLOOR_Z + 0.14)))
    dhw_v, dhw_f = join_meshes(*dark_hw_parts)
    scene.add(P.Mesh(dhw_v, dhw_f, normals="smooth", crease=28 * P.DEGREES,
                     color="#181c23", metalness=0.76, roughness=0.34, key="bench_hardware"))

    chrome_parts = [
        make_cylinder_x(-5.05, 4.55, 0.055, -rail_y, rail_z, sides=20),
        make_cylinder_x(-5.05, 4.55, 0.055, rail_y, rail_z, sides=20),
    ]
    for k in range(3):
        a0 = math.radians(20.0 + k * 120.0)
        chrome_parts.append(revolve_closed_profile([(2.03, 1.06), (2.03, 1.24), (2.11, 1.24), (2.11, 1.06)],
                                                   a0, a0 + math.radians(48.0), sides=14))
    for k in range(N_BLADES):
        th_k = k * TAU / N_BLADES
        chrome_parts.append(make_cylinder_x(-0.075, 0.035, 0.036, R_PIVOT * math.cos(th_k), R_PIVOT * math.sin(th_k), sides=16))
    chr_v, chr_f = join_meshes(*chrome_parts)
    scene.add(P.Mesh(chr_v, chr_f, normals="smooth", crease=28 * P.DEGREES, **PBR_CHROME, key="chrome_hardware"))

    bayonet_prof = [(1.74, 1.06), (1.74, 1.38), (1.84, 1.42), (1.98, 1.42), (2.04, 1.34), (2.04, 1.06)]
    front_bezel_prof = [(-0.062, 1.15), (-0.062, 1.245), (-0.036, 1.245), (-0.036, 1.15)]
    brass_parts = [
        revolve_closed_profile(bayonet_prof, 0.0, TAU, sides=88),
        revolve_closed_profile(front_bezel_prof, 0.0, TAU, sides=88),
        make_box_raw(2.30, 1.72, 0.07, (0.15, 0.0, FLOOR_Z + 0.035)),
        make_box_raw(0.72, 0.24, 0.22, (SENSOR_X + 0.17, 0.0, FLOOR_Z + 0.12)),
        make_box_raw(0.025, 0.05, 1.12, (SENSOR_X + 0.005, -0.80, 0.0)),
        make_box_raw(0.025, 0.05, 1.12, (SENSOR_X + 0.005, 0.80, 0.0)),
        make_box_raw(0.025, 1.64, 0.05, (SENSOR_X + 0.005, 0.0, -0.55)),
        make_box_raw(0.025, 1.64, 0.05, (SENSOR_X + 0.005, 0.0, 0.55)),
    ]
    brs_v, brs_f = join_meshes(*brass_parts)
    scene.add(P.Mesh(brs_v, brs_f, normals="smooth", crease=28 * P.DEGREES,
                     material=mat_brass, color="#d4a74b", key="brass_hardware"))

    sens_housing = P.Box(0.28, 2.08, 1.56, bevel=0.045, material=mat_barrel, color="#1c2028", key="sensor_housing")
    sens_housing.move_to((SENSOR_X + 0.17, 0.0, 0.0))
    sens_ceramic = P.Box(0.08, 1.78, 1.28, bevel=0.015, **PBR_CERAMIC, key="sensor_ceramic")
    sens_ceramic.move_to((SENSOR_X + 0.03, 0.0, 0.0))
    sens_die = P.Box(0.03, 1.48, 0.99, bevel=0.004, material=mat_sensor, color="#193b52", key="sensor_silicon")
    sens_die.move_to((SENSOR_X + 0.002, 0.0, 0.0))

    idx_a = math.radians(172.0)
    mount_dot = P.Sphere(radius=0.055, **PBR_CRIMSON, key="mount_dot").move_to((1.66, -1.46, 0.14))
    ap_index = P.Box(0.08, 0.045, 0.045, bevel=0.008, **PBR_CRIMSON, key="ap_index_mark")
    ap_index.move_to((0.35, 1.48 * math.cos(idx_a), 1.48 * math.sin(idx_a)))
    scene.add(sens_housing, sens_ceramic, sens_die, mount_dot, ap_index)

    # -------------------------------------------------------------- Rotating Aperture Ring & Index Pips
    ap_ring_prof = [(0.06, 1.24), (0.06, 1.45), (0.09, 1.525), (0.27, 1.525), (0.30, 1.45), (0.30, 1.24)]
    ap_v, ap_f, ap_n = revolve_closed_profile(ap_ring_prof, 0.0, TAU, sides=192,
                                              flutes=64, flute_amp=0.024, flute_r_min=1.51, exact_normals=True)
    ap_ring = P.Mesh(ap_v, ap_f, normals=ap_n, material=mat_knurl, color="#14171e", key="aperture_ring")
    ap_ring.node.rotation = ext_rot

    ap_brass_v, ap_brass_f = revolve_closed_profile([(0.05, 1.38), (0.05, 1.475), (0.09, 1.475), (0.09, 1.38)], 0.0, TAU, sides=80)
    ap_brass = P.Mesh(ap_brass_v, ap_brass_f, normals="smooth", crease=28 * P.DEGREES,
                      material=mat_brass, color="#d4a74b", key="aperture_brass_trim")
    ap_brass.node.rotation = ext_rot

    ivory_pips = [make_sphere_raw((0.18, 1.548 * math.cos(math.radians(172.0 + k * 5.0)),
                                   1.548 * math.sin(math.radians(172.0 + k * 5.0))), 0.025) for k in range(1, 8)]
    ip_v, ip_f = join_meshes(*ivory_pips)
    ivory_pip_mesh = P.Mesh(ip_v, ip_f, normals="smooth", color="#f4efe6", metalness=0.1, roughness=0.32, key="fstop_pips")
    ivory_pip_mesh.node.rotation = ext_rot

    gp_v, gp_f = make_sphere_raw((0.18, 1.548 * math.cos(idx_a), 1.548 * math.sin(idx_a)), 0.028)
    gold_pip_mesh = P.Mesh(gp_v, gp_f, normals="smooth", color="#ffb84d", metalness=0.2, roughness=0.25, key="fstop_pip_0")
    gold_pip_mesh.node.rotation = ext_rot
    scene.add(ap_ring, ap_brass, ivory_pip_mesh, gold_pip_mesh)

    # -------------------------------------------------------------- 9-Blade Curved Shingled Iris + Brass Cam Ring
    cam_v, cam_f = make_slotted_cam_ring_mesh()
    cam_ring = P.Mesh(cam_v, cam_f, normals="smooth", crease=24 * P.DEGREES,
                      material=mat_brass, color="#d4a74b", key="brass_cam_ring")
    cam_ring.node.rotation = cam_rot
    scene.add(cam_ring)

    blade_v, blade_f = make_iris_blade_mesh()
    pin_local_v, pin_local_f = make_cylinder_x(-0.045, 0.115, 0.032, PIN_DY, PIN_DZ, sides=16)

    for k in range(N_BLADES):
        th_k = k * TAU / N_BLADES
        py_k, pz_k = R_PIVOT * math.cos(th_k), R_PIVOT * math.sin(th_k)
        half_k = 0.5 * (th_k + phi_blade)
        rot_k = (X.sin(half_k), 0.0, 0.0, X.cos(half_k))

        blade = P.Mesh(blade_v, blade_f, normals="smooth", crease=28 * P.DEGREES, **PBR_BLADE, key=f"iris_blade_{k}")
        blade.node.translation = (0.0, py_k, pz_k)
        blade.node.rotation = rot_k

        cam_pin = P.Mesh(pin_local_v, pin_local_f, normals="smooth", crease=28 * P.DEGREES,
                         material=mat_brass, color="#d4a74b", key=f"cam_pin_{k}")
        cam_pin.node.translation = (0.0, py_k, pz_k)
        cam_pin.node.rotation = rot_k
        scene.add(blade, cam_pin)

    # -------------------------------------------------------------- 6-Element Double-Gauss Optical Glass Stack
    GLASS_FRONT = [
        (-1.78, -1.44, 1.12,  0.24, -0.08),
        (-1.26, -0.96, 1.03,  0.17, -0.05),
        (-0.82, -0.56, 0.92,  0.07, -0.19),
    ]
    GLASS_REAR = [
        (0.54,  0.80, 0.92, -0.19,  0.07),
        (0.92,  1.28, 1.02,  0.14,  0.16),
        (1.40,  1.66, 0.95,  0.06,  0.15),
    ]

    front_dx = -2.65 * front_explode.value

    def add_glass_group(specs, tag, translate_x=None):
        bodies, rims, cells = [], [], []
        for xf, xb, r_el, bf, bb in specs:
            body, rim = make_glass_lens_mesh(xf, xb, r_el, bf, bb)
            bodies.append(body)
            rims.append(rim)
            ret_prof = [(xf + 0.02, r_el + 0.008), (xf + 0.02, r_el + 0.07),
                        (xb - 0.02, r_el + 0.07), (xb - 0.02, r_el + 0.008)]
            cells.append(revolve_closed_profile(ret_prof, th_lo0, th_lo1, sides=48))
        bv, bf = join_meshes(*bodies)
        rv, rf = join_meshes(*rims)
        cv, cf = join_meshes(*cells)
        g_mesh = P.Mesh(bv, bf, normals="smooth", crease=45 * P.DEGREES, color="#48dce8",
                        metalness=0.12, roughness=0.02, opacity=0.055,
                        double_sided=True, casts_shadows=False, key=f"glass_{tag}")
        r_mesh = P.Mesh(rv, rf, normals="smooth", crease=35 * P.DEGREES, color="#8ee2ee",
                        metalness=0.18, roughness=0.16, opacity=0.20,
                        double_sided=True, casts_shadows=False, key=f"glass_rim_{tag}")
        c_mesh = P.Mesh(cv, cf, normals="smooth", crease=28 * P.DEGREES, color="#232832",
                        metalness=0.75, roughness=0.35, key=f"glass_cell_{tag}")
        if translate_x is not None:
            for obj in (g_mesh, r_mesh, c_mesh):
                obj.node.translation = (translate_x, 0.0, 0.0)
        scene.add(g_mesh, r_mesh, c_mesh)

    add_glass_group(GLASS_FRONT, "front", translate_x=front_dx)
    add_glass_group(GLASS_REAR, "rear")

    # -------------------------------------------------------------- Part 4: Optical Rays, Cones & Sensor CoC
    GOLD_HEX, GOLD_EMIT = "#ffbe4f", (2.9, 1.80, 0.44)
    CYAN_HEX, CYAN_EMIT = "#3ce0ff", (0.32, 2.00, 2.85)

    def add_point_source(pos, hex_col, emit_rgb, name):
        orb = P.Sphere(radius=0.115, color=hex_col, roughness=0.1, metalness=0.0,
                       opacity=rays_alpha.value, casts_shadows=False, key=f"{name}_orb").move_to(pos)
        orb.node.emission = tuple(c * rays_alpha.value for c in emit_rgb)
        halo = P.Sphere(radius=0.23, color=hex_col, roughness=0.2, metalness=0.0,
                        opacity=0.28 * rays_alpha.value, casts_shadows=False, key=f"{name}_halo").move_to(pos)
        halo.node.emission = tuple(c * 0.75 * rays_alpha.value for c in emit_rgb)
        scene.add(orb, halo)

    add_point_source(SRC_A, GOLD_HEX, GOLD_EMIT, "src_gold")
    add_point_source(SRC_B, CYAN_HEX, CYAN_EMIT, "src_cyan")

    X_FRONT_LENS, X_REAR_LENS = -1.60, 1.50

    def ray_waypoints(src, foc, ay, az):
        t_f = (X_FRONT_LENS - src[0]) / (0.0 - src[0])
        y_f = src[1] + t_f * (ay * 1.08 - src[1])
        z_f = src[2] + t_f * (az * 1.08 - src[2])
        t_r = X_REAR_LENS / foc[0]
        y_r = ay * (1.0 - t_r * 0.78) + t_r * 0.78 * foc[1]
        z_r = az * (1.0 - t_r * 0.78) + t_r * 0.78 * foc[2]
        t_s = SENSOR_X / foc[0]
        y_s = ay * (1.0 - t_s) + t_s * foc[1]
        z_s = az * (1.0 - t_s) + t_s * foc[2]
        return (src, (X_FRONT_LENS, y_f, z_f), (-0.04, ay, az), (0.02, ay, az), (X_REAR_LENS, y_r, z_r), (SENSOR_X - 0.016, y_s, z_s))

    def add_light_cone(src, foc, hex_col, emit_rgb, name, is_incoming):
        if is_incoming:
            def fn_in(u, v):
                ang = TAU * v
                ay, az = (R_IRIS_MAX * 0.92) * X.cos(ang), (R_IRIS_MAX * 0.92) * X.sin(ang)
                p0, p1, p2, _, _, _ = ray_waypoints(src, foc, ay, az)
                w1 = X.clip(u / 0.5, 0.0, 1.0)
                w2 = X.clip((u - 0.5) / 0.5, 0.0, 1.0)
                return tuple(X.where(u <= 0.5, p0[k] + w1 * (p1[k] - p0[k]), p1[k] + w2 * (p2[k] - p1[k])) for k in range(3))

            cone = P.ParametricSurface(fn_in, u_range=(0.0, 1.0), v_range=(0.0, 1.0), resolution=(4, 28),
                                       color=hex_col, roughness=0.2, casts_shadows=False, double_sided=True, key=f"{name}_in_cone")
            cone.node.opacity = 0.08 * rays_alpha.value
            cone.node.emission = tuple(c * 0.65 * rays_alpha.value for c in emit_rgb)
        else:
            def fn_out(u, v):
                ang = TAU * v
                ay, az = (r_iris * 0.94) * X.cos(ang), (r_iris * 0.94) * X.sin(ang)
                _, _, _, p2, p3, p4 = ray_waypoints(src, foc, ay, az)
                w1 = X.clip(u / 0.5, 0.0, 1.0)
                w2 = X.clip((u - 0.5) / 0.5, 0.0, 1.0)
                return tuple(X.where(u <= 0.5, p2[k] + w1 * (p3[k] - p2[k]), p3[k] + w2 * (p4[k] - p3[k])) for k in range(3))

            cone = P.ParametricSurface(fn_out, u_range=(0.0, 1.0), v_range=(0.0, 1.0), resolution=(4, 28),
                                       color=hex_col, roughness=0.2, casts_shadows=False, double_sided=True, key=f"{name}_out_cone")
            cone.node.opacity = 0.165 * rays_alpha.value
            cone.node.emission = tuple(c * 0.92 * rays_alpha.value for c in emit_rgb)
        scene.add(cone)

    add_light_cone(SRC_A, FOC_A, GOLD_HEX, GOLD_EMIT, "gold", True)
    add_light_cone(SRC_A, FOC_A, GOLD_HEX, GOLD_EMIT, "gold", False)
    add_light_cone(SRC_B, FOC_B, CYAN_HEX, CYAN_EMIT, "cyan", True)
    add_light_cone(SRC_B, FOC_B, CYAN_HEX, CYAN_EMIT, "cyan", False)

    RAY_RINGS = (
        (0.00, 1, 0.0),
        (0.24, 4, 0.25),
        (0.54, 4, 0.0),
        (0.84, 6, 0.15),
    )

    def add_ray_rings(src, foc, hex_col, emit_rgb, tag):
        for r_idx, (frac, count, phase) in enumerate(RAY_RINGS):
            r_rad = frac * R_IRIS_MAX
            trans = X.smoothstep(r_iris, over=(r_rad - 0.045, r_rad + 0.025)) if r_rad > 0.01 else 1.0
            in_parts, out_parts = [], []
            for j in range(count):
                ang = phase + j * TAU / count
                ay, az = r_rad * math.cos(ang), r_rad * math.sin(ang)
                p0, p1, p2_in, p2_out, p3, p4 = ray_waypoints(src, foc, ay, az)
                in_parts.append(make_tube_segment(p0, p1, 0.012))
                in_parts.append(make_tube_segment(p1, p2_in, 0.012))
                out_parts.append(make_tube_segment(p2_out, p3, 0.0135))
                out_parts.append(make_tube_segment(p3, p4, 0.0135))
            iv, if_ = join_meshes(*in_parts)
            ov, of_ = join_meshes(*out_parts)
            in_mesh = P.Mesh(iv, if_, normals="smooth", color=hex_col, roughness=0.2,
                             opacity=rays_alpha.value * (0.38 + 0.54 * trans),
                             casts_shadows=False, key=f"{tag}_in_{r_idx}")
            in_mesh.node.emission = tuple(c * (0.40 + 0.60 * trans) * rays_alpha.value for c in emit_rgb)

            out_mesh = P.Mesh(ov, of_, normals="smooth", color=hex_col, roughness=0.2,
                              opacity=rays_alpha.value * trans * 0.96,
                              casts_shadows=False, key=f"{tag}_out_{r_idx}")
            out_mesh.node.emission = tuple(c * trans * rays_alpha.value for c in emit_rgb)
            scene.add(in_mesh, out_mesh)

    add_ray_rings(SRC_A, FOC_A, GOLD_HEX, GOLD_EMIT, "gold_ray")
    add_ray_rings(SRC_B, FOC_B, CYAN_HEX, CYAN_EMIT, "cyan_ray")

    # 3) Sensor Image Spots right on the CMOS Silicon Die (x = SENSOR_X - 0.018)!
    flux_share = (r_iris / R_IRIS_MAX) ** 0.55
    gold_core = P.Cylinder(radius=0.040, height=0.010, direction=P.RIGHT, color=GOLD_HEX,
                           casts_shadows=False, key="sensor_gold_core").move_to((SENSOR_X - 0.018, 0.0, FOC_A[2]))
    gold_core.node.opacity = rays_alpha.value
    gold_core.node.emission = tuple(c * (0.85 + 0.70 * flux_share) * rays_alpha.value for c in GOLD_EMIT)

    gold_glow = P.Cylinder(radius=0.072 + 0.052 * flux_share, height=0.008, direction=P.RIGHT, color=GOLD_HEX,
                           casts_shadows=False, key="sensor_gold_glow").move_to((SENSOR_X - 0.017, 0.0, FOC_A[2]))
    gold_glow.node.opacity = 0.42 * flux_share * rays_alpha.value
    gold_glow.node.emission = tuple(c * 0.95 * flux_share * rays_alpha.value for c in GOLD_EMIT)

    coc_r = X.maximum(0.034, COC_FACTOR * r_iris)
    coc_intensity = 0.50 + 1.10 * (1.0 - (r_iris - R_IRIS_MIN) / (R_IRIS_MAX - R_IRIS_MIN))

    cyan_disc = P.Cylinder(radius=coc_r, height=0.008, direction=P.RIGHT, color=CYAN_HEX,
                           casts_shadows=False, key="sensor_cyan_coc").move_to((SENSOR_X - 0.018, 0.0, SENS_B_Z))
    cyan_disc.node.opacity = X.clip((0.40 + 0.56 * (1.0 - r_iris / R_IRIS_MAX)) * rays_alpha.value, 0.0, 1.0)
    cyan_disc.node.emission = tuple(c * coc_intensity * rays_alpha.value for c in CYAN_EMIT)

    def coc_ring_fn(u, v):
        ang = TAU * u
        rr = coc_r * (0.86 + 0.14 * v)
        return (SENSOR_X - 0.022, rr * X.cos(ang), SENS_B_Z + rr * X.sin(ang))

    cyan_ring = P.ParametricSurface(coc_ring_fn, u_range=(0.0, 1.0), v_range=(0.0, 1.0), resolution=(36, 1),
                                    color=CYAN_HEX, roughness=0.1, casts_shadows=False, double_sided=True,
                                    key="sensor_cyan_ring")
    cyan_ring.node.opacity = 0.90 * rays_alpha.value
    cyan_ring.node.emission = tuple(c * 1.25 * rays_alpha.value for c in CYAN_EMIT)
    scene.add(gold_core, gold_glow, cyan_disc, cyan_ring)

    # -------------------------------------------------------------- Minimal Architectural f-Stop Readout (Parts 3 & 4)
    HUD_INK, HUD_MUTE, HUD_ACCENT = "#e6ebf2", "#8a94a6", "#ffb84d"
    f_val = P.DecimalNumber(f_number, num_decimal_places=1, value_range=(1.4, 16.0),
                            font_size=38, color=HUD_INK, key="fstop_num")
    f_readout = P.Readout(P.MathTex(r"f /", font_size=38, color=HUD_MUTE), " ", f_val, key="fstop_readout")
    f_readout.move_to((-5.62, 3.16, 0.0))

    bar_x0, bar_x1, bar_y = -6.38, -4.48, 2.68
    scale_line = P.Line((bar_x0, bar_y, 0.0), (bar_x1, bar_y, 0.0), color=HUD_MUTE, stroke_width=2.0, key="fstop_bar")
    ticks = []
    for idx, st in enumerate((1.4, 2.0, 2.8, 4.0, 5.6, 8.0, 11.0, 16.0)):
        u_st = math.log(st / 1.4) / math.log(16.0 / 1.4)
        tx = bar_x0 + u_st * (bar_x1 - bar_x0)
        h_t = 0.13 if idx in (0, 3, 7) else 0.08
        ticks.append(P.Line((tx, bar_y - h_t * 0.5, 0.0), (tx, bar_y + h_t * 0.5, 0.0),
                            color=HUD_MUTE, stroke_width=1.8, key=f"tick_{idx}"))
    scale_dot = P.Dot((bar_x0 + iris_close.value * (bar_x1 - bar_x0), bar_y, 0.0),
                      radius=0.068, color=HUD_ACCENT, key="fstop_dot")

    hud = P.VGroup(f_readout, scale_line, *ticks, scale_dot)
    hud.set_opacity(hud_alpha.value)
    scene.add(hud)

    # -------------------------------------------------------------- NEW: Live Face-On 3:2 Sensor View Inset (Part 4)
    # Shows face-on what the 3D CMOS wafer captures: overall ambient exposure darkening, the razor-sharp
    # warm gold in-focus point, and the shrinking 9-sided curved-blade cyan bokeh polygon!
    cam = scene.camera
    cam.set(look_at=(-0.25, 0.0, -0.05), distance=7.4, azimuth=-146 * P.DEGREES, elevation=14 * P.DEGREES, fov=34 * P.DEGREES)

    sv_cx, sv_cy = 5.05, 2.48
    sv_w, sv_h = 2.76, 1.84  # exact 3:2 full-frame aspect ratio
    sv_center = (sv_cx, sv_cy, 0.0)
    sv_clip = P.RoundedRectangle(corner_radius=0.06, width=sv_w, height=sv_h, stroke_width=0).move_to(sv_center)

    # Dark base + live ambient exposure wash (dims visibly as aperture stops down f/1.4 -> f/16)
    sv_bg = P.Rectangle(width=sv_w, height=sv_h, fill_color="#090e16", fill_opacity=0.94, stroke_width=0).move_to(sv_center)
    exp_level = 0.05 + 0.42 * (r_iris / R_IRIS_MAX) ** 1.15
    sv_ambient = P.Rectangle(
        width=sv_w, height=sv_h,
        fill_color=P.RadialGradient(("#2a425e", 1.0), ("#0e1726", 0.35)),
        fill_opacity=exp_level, stroke_width=0,
    ).move_to(sv_center)

    # Subtle viewfinder rule-of-thirds / center crosshairs
    sv_grid = []
    for dx in (-sv_w / 6.0, sv_w / 6.0):
        sv_grid.append(P.Line((sv_cx + dx, sv_cy - sv_h * 0.5, 0.0), (sv_cx + dx, sv_cy + sv_h * 0.5, 0.0),
                              color="#8aa0bc", stroke_width=0.9, stroke_opacity=0.14))
    for dy in (-sv_h / 6.0, sv_h / 6.0):
        sv_grid.append(P.Line((sv_cx - sv_w * 0.5, sv_cy + dy, 0.0), (sv_cx + sv_w * 0.5, sv_cy + dy, 0.0),
                              color="#8aa0bc", stroke_width=0.9, stroke_opacity=0.14))

    # In-focus warm gold star (exact vertical map from 3D sensor: FOC_A[2] / 0.99 * sv_h)
    gold_pt = (sv_cx, sv_cy + (FOC_A[2] / 0.99) * sv_h, 0.0)
    sv_gold_halo = P.Circle(
        0.24, fill_color=P.RadialGradient(("#ffbe4f", 0.78), ("#ffbe4f", 0.0)),
        fill_opacity=0.28 + 0.72 * flux_share, stroke_width=0,
    ).move_to(gold_pt)
    sv_gold_core = P.Circle(0.050, fill_color="#fff4d2", fill_opacity=0.98, stroke_width=0).move_to(gold_pt)

    # Out-of-focus cool cyan 9-sided curved-blade bokeh polygon (kept comfortably inside the 3:2 frame at f/1.4!)
    cyan_pt = (sv_cx, sv_cy + 0.30, 0.0)
    bokeh_r = (coc_r / 0.99) * sv_h * 0.86  # ~0.485 at f/1.4 (unclipped!) -> ~0.054 at f/16!
    bokeh_fill_op = X.clip(0.24 + 0.68 * (1.0 - r_iris / R_IRIS_MAX), 0.0, 0.96)
    sv_cyan_fill = P.RegularPolygon(9, radius=1.0, fill_color=CYAN_HEX, fill_opacity=bokeh_fill_op,
                                    stroke_width=0).round_corners(0.24).move_to(cyan_pt)
    sv_cyan_fill.scale(bokeh_r, about_point=cyan_pt)

    sv_cyan_rim = P.RegularPolygon(9, radius=1.0, fill_opacity=0.0, stroke_color="#a8f5ff",
                                   stroke_width=2.6, stroke_opacity=0.88).round_corners(0.24).move_to(cyan_pt)
    sv_cyan_rim.scale(bokeh_r, about_point=cyan_pt)

    sv_cyan_core = P.Circle(
        0.044, fill_color="#e6fbff",
        fill_opacity=X.smoothstep(iris_close.value, over=(0.68, 1.0)), stroke_width=0,
    ).move_to(cyan_pt)

    sv_interior = P.Layer(sv_bg, sv_ambient, *sv_grid, sv_gold_halo, sv_gold_core,
                          sv_cyan_fill, sv_cyan_rim, sv_cyan_core, clip=sv_clip, key="sensor_view_interior")

    # Crisp viewfinder border + 4 corner brackets + clean minimal "SENSOR" label above frame
    sv_border = P.RoundedRectangle(corner_radius=0.06, width=sv_w, height=sv_h,
                                   fill_opacity=0.0, stroke_color="#495466", stroke_width=1.6).move_to(sv_center)
    sv_brackets = []
    arm = 0.22
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            cx_b, cy_b = sv_cx + sx * (sv_w * 0.5 - 0.08), sv_cy + sy * (sv_h * 0.5 - 0.08)
            sv_brackets.append(P.Line((cx_b, cy_b, 0.0), (cx_b - sx * arm, cy_b, 0.0), color=HUD_MUTE, stroke_width=1.8))
            sv_brackets.append(P.Line((cx_b, cy_b, 0.0), (cx_b, cy_b - sy * arm, 0.0), color=HUD_MUTE, stroke_width=1.8))

    sv_label = P.Text("SENSOR", font_size=18, color=HUD_MUTE, key="sensor_view_label")
    sv_label.move_to((sv_cx - sv_w * 0.5 + 0.48, sv_cy + sv_h * 0.5 + 0.18, 0.0))

    # Delicate projected leader line tying the inset directly down to the 3D CMOS sensor's top edge
    sens_top_2d = cam.project((SENSOR_X, 0.0, 0.56))
    leader_start = (sv_cx - 0.18, sv_cy - sv_h * 0.5 - 0.03, 0.0)
    sv_leader = P.Line(leader_start, sens_top_2d, color="#6d7a8f", stroke_width=1.5, key="sensor_view_leader")
    sv_anchor = P.Dot(sens_top_2d, radius=0.048, color="#8fa0b8", key="sensor_view_anchor")

    sensor_inset = P.Layer(sv_interior, sv_border, *sv_brackets, sv_label, sv_leader, sv_anchor, key="sensor_view_hud")
    sensor_inset.set_opacity(rays_alpha.value)
    scene.add(sensor_inset)

    # -------------------------------------------------------------- 42-Second Camera & Mechanical Choreography
    # PART 1 (0.0 - 7.5 s): Hero Reveal & Opening Iris Breath
    scene.play(
        cam.animate(run_time=7.5, rate_func=P.ease_in_out_sine).set(
            look_at=(0.25, 0.0, -0.04), distance=8.3, azimuth=-108 * P.DEGREES, elevation=18 * P.DEGREES,
        ),
        P.Sequential(
            P.Wait(1.6),
            iris_close.animate(run_time=2.2, rate_func=P.ease_in_out_cubic).set_value(0.72),
            P.Wait(0.5),
            iris_close.animate(run_time=2.0, rate_func=P.ease_in_out_cubic).set_value(0.0),
        ),
    )

    # PART 2 (7.5 - 14.0 s): Precision Cutaway Unveil
    scene.play(
        cutaway_lift.animate(run_time=3.5, rate_func=P.ease_in_out_cubic).set_value(1.0),
        cam.animate(run_time=5.5, rate_func=P.ease_in_out_sine).set(
            look_at=(0.45, 0.0, -0.04), distance=8.9, azimuth=-96 * P.DEGREES, elevation=21 * P.DEGREES,
        ),
    )
    scene.wait(1.0)  # 13.0 -> 14.0 s

    # PART 3 (14.0 - 24.2 s): Mechanical Close-Up of the 9-Blade Iris
    scene.play(
        front_explode.animate(run_time=2.2, rate_func=P.ease_in_out_cubic).set_value(1.0),
        cam.animate(run_time=2.5, rate_func=P.ease_in_out_cubic).set(
            look_at=(0.04, 0.0, 0.0), distance=4.65, azimuth=-128 * P.DEGREES, elevation=12 * P.DEGREES, fov=32 * P.DEGREES,
        ),
        hud_alpha.animate(run_time=1.0).set_value(1.0).at(15.2),
    )
    scene.play(
        cam.animate(run_time=5.5, rate_func=P.ease_in_out_sine).orbit(10 * P.DEGREES, 2 * P.DEGREES),
        P.Sequential(
            iris_close.animate(run_time=2.9, rate_func=P.ease_in_out_cubic).set_value(1.0),
            P.Wait(0.9),
            iris_close.animate(run_time=1.7, rate_func=P.ease_in_out_cubic).set_value(0.0),
        ),
    )
    scene.play(
        front_explode.animate(run_time=1.8, rate_func=P.ease_in_out_cubic).set_value(0.0),
        cam.animate(run_time=2.2, rate_func=P.ease_in_out_cubic).set(
            look_at=(-0.15, 0.0, 0.02), distance=11.0, azimuth=-104 * P.DEGREES, elevation=16 * P.DEGREES, fov=36 * P.DEGREES,
        ),
    )

    # PART 4 (24.2 - 36.2 s): Optical Physics — Light Cones, Blocked Rays & Depth of Field on CMOS Sensor
    scene.play(
        rays_alpha.animate(run_time=1.6, rate_func=P.ease_out_cubic).set_value(1.0),
        cam.animate(run_time=2.4, rate_func=P.ease_in_out_sine).set(
            look_at=(0.05, 0.0, 0.02), distance=10.6, azimuth=-106 * P.DEGREES, elevation=16 * P.DEGREES,
        ),
    )
    scene.wait(0.8)

    scene.play(
        iris_close.animate(run_time=4.4, rate_func=P.ease_in_out_cubic).set_value(1.0),
        cam.animate(run_time=4.8, rate_func=P.ease_in_out_sine).set(
            look_at=(0.35, 0.0, 0.02), distance=9.8, azimuth=-111 * P.DEGREES, elevation=15 * P.DEGREES,
        ),
    )
    scene.wait(1.3)

    scene.play(
        iris_close.animate(run_time=2.2, rate_func=P.ease_in_out_cubic).set_value(0.0),
        cam.animate(run_time=2.5, rate_func=P.ease_in_out_sine).set(
            look_at=(0.15, 0.0, 0.02), distance=10.2, azimuth=-106 * P.DEGREES, elevation=16 * P.DEGREES,
        ),
    )

    # PART 5 (36.2 - 42.0 s): Reassembly & Final Hero Silhouette
    scene.play(
        rays_alpha.animate(run_time=1.2, rate_func=P.ease_in_cubic).set_value(0.0),
        hud_alpha.animate(run_time=1.0, rate_func=P.ease_in_cubic).set_value(0.0),
    )
    scene.play(
        cutaway_lift.animate(run_time=2.6, rate_func=P.ease_in_out_cubic).set_value(0.0),
        iris_close.animate(run_time=2.4, rate_func=P.ease_in_out_cubic).set_value(0.28),
        cam.animate(run_time=4.2, rate_func=P.ease_in_out_sine).set(
            look_at=(-0.10, 0.0, -0.04), distance=7.8, azimuth=-130 * P.DEGREES, elevation=15 * P.DEGREES, fov=34 * P.DEGREES,
        ),
    )
    scene.wait(0.6)

    return scene


if __name__ == "__main__":
    P.run(build())
