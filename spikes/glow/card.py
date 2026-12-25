"""The form's passes on a card: their times, and how far their answers lie from the processor's. card.py DIR scene..."""
import sys, time
from pathlib import Path
import numpy as np
import slangpy as spy

here = Path(__file__).parent
d = spy.create_device(type=spy.DeviceType.vulkan, include_paths=[str(here)])
print(d.info.adapter_name, flush=True)
U, FM = spy.BufferUsage, spy.Format
prog = {n: d.create_compute_kernel(d.load_program("card.slang", [n])) for n in ("csSum", "csFirst", "csNeed", "csRest", "csOwn", "csMaps")}


def buf(a, stride):
    a = np.ascontiguousarray(a)
    return d.create_buffer(usage=U.shader_resource | U.unordered_access, struct_size=stride, data=a)


def tex(w, h, f, a=None):
    return d.create_texture(width=w, height=h, format=f, usage=spy.TextureUsage.shader_resource | spy.TextureUsage.unordered_access, data=a)


def structure(v, t):
    us = U.acceleration_structure_build_input
    b = spy.AccelerationStructureBuildDesc()
    b.inputs = [spy.AccelerationStructureBuildInputTriangles(dict(vertex_buffers=[d.create_buffer(usage=us, data=np.ascontiguousarray(v, np.float32))], vertex_format=FM.rgb32_float, vertex_count=len(v), vertex_stride=12, index_buffer=d.create_buffer(usage=us, data=np.ascontiguousarray(t, np.uint32)), index_format=spy.IndexFormat.uint32, index_count=t.size, flags=spy.AccelerationStructureGeometryFlags.opaque))]
    b.flags = spy.AccelerationStructureBuildFlags.prefer_fast_trace
    def build(b):
        s = d.get_acceleration_structure_sizes(b)
        o = d.create_acceleration_structure(size=s.acceleration_structure_size)
        e = d.create_command_encoder()
        e.build_acceleration_structure(desc=b, dst=o, src=None, scratch_buffer=d.create_buffer(size=s.scratch_size, usage=U.unordered_access))
        d.submit_command_buffer(e.finish())
        d.wait()
        return o
    low = build(b)
    i = d.create_acceleration_structure_instance_list(1)
    i.write(0, dict(transform=spy.float3x4.identity(), instance_id=0, instance_mask=255, instance_contribution_to_hit_group_index=0, flags=spy.AccelerationStructureInstanceFlags.none, acceleration_structure=low.handle))
    c = spy.AccelerationStructureBuildDesc()
    c.inputs = [i.build_input_instances()]
    return build(c), low, i


def bordered(m):
    """8 x 8 maps with a border of one, folded as the octahedron folds."""
    n = m.shape[1]
    o = np.zeros((len(m), n + 2, n + 2) + m.shape[3:], np.float32)
    o[:, 1:-1, 1:-1] = m
    o[:, 0, 1:-1], o[:, -1, 1:-1] = m[:, 0, ::-1], m[:, -1, ::-1]
    o[:, 1:-1, 0], o[:, 1:-1, -1] = m[:, ::-1, 0], m[:, ::-1, -1]
    o[:, 0, 0], o[:, 0, -1], o[:, -1, 0], o[:, -1, -1] = m[:, -1, -1], m[:, -1, 0], m[:, 0, -1], m[:, 0, 0]
    return o


