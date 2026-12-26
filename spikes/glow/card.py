"""The form's passes on a card: their times, and how far their answers lie from the processor's. card.py DIR scene..."""
import sys, time
from pathlib import Path
import numpy as np
import slangpy as spy

here = Path(__file__).parent
d = spy.create_device(type=spy.DeviceType.vulkan, include_paths=[str(here)])
print(d.info.adapter_name, flush=True)
U, FM = spy.BufferUsage, spy.Format
prog = {n: d.create_compute_kernel(d.load_program("card.slang", [n])) for n in ("csMaps", "csSum", "csFirst", "csNeed", "csRest", "csBlocks", "csBend", "csWide", "csOwn", "csRows", "csColumns")}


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
    T = dict(sends=tex(side, side, FM.rgba16_float, atlas(bordered(sends), side).astype(np.float16)), hidden=tex(side, side, FM.r16_float, atlas(bordered(z["hidden"][..., 1].reshape(-1, 8, 8)), side).astype(np.float16)))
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
    g = dict(size=[W, H], cells=n, own=own, ways=8, kept=8, atlas=side, raysOfMap=16, open=.15, corners=.35, sharp=.6, astride=2.5, close=.16, near=.02, rays=4, ownRays=16, reach=.2, widest=24, bend=.1, sure=1, dense=20, least=3, few=24)
    half = FM.rgba16_float
    whole, near, lit_ = (tex(W, H, FM.rgba32_float) for _ in range(3))
    asked, seen, asked2, seen2 = (tex(W, H, half) for _ in range(4))
    count, wide = tex(W, H, FM.r16_float), tex(W, H, FM.rg16_float)
    BW, BH = (W + 3) // 4, (H + 3) // 4
    bend = tex(BW, BH, FM.rg16_float)
    block = d.create_buffer(size=BW * BH * 48, struct_size=48, usage=U.shader_resource | U.unordered_access)
    zero = lambda k: buf(np.zeros(k, np.uint32), 4)
    counts, tiles, counts2, own_ = zero(4), zero((W // 8 + 1) * (H // 8 + 1)), zero(4), zero(W * H)
    maps_ = d.create_buffer(size=own * 64 * 32, struct_size=16, usage=U.shader_resource | U.unordered_access)
    q = d.create_query_pool(type=spy.QueryType.timestamp, count=64)
    times = {}

    def go(name, size, frames=24, **more):
        k = prog[name]
        have = {**R, **more, "g": g}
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

    first = dict(tWhole=whole, tNear=near, tAsked=asked, tSeen=seen, tCount=count)
    out = dict(oAsked=asked, oSeen=seen, oCount=count)
    if own:
        go("csMaps", (own * 64, 1), mapOut=maps_)
    go("csSum", (W, H), oWhole=whole, oNear=near)
    go("csFirst", (W, H), tWhole=whole, **out)
    go("csNeed", (W // 8, (H + 7) // 8), frames=1, counts=counts, list=tiles, **first)
    many = int(counts.to_numpy().view(np.uint32)[0])
    if many:
        go("csRest", (many * 8, 8), tWhole=whole, listed=tiles, **out)
    go("csBlocks", (BW, BH), blocksOut=block, **first)
    go("csBend", (BW, BH), blocks=block, oBend=bend)
    go("csWide", (W, H), frames=1, blocks=block, tBend=bend, oWide=wide, counts=counts2, list=own_, **first)
    few = int(counts2.to_numpy().view(np.uint32)[0])
    if few:  # in the order of the picture, as a list by tiles would have them
        l = own_.to_numpy().view(np.uint32)[:few]
        l = l[np.lexsort((l & 7, l >> 16 & 7, (l & 0xffff) >> 3, l >> 19))]
        l = np.concatenate([l, np.full(-len(l) % 64, 0xffffffff, np.uint32)])
        go("csOwn", (len(l), 1), tWhole=whole, listed=buf(l, 4), **out)
    go("csRows", (W, H), tWide=wide, **{**first, "oAsked": asked2, "oSeen": seen2})
    go("csColumns", (W, H), tWide=wide, **{**first, "tAsked": asked2, "tSeen": seen2}, oLit=lit_)
    w, x, rays = whole.to_numpy(), lit_.to_numpy(), count.to_numpy()
    lit = z["id"] >= 0
    off = lambda a, b: np.abs(a[..., :3] - b).sum(-1)[lit] / np.maximum(b.sum(-1)[lit], b.sum(-1).max() * 1e-2)
    e, f = off(w, z["whole"]), off(x, z["lit"])
    mp = maps_.to_numpy().view(np.float32).reshape(own, 64, 2, 4)
    em = np.abs(mp[:, :, 0, :3] - z["sends"][:own]).sum() / z["sends"][:own].sum()
    size = lambda *a: sum(v.nbytes for v in a) / 1e6
    print(f"{z['name']}: {n} cells, {own} maps, {len(z['tri'])} triangles; {lit.mean():.2f} of the picture lit; asked again {many * 64 / lit.sum():.2f}, own {few / lit.sum():.3f} (processor {(z['own'] > 0)[lit].mean():.3f}); rays kept a pixel {rays[lit].mean():.1f}")
    print("   ms: " + ", ".join(f"{k} {v:.2f}" for k, v in times.items()), f"; all {sum(times.values()):.2f}")
    print(f"   MB: cells and boxes {size(cell, z['box']):.1f}, maps {T['sends'].width ** 2 * 10 / 1e6:.1f}, places {size(z['points']):.1f}")
    print(f"   beside the processor: whole light off by {e.mean() * 100:.2f} % (worst hundredth {np.percentile(e, 99) * 100:.1f} %), maps {em * 100:.2f} %, lit by it {f.mean() * 100:.2f} % (worst hundredth {np.percentile(f, 99) * 100:.1f} %)", flush=True)
    np.savez_compressed(Path(sys.argv[1]) / f"lit-{z['name']}.npz", lit=x[..., :3].astype(np.float16))


for name in sys.argv[2:]:
    z = dict(np.load(Path(sys.argv[1]) / f"card-{name}.npz"))
    z["name"] = name
    run(z)
