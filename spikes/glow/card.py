"""The form's passes on a card: their times, and how far their answers lie from the processor's. card.py DIR scene..."""
import sys, time
from pathlib import Path
import numpy as np
import slangpy as spy

here = Path(__file__).parent
d = spy.create_device(type=spy.DeviceType.vulkan, include_paths=[str(here)])
print(d.info.adapter_name, flush=True)
U, FM = spy.BufferUsage, spy.Format
prog = {n: d.create_compute_kernel(d.load_program("card.slang", [n])) for n in ("csMaps", "csRunParts", "csRun", "csAtlas", "csTiles", "csPlaces", "csBlocks", "csBend", "csWide", "csAcross", "csDown", "csRead", "csOwn", "csOwnAcross", "csOwnDown")}


def buf(a, stride):
    a = np.ascontiguousarray(a)
    a = a.view(np.uint8) if a.dtype.names else a
    return d.create_buffer(usage=U.shader_resource | U.unordered_access, struct_size=stride, data=a)


def tex(w, h, f, a=None):
    return d.create_texture(width=w, height=h, format=f, usage=spy.TextureUsage.shader_resource | spy.TextureUsage.unordered_access, data=a)


kept = []  # what the structures are built from


def structure(v, t):
    us = U.acceleration_structure_build_input
    kept.extend([d.create_buffer(usage=us, data=np.ascontiguousarray(v, np.float32)), d.create_buffer(usage=us, data=np.ascontiguousarray(t, np.uint32))])
    b = spy.AccelerationStructureBuildDesc()
    b.inputs = [spy.AccelerationStructureBuildInputTriangles(dict(vertex_buffers=[kept[-2]], vertex_format=FM.rgb32_float, vertex_count=len(v), vertex_stride=12, index_buffer=kept[-1], index_format=spy.IndexFormat.uint32, index_count=t.size, flags=spy.AccelerationStructureGeometryFlags.opaque))]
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


def halves(*a):
    """16-bit floats, two to a number."""
    h = np.stack([np.asarray(x, np.float32) for x in a], -1).astype(np.float16)
    return np.ascontiguousarray(h).view(np.uint32)


def octa(u):
    u = 2 * u - 1
    o = np.concatenate([u, 1 - np.abs(u).sum(-1, keepdims=True)], -1)
    x = (1 - np.abs(o[..., 1::-1])) * np.where(o[..., :2] < 0, -1, 1)
    o[..., :2] = np.where(o[..., 2:] < 0, x, o[..., :2])
    return o / np.linalg.norm(o, axis=-1, keepdims=True)


def short(n=160, w=8):
    """What the mean of the four directions about a place of a map falls short of one: 1 / length - 1."""
    u = (np.stack(np.meshgrid(np.arange(n), np.arange(n), indexing="xy"), -1) + .5) / n * w - .5
    c, f = np.floor(u), u - np.floor(u)
    way = 0
    for k in range(4):
        z = np.array([k & 1, k >> 1])
        p = c + z + .5
        x = (p[..., 0] < 0) | (p[..., 0] > w)
        p = np.where(x[..., None], np.stack([np.clip(p[..., 0], .5, w - .5), w - p[..., 1]], -1), p)
        y = (p[..., 1] < 0) | (p[..., 1] > w)
        p = np.where(y[..., None], np.stack([w - p[..., 0], np.clip(p[..., 1], .5, w - .5)], -1), p)
        way = way + octa(p / w) * np.prod(np.where(z, f, 1 - f), -1, keepdims=True)
    return (1 / np.linalg.norm(way, axis=-1) - 1).astype(np.float16)


