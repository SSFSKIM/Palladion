"""stage_scene.py STAGE INSTANT WIRE [NEARER [SECONDS]]: one instant of a stage (spikes/film-light/stage.md: triangles, materials, lamps and a camera as plain
arrays) as a scene of one frame, clear solids among its things; `pld-ir build WIRE -o PACKAGE` makes a package of it. So a frame of the
engine's can lie beside a picture that the study of clear solids took hours over, of the same triangles in the same light
(docs/doperpowers/ledgers/2026-12-25-3d-picture-study-14-clear-solids.md). NEARER: the picture's middle, so many times as large. With SECONDS it
is no longer one frame, and the camera moves aside, by a tenth of its distance in each."""
import math
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "python"))

from palladion.core import Camera, Light, Scene, Surface  # noqa: E402
from palladion.core.nodes import ClearBody  # noqa: E402


def rotation(x, z) -> tuple:
    """The turn (x, y, z, w) that takes the axes X and Z to two directions at right angles."""
    x, z = np.array(x, float) / np.linalg.norm(x), np.array(z, float) / np.linalg.norm(z)
    m = np.stack([x, np.cross(z, x), z], 1)
    q = np.linalg.eigh(np.array([[m[0, 0] - m[1, 1] - m[2, 2], 0, 0, 0], [m[0, 1] + m[1, 0], m[1, 1] - m[0, 0] - m[2, 2], 0, 0], [m[0, 2] + m[2, 0], m[1, 2] + m[2, 1], m[2, 2] - m[0, 0] - m[1, 1], 0],
                                  [m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], m[0, 0] + m[1, 1] + m[2, 2]]]))[1][:, 3]
    return tuple(float(v) for v in q)


def normals(p):
    x, y = ((p & 0xffff).astype(np.int16) / 32767., (p >> 16).astype(np.uint16).astype(np.int16) / 32767.)
    z = 1 - abs(x) - abs(y)
    n = np.stack([np.where(z < 0, (1 - abs(y)) * np.where(x >= 0, 1, -1), x), np.where(z < 0, (1 - abs(x)) * np.where(y >= 0, 1, -1), y), z], 1)
    return n / np.linalg.norm(n, axis=1, keepdims=True)


def scene_of(stage: Path, instant: int, nearer: float = 1, seconds: float = 0) -> Scene:
    meta = dict(line.split(" ", 1) for line in (stage / "meta.txt").read_text().splitlines() if not line.startswith("body "))
    names = [line.split(" ", 2)[2].split("/")[0] for line in (stage / "meta.txt").read_text().splitlines() if line.startswith("body ")]
    count, moments, lamps = int(meta["bodies"]), int(meta["moments"]), int(meta["lamps"])

    def read(name, columns, kind="<f4"):
        return np.fromfile(stage / f"{name}.bin", kind).reshape(-1, columns)

    vertex = np.dtype([("p", "<f4", 3), ("normal", "<u4"), ("color", "<u4"), ("uv", "<f4", 2), ("pad", "<f4")])
    vertices, indices = np.fromfile(stage / "vertices.bin", vertex), np.fromfile(stage / "indices.bin", "<u4")
    shapes, wears, poses = read("shapes", 4, "<u4"), read("wears", count, "<u4")[instant], np.fromfile(stage / "poses.bin", "<f4").reshape(-1, count, 3, 4)[instant]
    materials = np.fromfile(stage / "materials.bin", "<f4").reshape(-1, count, 32)[instant // moments]
    sky, eye = read("skies", 24)[instant], read("cameras", 20)[instant]
    s = Scene(fps=24, background=tuple(float(12.92 * c if c <= .0031308 else 1.055 * c ** (1 / 2.4) - .055) for c in np.clip(sky[12:15], 0, 1)))
    for k in range(count):
        if wears[k] == 0xffffffff:
            continue
        first, n, start, triangles = map(int, shapes[wears[k]])
        v, corners, m = vertices[first:first + n], indices[start:start + 3 * triangles].reshape(-1, 3), materials[k]
        turn = poses[k][:, :3].astype(float)
        n = normals(v["normal"]) @ np.linalg.inv(turn)
        if np.linalg.det(turn) < 0:
            corners = corners[:, ::-1]
        clear, colours = None, None
        base = m[0:3]
        if m[12] > 0:
            depth = 1 / max(float(m[8:11].max()), 1e-6)
            base, clear = np.exp(-m[8:11] * depth), ClearBody(float(m[13]), min(depth, 1e6), bool(m[14:15].view("<u4")[0] & 1))
        elif (v["color"] != 0xffffffff).any():
            colours = np.stack([(v["color"] >> 10 * c & 1023) / 1023. for c in range(3)], 1) ** 2
        node = Surface(positions=v["p"].astype(float) @ turn.T + poses[k][:, 3], indices=corners.astype(int), normals=n / np.linalg.norm(n, axis=1, keepdims=True), colors=colours,
                       double_sided=clear is None, clear=clear, key=f"{k}_{names[k]}")
        node.base_color, node.roughness = tuple(map(float, base)), float(m[7])
        if clear is None:
            node.metalness = float(m[3])
            if m[4:7].any():
                node.emission = tuple(map(float, m[4:7]))
        s.add(node)
    for l in read("lamps", 20)[instant * lamps:(instant + 1) * lamps].astype(float):
        most = l[12:15].max()
        if not most > 0:
            continue
        colour = tuple(map(float, l[12:15] / most))
        if l[3] == 1:
            wide, high, both = 2 * np.linalg.norm(l[4:7]), 2 * np.linalg.norm(l[8:11]), int(l[11]) & 1
            lamp = Light(kind="rectangle", color=colour, size=(wide, high), two_sided=bool(both), casts_shadows=True)
            lamp.translation, lamp.rotation, lamp.power = tuple(map(float, l[:3])), rotation(l[4:7], -l[16:19]), math.pi * most * wide * high * (1 + both)
        else:
            lamp = Light(kind="directional", color=colour, angular_size=float(l[7]), casts_shadows=True)
            aside = np.cross(l[:3], (0, 0, 1) if abs(l[2]) < .9 else (1, 0, 0))
            lamp.rotation, lamp.illuminance = rotation(aside, l[:3]), float(most)
        s.add(lamp)
    if sky[:12].any():
        light = Light(kind="sky", color=tuple(map(float, sky[:3])), horizon=tuple(map(float, sky[4:7])), ground=tuple(map(float, sky[8:11])), casts_shadows=True)
        light.illuminance = 1.
        s.add(light)
    camera = Camera(key="camera")
    camera.translation, camera.rotation = tuple(map(float, eye[:3])), rotation(eye[8:11], -eye[4:7])
    camera.vertical_fov, camera.near, camera.far, camera.exposure = 2 * math.atan(float(np.linalg.norm(eye[12:15])) / 2 / nearer), max(float(eye[7]), .01), 1000., -math.log2(1.2 * float(eye[11]))
    s.add(camera)
    s.timeline = beat = s.beat(seconds or 1 / 24)
    if seconds:
        aside = eye[8:11] / np.linalg.norm(eye[8:11]) * np.linalg.norm(eye[:3]) / 10
        camera.follow("translation", lambda t: tuple(float(eye[c]) + float(aside[c]) * t for c in range(3)), during=beat)
    return s


if __name__ == "__main__":
    scene_of(Path(sys.argv[1]), int(sys.argv[2]), *map(float, sys.argv[4:])).write_wire(sys.argv[3])
