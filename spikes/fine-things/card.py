"""The card: a scene's buffers and structure, kernels, and pictures."""
import json
import sys
import time
from pathlib import Path

import numpy as np
import slangpy as spy

HERE = Path(__file__).resolve().parent
OUT = Path.home() / "fine-things/out"
U, FM = spy.BufferUsage, spy.Format
spy.set_log_level(spy.LogLevel.error) if hasattr(spy, "set_log_level") else None
device = spy.create_device(type=spy.DeviceType.vulkan, include_paths=[str(HERE), str(HERE.parents[1] / "shaders")])
LAMP = np.dtype([("at", "3f4"), ("kind", "u4"), ("x", "3f4"), ("size", "f4"), ("y", "3f4"), ("casts", "u4"), ("light", "3f4"), ("pad", "f4")])


def buf(a, stride):
    a = np.ascontiguousarray(a)
    if a.size == 0:
        a = np.zeros(stride, np.uint8)
    return device.create_buffer(usage=U.shader_resource | U.unordered_access, struct_size=stride, data=a.view(np.uint8).reshape(-1))


def room(n, stride):
    b = device.create_buffer(size=max(n, 1) * stride, struct_size=stride, usage=U.shader_resource | U.unordered_access)
    e = device.create_command_encoder()
    e.clear_buffer(b)
    device.submit_command_buffer(e.finish())
    return b


def kernel(file, name, defines={}):
    return device.create_compute_kernel(device.load_program(file, [name]) if not defines else device.create_slang_session(compiler_options=dict(defines=defines, include_paths=[str(HERE), str(HERE.parents[1] / "shaders")])).load_program(file, [name]))