def atlas(m, side):
    k = side // 10
    o = np.zeros((side, side) + m.shape[3:], np.float32)
    for i, x in enumerate(m):
        o[i // k * 10:i // k * 10 + 10, i % k * 10:i % k * 10 + 10] = x
    return o


def run(z):
    H, W = z["id"].shape
    n = len(z["cell"])
    sends = np.concatenate([z["sends"], z["hidden"][..., :1]], -1).reshape(-1, 8, 8, 4)
    side = 10 * int(np.ceil(np.sqrt(len(sends))))
    T = dict(sends=tex(side, side, FM.rgba32_float if len(sys.argv) > 9 else FM.rgba16_float, atlas(bordered(sends), side).astype(np.float16)), hidden=tex(side, side, FM.r16_float, atlas(bordered(z["hidden"][..., 1].reshape(-1, 8, 8)), side).astype(np.float16)))
    own = len(z["count"])
    cell = z["cell"]
    maps = cell.view(np.uint32)[:, 27]
    mc = np.zeros(own, np.dtype([("mid", "3f4"), ("first", "u4"), ("count", "u4"), ("pad", "3u4")]))
    for i in np.flatnonzero((maps >> 30 & 1) & ((maps & 0x3fffffff) < own)):
        mc[maps[i] & 0x3fffffff] = (cell[i, :3], *cell.view(np.uint32)[i, 29:31], (0, 0, 0))
    on = (z["id"] >= 0).astype(np.float32)[..., None]
    f4 = lambda a, w: np.ascontiguousarray(np.concatenate([a, w], -1), np.float32)
    tri = np.concatenate([z["tri"], z["light"]], 1)
    b = z["tri"].reshape(-1, 3)
    rest, body = structure(z["rest_v"], z["rest_t"]), structure(b, np.arange(len(b)).reshape(-1, 3))
    R = dict(cells=buf(cell, 128), boxes=buf(z["box"], 24), tris=buf(tri, 48), points=buf(z["points"].reshape(-1, 3), 12), npoints=buf(z["count"].astype(np.uint32).ravel(), 4), rest=rest[0], body=body[0], **T,
             linear_=d.create_sampler(min_filter=spy.TextureFilteringMode.linear, mag_filter=spy.TextureFilteringMode.linear), tAt=tex(W, H, FM.rgba32_float, f4(z["at"], on)), tG=tex(W, H, FM.rgba32_float, f4(z["g"], on)), tN=tex(W, H, FM.rgba32_float, f4(z["n"], on)),
             mapCells=buf(mc, 32))
    g = dict(size=[W, H], cells=n, own=own, ways=8, kept=8, atlas=side, raysOfMap=16, open=.15, corners=.35, sharp=.6, astride=2.5, close=.16, near=.02, rays=4, ownRays=32)
    whole, near, share = tex(W, H, FM.rgba32_float), tex(W, H, FM.rg32_float), tex(W, H, FM.rgba16_float)
    counts, tiles = buf(np.zeros(4, np.uint32), 4), buf(np.zeros((W // 8 + 1) * (H // 8 + 1), np.uint32), 4)
    maps_ = d.create_buffer(size=own * 64 * 32, struct_size=16, usage=U.shader_resource | U.unordered_access)
    q = d.create_query_pool(type=spy.QueryType.timestamp, count=64)
    times = {}

    def go(name, size, frames=24, **more):
        k = prog[name]
        have = {x: v for x, v in {**R, **more, "g": g}.items() if name in USES.get(x, (name,))}
        t = []
        for f in range(frames):
            e = d.create_command_encoder()
            e.write_timestamp(q, 0)
            k.dispatch(thread_count=[*size, 1][:3] if len(size) < 3 else size, vars=have, command_encoder=e)
            e.write_timestamp(q, 1)
            d.submit_command_buffer(e.finish())
            d.wait()
            a, b = q.get_timestamp_results(0, 2)
            t.append((b - a) * 1e3)
        t = sorted(t)
        times[name] = t[len(t) // 4]

    go("csMaps", (own * 64, 1), mapOut=maps_)
    go("csSum", (W, H), oWhole=whole, oNear=near)
    go("csFirst", (W, H), tWhole=whole, oShare=share)
    go("csNeed", (W // 8, (H + 7) // 8), frames=1, tShare=share, counts=counts, list=tiles)
    many = int(counts.to_numpy().view(np.uint32)[0])
    first = share.to_numpy()
    go("csRest", (many * 8, 8), tWhole=whole, oShare=share, listed=tiles)
    # the pixels that ask for themselves: those close by, and as many of the narrowest edges as the processor listed
    w, s, nr = whole.to_numpy(), share.to_numpy(), near.to_numpy()
    close = (nr[..., 0] > .15 * np.maximum(w[..., 3], 1e-20)) & (w[..., 3] > 0)
    from_edges = np.where((s[..., 2] > 0) & ~close, s[..., 2], 0)
    left = max(int(OWN[z["name"]] * on.sum()) - int(close.sum()), 0)
    pick = np.zeros_like(close)
    if left:
        pick.ravel()[np.argpartition(-from_edges.ravel(), left)[:left]] = True
    y, x = np.nonzero(close | pick)
    l = np.full((len(x) + 63) // 64 * 64, 0xffffffff, np.uint32)
    l[:len(x)] = x.astype(np.uint32) | y.astype(np.uint32) << 16
    if len(l):
        go("csOwn", (len(l), 1), tWhole=whole, oShare=share, listed=buf(l, 4))
    lit = z["id"] >= 0
    e = np.abs(w[..., :3] - z["whole"]).sum(-1)[lit] / np.maximum(z["whole"].sum(-1)[lit], z["whole"].sum(-1).max() * 1e-3)
    mp = maps_.to_numpy().view(np.float32).reshape(own, 64, 2, 4)
    em = np.abs(mp[:, :, 0, :3] - z["sends"][:own]).sum() / z["sends"][:own].sum()
    print(f"{z['name']}: {n} cells, {own} maps, {len(z['tri'])} triangles; tiles asked again {many * 64 / lit.sum():.2f}, own {len(x) / lit.sum():.3f} (close {close.sum() / lit.sum():.3f})")
    print("   ms: " + ", ".join(f"{k} {v:.2f}" for k, v in times.items()), f"; all {sum(times.values()):.2f}")
    print(f"   beside the processor: whole light off by {e.mean() * 100:.2f} % (worst hundredth {np.percentile(e, 99) * 100:.1f} %), maps {em * 100:.2f} %; mean of asked {first[..., 0][lit].mean():.3f}", flush=True)


OWN = dict(stream=.0088, hollow=.0113, cracks=.0413, swarm=.0121, neon=.0405)
USES = {}
for name in sys.argv[2:]:
    z = dict(np.load(Path(sys.argv[1]) / f"card-{name}.npz"))
    z["name"] = name
    run(z)