def packed(cell, box):
    c, u, n = cell, cell.view(np.uint32), len(cell)
    size = np.maximum(c[:, 3], 1e-9)
    o = np.zeros((n, 24), np.uint32)
    o[:, :4] = u[:, :4]
    o[:, 4:7] = u[:, 4:7]
    o[:, 7:10] = halves(*(c[:, 8:14] / size[:, None] ** 2).T)
    o[:, 10:13] = halves(*c[:, 20:26].T)
    o[:, 13:15] = halves(*c[:, 16:19].T, c[:, 15])
    o[:, 15] = halves(c[:, 14], np.minimum(c[:, 19] / size ** 2, 6e4))[:, 0]
    half, off = (box[:, 3:] - box[:, :3]) / 2, (box[:, 3:] + box[:, :3]) / 2 - c[:, :3]
    b = halves(*(half / size[:, None]).T, *(off / size[:, None]).T)
    o[:, 16:19] = b
    o[:, 19:24] = u[:, [27, 28, 29, 30, 31]]
    w = np.zeros((n, 10), np.uint32)
    w[:, :4], w[:, 4], w[:, 5:8], w[:, 8:10] = u[:, :4], u[:, 7], b, u[:, 26:28]
    return o, w


FLAGS = [x for x in sys.argv if x.startswith("--")]
sys.argv = [x for x in sys.argv if x not in FLAGS]
FAST = "--fast" in FLAGS