class Card:
    def __init__(s, z):
        s.z, s.kept = z, []
        n, k = z["p"].shape[:2]
        s.strands, s.points = n, k
        s.P = np.concatenate([z["p"], z["r"][..., None]], -1).astype(np.float32)
        lamps = np.zeros(max(len(z["lamps"]), 1), LAMP)
        for i, l in enumerate(z["lamps"]):
            lamps[i] = (l["at"], l["kind"], l["x"], l["size"], l["y"], l["casts"], l["light"] * z["exposure"], 0)
        f4 = lambda a: np.concatenate([a, np.ones((len(a), 1))], 1).astype(np.float32)
        s.have = dict(gP=buf(s.P, 16), gRoot=buf(f4(z["root"]), 16), gTip=buf(f4(z["tip"]), 16), gLamps=buf(lamps, 64), gV=buf(z["v"], 12), gF=buf(z["f"], 12))
        c = z["cam"]
        s.scale = float(np.ptp(z["p"].reshape(-1, 3), 0).max())
        s.g = dict(eye=c["at"], tan_=c["tan"], right=c["right"], up=c["up"], ahead=c["ahead"], width=960, height=540, lamps=len(z["lamps"]), overhead=z["sky"][0] * z["exposure"], horizon=z["sky"][1] * z["exposure"], ground=z["sky"][2] * z["exposure"],
                   points=k, strands=n, seed=0, skin=z["skin"], samples=1, roughness=z["roughness"], tilt=z["tilt"], specular=1., exposure=1., most=200, part=0, rows=0, row=0, scale=s.scale, spare0=0., spare1=0., lampPlaces=1)

    def structure(s):
        z, us = s.z, U.acceleration_structure_build_input
        a, b = s.P[:, :-1].reshape(-1, 4), s.P[:, 1:].reshape(-1, 4)
        lo, hi = np.minimum(a[:, :3] - a[:, 3:], b[:, :3] - b[:, 3:]), np.maximum(a[:, :3] + a[:, 3:], b[:, :3] + b[:, 3:])
        boxes = np.concatenate([lo, hi], 1).astype(np.float32)
        s.kept.append(device.create_buffer(usage=us, data=np.ascontiguousarray(boxes)))
        i1 = spy.AccelerationStructureBuildInputProceduralPrimitives(dict(aabb_buffers=[s.kept[-1]], aabb_stride=24, primitive_count=len(boxes), flags=spy.AccelerationStructureGeometryFlags.none))
        lows = []
        if len(z["f"]):
            s.kept += [device.create_buffer(usage=us, data=np.ascontiguousarray(z["v"], np.float32)), device.create_buffer(usage=us, data=np.ascontiguousarray(z["f"], np.uint32))]
            i0 = spy.AccelerationStructureBuildInputTriangles(dict(vertex_buffers=[s.kept[-2]], vertex_format=FM.rgb32_float, vertex_count=len(z["v"]), vertex_stride=12, index_buffer=s.kept[-1], index_format=spy.IndexFormat.uint32, index_count=z["f"].size, flags=spy.AccelerationStructureGeometryFlags.none))
            lows.append((0, s.build(i0)))
        lows.append((1, s.build(i1)))
        i = device.create_acceleration_structure_instance_list(len(lows))
        for k, (n, low) in enumerate(lows):
            i.write(k, dict(transform=spy.float3x4.identity(), instance_id=n, instance_mask=1 << n, instance_contribution_to_hit_group_index=0, flags=spy.AccelerationStructureInstanceFlags.none, acceleration_structure=low.handle))
        s.kept += [lows, i]
        s.have["gScene"] = s.build(i.build_input_instances())
        return s

    def build(s, one):
        b = spy.AccelerationStructureBuildDesc()
        b.inputs = [one]
        b.flags = spy.AccelerationStructureBuildFlags.prefer_fast_trace
        size = device.get_acceleration_structure_sizes(b)
        o = device.create_acceleration_structure(size=size.acceleration_structure_size)
        e = device.create_command_encoder()
        e.build_acceleration_structure(desc=b, dst=o, src=None, scratch_buffer=device.create_buffer(size=size.scratch_size, usage=U.unordered_access))
        device.submit_command_buffer(e.finish())
        device.wait()
        return o

    def args(s, **more):
        g = s.g | more
        return {k: ([float(x) for x in v] if isinstance(v, np.ndarray) else v) for k, v in g.items()}

    def run(s, k, size, g=None, **more):
        e = device.create_command_encoder()
        k.dispatch(thread_count=[*size, 1, 1][:3], vars={**s.have, **more, "g": s.args(**(g or {}))}, command_encoder=e)
        device.submit_command_buffer(e.finish())
        device.wait()

    def truth(s, width, height, samples, seconds=90, seed=0, **g):
        """The mean light of each pixel, and what of it anything covers."""
        k, sum_ = kernel("truth.slang", "csTruth"), room(width * height, 16)
        rows, per, start, done = 64, 1, time.time(), 0
        while done < samples and time.time() - start < seconds:
            t = time.time()
            for r in range(0, height, rows):
                s.run(k, (width, rows), dict(width=width, height=height, rows=rows, row=r, samples=per, seed=seed + done, **g), gSum=sum_)
            done += per
            took = (time.time() - t) / (height / rows)
            per = min(max(1, int(per * min(.08 / took, 2))), samples - done) if done < samples else per
        a = sum_.to_numpy().view(np.float32).reshape(height, width, 4) / done
        print(f"{s.z['name']}: {done} samples a pixel in {time.time() - start:.1f} s", flush=True)
        return a, done


TO709 = np.linalg.inv(np.array([[.627404, .329283, .043313], [.069097, .919540, .011362], [.016391, .088013, .895595]]))


def shown(light, exposure=1.):
    """A picture of light, by a soft shoulder that keeps its hue: for the eye alone, not for a measure."""
    c = np.maximum(np.asarray(light, float)[..., :3] * exposure @ TO709.T, 0)
    y = c @ [.2126, .7152, .0722]
    m = np.where(y > 0, (y * (1 + y / 9) / (1 + y)) / np.maximum(y, 1e-9), 1)[..., None]
    c = np.clip(c * m * 1.25, 0, None)
    c = c / np.maximum(c.max(-1, keepdims=True), 1)
    return (np.where(c <= .0031308, 12.92 * c, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055) * 255 + .5).clip(0, 255).astype(np.uint8)


def save(name, picture, quality=92):
    from PIL import Image
    OUT.mkdir(parents=True, exist_ok=True)
    Image.fromarray(picture).save(OUT / f"{name}.jpg", quality=quality)
