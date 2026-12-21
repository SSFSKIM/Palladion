"""Count nearest opaque surfaces on pixel-center rays, not shaded samples or GPU work."""
import gzip
import json
import math
from pathlib import Path
import struct
import subprocess

import numpy as np

from . import revision, suite
from .evidence import require


def compile_probe(root):
    out = root/"center-hits"
    subprocess.run(["c++", "-std=c++20", "-O2", Path(__file__).with_name("center_hits.cpp"), "-o", out],
                   check=True)
    return out


def hit_ids(probe, triangles, width, height, near):
    data = np.asarray(triangles, dtype=np.float64)
    raw = subprocess.check_output([probe, str(width), str(height), str(near)], input=data.tobytes())
    return np.frombuffer(raw, dtype=np.uint32).reshape(height, width)


def sample(probe, triangles, mesh_ids, target, height, near):
    width = height*16//9
    ids = hit_ids(probe, triangles, width, height, near)
    alone = hit_ids(probe, triangles[mesh_ids[1:] == target], width, height, near)
    used = np.flatnonzero(np.bincount(ids.ravel())[1:]) + 1
    return dict(meshes=len(np.unique(mesh_ids[used])), triangles=len(used),
                target_alone=int(np.count_nonzero(alone)), target_visible=int(np.count_nonzero(mesh_ids[ids] == target)))


def build(root, script, env):
    from palladion.ir import container
    shot = revision._shot("classroom")
    versions = {}
    for phase in ("first", "edit"):
        if phase == "edit":
            suite.edit(shot, script)
        info, keys = suite._build(shot, script, root/phase, env)
        pkg = root/phase/"scene.pldn"
        versions[phase] = dict(package=pkg, cpu=info, keys=keys,
                               resources=dict(container.read(pkg.read_bytes()).resources))
    require(versions["first"]["resources"] == versions["edit"]["resources"], "geometry changed")
    return versions


def _float(bits):
    return struct.unpack(">f", bytes.fromhex(bits.removeprefix("f32:")))[0]


def _matrix(record):
    return np.array(list(map(_float, record["m"]))).reshape(4, 4).T


def project(versions, position):
    """Use both verified snapshots, including the actual camera and view-relative models."""
    from palladion.ir import schema_fb as fb

    def snapshot(phase):
        return json.loads(subprocess.check_output([suite.IR, "snapshot", versions[phase]["package"],
                                                   "--frame", str(position)]))

    a, b = snapshot("first"), snapshot("edit")
    draws = a["tier1"]["draws"]
    changed, = [i for i, (x, y) in enumerate(zip(draws, b["tier1"]["draws"], strict=True))
                if x["material"] != y["material"]]
    draws[changed]["material"]["base_color"] = b["tier1"]["draws"][changed]["material"]["base_color"]
    require(a == b, "expected just one changed base color")

    step, = a["view"]["steps"]
    require(step["projection"] == fb.Projection.Perspective, "expected perspective")
    view = _matrix(step["view_from_world"])
    focal = 1/math.tan(_float(step["vertical_fov"])/2)
    triangles, ids = [], [np.zeros(1, dtype=np.uint32)]
    for i, draw in enumerate(draws):
        require(not draw["translucent"] and draw["double_sided"], "expected two-sided opaque draws")
        key = bytes(draw["geometry"]["value"]["mesh"]["bytes"])
        mesh = fb.MeshData.GetRootAs(versions["first"]["resources"][key], 0)
        points = mesh.PositionsAsNumpy().reshape(-1, 3)
        faces = mesh.IndicesAsNumpy().reshape(-1, 3)
        if i == changed:
            asset = Path(__file__).with_name("library")/"classroom/geometry.json.gz"
            eraser, = [m for m in json.loads(gzip.decompress(asset.read_bytes())) if m["name"] == "FoamEraser"]
            require(np.array_equal(eraser["positions"], points) and np.array_equal(eraser["indices"], faces),
                    "different edit target")
        model, = draw["model"]
        matrix = view @ _matrix(model)
        xyz = (points @ matrix[:3, :3].T + matrix[:3, 3]) * [focal*9/16, focal, -1.]
        require(np.isfinite(xyz).all() and xyz[:, 2].max() < _float(step["far"]), "outside probe depth range")
        triangles.append(xyz[faces])
        ids.append(np.full(len(faces), i+1, dtype=np.uint32))
    return np.concatenate(triangles), np.concatenate(ids), changed+1, _float(step["near"])


def record():
    shot = revision._shot("classroom")
    with suite.private_build(shot) as (root, script, env):
        probe = compile_probe(root)
        versions = build(root, script, env)
        views = []
        for frame in (0, 60, 90, 120, 150, 180, 210, 240, 270):
            xyz, ids, target, near = project(versions, frame)
            for height in (180, 1080, 2160):
                views.append(dict(frame=frame, height=height, **sample(probe, xyz, ids, target, height, near)))
    a, b = (versions[k]["keys"] for k in ("first", "edit"))
    return dict(shot, cpu={phase: v["cpu"] for phase, v in versions.items()},
                shared_keys=len(set(a) & set(b)), views=views)


if __name__ == "__main__":
    print(json.dumps(record(), indent=2))