def run(z):
    H, W = z["id"].shape
    n = len(z["cell"])
    sends = np.concatenate([z["sends"], z["hidden"][..., :1]], -1).reshape(-1, 8, 8, 4)
    side = 10 * int(np.ceil(np.sqrt(len(sends))))
    own = len(z["count"])
    cell = z["cell"]
    maps = cell.view(np.uint32)[:, 27]
    mc = np.zeros(own, np.dtype([("mid", "3f4"), ("first", "u4"), ("count", "u4"), ("pad", "3u4")]))
    for i in np.flatnonzero((maps >> 30 & 1) & ((maps & 0x3fffffff) < own)):
        mc[maps[i] & 0x3fffffff] = (cell[i, :3], *cell.view(np.uint32)[i, 29:31], (0, 0, 0))
    lit = z["id"] >= 0
    of_map = np.zeros(len(sends), np.uint32)
    for i in np.flatnonzero(maps >> 30 & 1):
        of_map[maps[i] & 0x3fffffff] = i
    on = lit.astype(np.float32)[..., None]
    f4 = lambda a, w: np.ascontiguousarray(np.concatenate([a, w], -1), np.float32)
    b = z["tri"].reshape(-1, 3)
    cam = z["cam"].reshape(4, 3)
    deep = np.where(lit, (z["at"] - cam[0]) @ cam[3], 0).astype(np.float32)
    rest, body = structure(z["rest_v"], z["rest_t"]), structure(b, np.arange(len(b)).reshape(-1, 3))
    cells, walk = packed(cell, z["box"])
    linear = d.create_sampler(min_filter=spy.TextureFilteringMode.linear, mag_filter=spy.TextureFilteringMode.linear)
    R = dict(cells=buf(cells, 96), walk=buf(walk, 40), spans=buf(np.stack([cell.view(np.uint32)[:, 28], z["spans"][:, 0], z["spans"][:, 1]], 1).astype(np.uint32), 12), tris=buf(np.concatenate([z["tri"], z["light"]], 1), 48), points=buf(z["points"].reshape(-1, 3), 12), cellMoves=buf(np.tile(np.float32([.1, 0, 0]), (n, 1)), 12), npoints=buf(z["count"].astype(np.uint32).ravel(), 4), rest=rest[0], body=body[0],
             full=tex(160, 160, FM.r16_float, short()), linear_=linear,
             tAt=tex(W, H, FM.rgba32_float, f4(z["at"], on)), tG=tex(W, H, FM.rgba32_float, f4(z["g"], on)), tN=tex(W, H, FM.rgba32_float, f4(z["n"], on)), tDeep=tex(W, H, FM.r32_float, deep), tTurn=tex(W, H, FM.rgba8_snorm, np.round(np.clip(f4(z["n"], on), -1, 1) * 127).astype(np.int8)), mapCells=buf(mc, 32))
    g = dict(size=[W, H], cells=n, own=own, ways=8, kept=8, atlas=side, raysOfMap=16, open=.15, corners=.35, astride=2.5, close=.16, near=.02, fair=.05, fairMost=4, fairLeast=3, reach=.2, widest=24, bend=.1, sure=1, dense=20, least=3, alike=.6, tile=8 if "--small" in FLAGS else 16, placeRays=4 if FAST else 8, ownRays=8, early=0, part=0, listed=0, dry=0, half_=0, uneven=1e9, mapsAll=len(sends), moves=0)
    g |= {k: [float(x) for x in v] for k, v in zip(("from", "right", "up", "ahead"), cam)}
    half, HW, HH, BW, BH = FM.rgba16_float, (W + 1) // 2, (H + 1) // 2, (W + 3) // 4, (H + 3) // 4
    whole, way, asked, seen, asked2, seen2, share = (tex(HW, HH, half) for _ in range(7))
    spread, wide, bend, lit_, index = tex(HW, HH, FM.rg16_float), tex(HW, HH, FM.rg16_float), tex(BW, BH, FM.rg16_float), tex(W, H, half), tex(W, H, FM.r32_uint)
    TW, TH = (W + g["tile"] - 1) // g["tile"], (H + g["tile"] - 1) // g["tile"]
    U2 = U.shader_resource | U.unordered_access
    room = lambda k, s: d.create_buffer(size=k * s, struct_size=s, usage=U2)
    block, counts, counts2, list_ = room(BW * BH, 48), room(4, 4), room(4, 4), room(W * H, 8)
    tile, tiles, maps_ = room(TW * TH * 2, 16), room(TW * TH * 2 * 384, 4), room(max(own, 1) * 128, 16)
    q = d.create_query_pool(type=spy.QueryType.timestamp, count=64)
    times, least = {}, {}

    def go(name, size, frames=40, reset=None, called=None, but={}, **more):
        k = prog[name]
        have = {**R, **more, "g": g | but}
        t = []
        for f in range(frames):
            e = d.create_command_encoder()
            if reset is not None:
                e.clear_buffer(reset)
            e.write_timestamp(q, 0)
            k.dispatch(thread_count=[*size, 1][:3], vars=have, command_encoder=e)
            e.write_timestamp(q, 1)
            d.submit_command_buffer(e.finish())
            d.wait()
            a, b = q.get_timestamp_results(0, 2)
            t.append((b - a) * 1e3)
        times[called or name] = sorted(t)[len(t) // 4]
        least[called or name] = min(t)

    T = dict(tile=tile, tileList=tiles)
    go("csMaps", (own * 64, 1), mapOut=maps_)
    parts = (own + 127) // 128
    some, rows_, run_ = room(parts * 64, 20), room((own + 1) * 64, 20), room((own + 1) * 64, 4)
    sends_, hidden_ = tex(side, side, half), tex(side, side, FM.r16_float)
    go("csRunParts", (parts * 64, 1), mapIn=maps_, partsOut=some)
    go("csRun", (parts * 64, 1), mapIn=maps_, partsIn=some, rowsOut=rows_, runOut=run_)
    go("csAtlas", (len(sends) * 10, 10), mapIn=maps_, rowsIn=rows_, mapCell=buf(of_map, 4), sendsOut=sends_, hiddenOut=hidden_)
    want = atlas(bordered(sends), side)
    got = sends_.to_numpy().astype(np.float32)
    print(f"   all maps beside the processor: {np.abs(got - want).sum() / want.sum() * 100:.2f} %")
    R |= dict(sends=sends_, hidden=hidden_, run=run_)
    go("csTiles", (TW * TH * 2 * 64, 1), reset=counts, tileOut=tile, tileCells=tiles, counts=counts)
    if "--parts" in FLAGS:
        for k, b in (("1 ray", dict(placeRays=1)), ("4", dict(placeRays=4)), ("6", dict(placeRays=6)), ("8 not traced", dict(dry=1)), ("8, the body moving", dict(moves=1))):
            go("csPlaces", (HW, HH), called=f"(places, {k})", but=b, oWhole=whole, oWay=way, oAsked=asked, oSeen=seen, oWide=spread, **T)
    go("csPlaces", (HW, HH), oWhole=whole, oWay=way, oAsked=asked, oSeen=seen, oWide=spread, **T)
    of = dict(tWhole=whole, tWay=way, tAsked=asked, tSeen=seen)
    go("csBlocks", (BW, BH), blocksOut=block, **of)
    go("csBend", (BW, BH), blocks=block, oBend=bend)
    go("csWide", (HW, HH), blocks=block, tBend=bend, tSpread=spread, tWay=way, oWide=wide)
    go("csAcross", (HW, HH), tWide=wide, oAsked=asked2, oSeen=seen2, **of)
    of |= dict(tAsked=asked2, tSeen=seen2, tWide=wide)
    go("csDown", (HW, HH), oShare=share, **of)
    of |= dict(tShare=share)
    go("csRead", ((W + 7) // 8 * 8, (H + 7) // 8 * 8), reset=counts2, counts=counts2, list=list_, oIndex=index, oLit=lit_, **of)
    few = int(counts2.to_numpy().view(np.uint32)[0])
    if few:
        g["listed"], full = few, ((few + 63) // 64 * 64, 1)
        own_, sums = room(few, 28), room(few, 16)
        if "--parts" in FLAGS:
            go("csOwn", full, called="(own, the body moving)", but=dict(moves=1), listed=list_, ownOut=own_, **T, **of)
        go("csOwn", full, listed=list_, ownOut=own_, **T, **of)
        go("csOwnAcross", full, listed=list_, ownIn=own_, sumOut=sums, tIndex=index, **of)
        go("csOwnDown", full, listed=list_, ownIn=own_, sumIn=sums, tIndex=index, oLit=lit_, **of)
    x, tl = lit_.to_numpy().astype(np.float32), tile.to_numpy().view(np.uint32).reshape(-1, 4)[:, 1]
    e = np.abs(x[..., :3] - z["lit"]).sum(-1)[lit] / np.maximum(z["lit"].sum(-1)[lit], z["lit"].sum(-1).max() * 1e-2)
    mp = maps_.to_numpy().view(np.float32).reshape(-1, 64, 2, 4)[:own]
    em = np.abs(mp[:, :, 0, :3] - z["sends"][:own]).sum() / z["sends"][:own].sum()
    rays = way.to_numpy()[..., 3].astype(float).sum() + (own_.to_numpy().view(np.uint32).reshape(-1, 7)[:, 4:5].copy().view(np.float16)[:, 1].astype(float).sum() if few else 0)
    print(f"{z['name']}{' fast' if FAST else ''}: {n} cells, {own} maps, {len(z['tri'])} triangles; {lit.mean():.2f} of the picture lit; cells a tile {tl[tl > 0].mean():.1f}, most {tl.max()}, at the bound {np.mean(tl == 384):.3f}; listed {few / lit.sum():.3f} (processor {(z['own'] > 0)[lit].mean():.3f}); places asked a lit pixel {rays / lit.sum():.1f}")
    print("   ms: " + ", ".join(f"{k} {v:.2f}" for k, v in times.items()), f"; all {sum(v for k, v in times.items() if k[0] != '('):.2f}")
    print("   least ms: " + ", ".join(f"{k} {v:.2f}" for k, v in least.items()), f"; all {sum(v for k, v in least.items() if k[0] != '('):.2f}")
    print(f"   MB: cells {(cells.nbytes + walk.nbytes) / 1e6:.1f}, maps {side ** 2 * 10 / 1e6:.1f}, places {z['points'].nbytes / 1e6:.1f}")
    print(f"   beside the processor: maps {em * 100:.2f} %, light {e.mean() * 100:.2f} % (worst hundredth {np.percentile(e, 99) * 100:.1f} %), its sum {(x[..., :3][lit].sum() / z['lit'][lit].sum() - 1) * 100:+.2f} %", flush=True)
    np.savez_compressed(Path(sys.argv[1]) / f"lit-{z['name']}{'-fast' if FAST else ''}.npz", lit=x[..., :3].astype(np.float16))


for name in sys.argv[2:]:
    z = dict(np.load(Path(sys.argv[1]) / f"card-{name}.npz"))
    z["name"] = name
    run(z)
