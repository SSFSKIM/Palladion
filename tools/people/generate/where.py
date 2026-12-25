"""What place of a figure lies under a spot of its close picture by `shot.py` (frame 36), in the figure's own metres:

    python3 where.py thing.glb thing.act.py 1065,547 840,558          pixels of 1920 x 1080

and which way the surface looks there. An eye, a handle, a mouth is pointed at in the picture and written into the card."""

import runpy
import sys

import numpy as np

import glb

source, act, *spots = sys.argv[1:]
points, faces, _, _ = glb.Glb(source).mesh()
points = points @ np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]]).T
said = runpy.run_path(act)
turn, half = np.radians(said["TURN"]), np.tan(np.radians(12))
c, s = np.cos(turn), np.sin(turn)
points = points @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]).T
face = np.array([c * said["FACE"][0] - s * said["FACE"][1], s * said["FACE"][0] + c * said["FACE"][1], said["FACE"][2]])
az, el = np.radians(-104), np.radians(2)
back = np.array([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)])
eye = face + back * said["HEAD"] / 2 / half
right = np.cross((0, 0, 1.0), back)
right /= np.linalg.norm(right)
up = np.cross(back, right)
a, b, d = points[faces[:, 0]], points[faces[:, 1]], points[faces[:, 2]]
n = np.cross(b - a, d - a)
for spot in spots:
    x, y = map(float, spot.split(","))
    way = -back + half * (right * (x - 960) / 540 - up * (y - 540) / 540)
    t = np.einsum("ij,ij->i", a - eye, n) / np.where(abs(n @ way) < 1e-15, 1e-15, n @ way)
    p = eye + t[:, None] * way
    inside = np.all([np.einsum("ij,ij->i", np.cross(v - u, p - u), n) >= 0 for u, v in ((a, b), (b, d), (d, a))], 0) & (t > 0)
    k = np.flatnonzero(inside)[t[inside].argmin()]
    q, m = p[k], n[k] / np.linalg.norm(n[k])
    near = np.linalg.norm((a + b + d) / 3 - q, axis=1) < 0.03 * np.ptp(points[:, 2])
    m = n[near & (n @ m > 0)].sum(0)
    m /= np.linalg.norm(m)
    home = lambda v: (np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]]) @ v).round(4).tolist()  # noqa: E731
    print(spot, "at", home(q), "looks", home(m))
