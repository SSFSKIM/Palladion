"""The cells of a body and the light in them, on the card."""
import time

import numpy as np
import slangpy as spy

from card import FM, Card, U, buf, device, kernel, room

K = {n: kernel("body.slang", n) for n in ("csLook", "csRows", "csSplat", "csCells", "csHalf", "csList", "csOwn", "csRound", "csFrom", "csMove", "csSky", "csSmooth")}
T = spy.TextureUsage
linear = device.create_sampler(min_filter=spy.TextureFilteringMode.linear, mag_filter=spy.TextureFilteringMode.linear, mip_filter=spy.TextureFilteringMode.linear, address_u=spy.TextureAddressingMode.clamp_to_edge, address_v=spy.TextureAddressingMode.clamp_to_edge, address_w=spy.TextureAddressingMode.clamp_to_edge)


def volume(size, levels=1):
    t = device.create_texture(type=spy.TextureType.texture_3d, width=size[0], height=size[1], depth=size[2], mip_count=levels, format=FM.rgba16_float, usage=T.shader_resource | T.unordered_access)
    e = device.create_command_encoder()
    e.clear_texture_float(t, clear_value=[0, 0, 0, 0])
    device.submit_command_buffer(e.finish())
    return t


class Body:
    def __init__(s, card, across=160, rounds=6, coarse=None):
        start = time.time()
        s.c, z, s.rounds = card, card.z, rounds
        p = z["p"].reshape(-1, 3)
        lo, hi = p.min(0), p.max(0)
        h = float((hi - lo).max() / across)
        size = [int(np.ceil(x / h)) + 6 for x in hi - lo]
        size = [(x + 3) // 4 * 4 for x in size]
        s.h, s.size = h, size
        s.grid = {"from": [float(x) for x in lo - 3 * h], "cell": h, "size": size, "levels": 4}
        s.look = room(5 * 33 * 129, 20)
        s.rows = room(33, 68)
        card.run(K["csLook"], (129, 33), gLookOut=s.look)
        card.run(K["csSmooth"], (129, 33, 4), gLookOut=s.look)
        card.run(K["csRows"], (33,), gLook=s.look, gRowOut=s.rows)
        pieces = card.strands * (card.points - 1)
        n = size[0] * size[1] * size[2]
        add = room(n * 12, 4)
        for a in range(0, pieces, 1 << 22):
            card.run(K["csSplat"], (min(1 << 22, pieces - a),), dict(row=a), gAdd=add, gGrid=s.grid)
        s.A, s.B, s.C, s.D = (volume(size, 4) for _ in range(4))
        lvl = lambda t, i: t.create_view(mip=i, mip_count=1)
        card.run(K["csCells"], size, gAdded=add, gOutA=lvl(s.A, 0), gOutB=lvl(s.B, 0), gOutC=lvl(s.C, 0), gOutD=lvl(s.D, 0), gGrid=s.grid)
        for t in (s.A, s.B, s.C, s.D):
            for i in range(1, 4):
                card.run(K["csHalf"], [max(x >> i, 1) for x in size], gFrom=lvl(t, i - 1), gTo=lvl(t, i), gLinear=linear)
        list_, count = room(n, 4), room(1, 4)
        have = dict(gA=s.A, gB=s.B, gC=s.C, gD=s.D, gGrid=s.grid, gLinear=linear, gLook=s.look, gRow=s.rows)
        card.run(K["csList"], size, gListOut=list_, gCount=count, **have)
        s.active = int(count.to_numpy().view(np.uint32)[0])
        s.move = volume(size)
        for x in range(0, s.active, 1 << 17):
            card.run(K["csMove"], (min(1 << 17, s.active - x),), dict(rows=min(1 << 17, s.active - x), row=x), gMoveOut=s.move, gList=list_, **have)
        have["gMove"] = s.move
        L = len(z["lamps"])
        s.sky = [volume(size) for _ in range(4)]
        for x in range(0, s.active, 1 << 17):
            card.run(K["csSky"], (min(1 << 17, s.active - x),), dict(rows=min(1 << 17, s.active - x), row=x), gSkyOut=s.sky, gList=list_, **have)
        s.fit = room(card.strands * card.points, 16)
        s.near, kn = room(card.strands * card.points, 16), kernel("near.slang", "csNear")
        for a in range(0, card.strands * card.points, 1 << 16):
            card.run(kn, (min(1 << 16, card.strands * card.points - a),), dict(row=a, spare0=2 * h), gNearOut=s.near, gFitOut=s.fit, **have)
        s.own = []
        s.light, s.way = [], []
        for k in range(L + 1):
            a, b = volume(size), volume(size)
            a2, b2 = volume(size), volume(size)
            parts = [(x, min(1 << 17, s.active - x)) for x in range(0, s.active, 1 << 17)]
            own = volume(size)
            s.own.append(own)
            if k < L:
                for x, m in parts:
                    card.run(K["csOwn"], (m,), dict(rows=m, row=x, part=k), gLightOut=a, gWayOut=b, gList=list_, gOwnOut=own, **have)
            if coarse is not None:
                for x, m in parts:
                    card.run(K["csFrom"], (m,), dict(rows=m, row=x, part=k), gLightIn=a, gLightOut=a2, gWayOut=b2, gList=list_, gCoarse=coarse.grid, gCoarseLight=coarse.light[k], gCoarseWay=coarse.way[k], **have)
                a, b, a2, b2 = a2, b2, a, b
            for i in range(rounds):
                begun = time.time()
                for x, m in parts:
                    card.run(K["csRound"], (m,), dict(rows=m, row=x, part=k), gLightIn=a, gWayIn=b, gOwnIn=own, gLightOut=a2, gWayOut=b2, gList=list_, **have)
                a, b, a2, b2 = a2, b2, a, b
                s.round = min(getattr(s, "round", 9.), time.time() - begun)
            s.light.append(a)
            s.way.append(b)
        while len(s.light) < 4:
            s.own.append(volume([4, 4, 4]))
            s.light.append(volume([4, 4, 4]))
            s.way.append(volume([4, 4, 4]))
        s.have = have | dict(gLight=s.light, gWay=s.way, gOwn=s.own, gNear=s.near, gFit=s.fit, gSky=s.sky)
        print(f"{z['name']}: cells {size} of {h * 1000:.2f} mm, {s.active} in use, {time.time() - start:.2f} s; a round {1000 * s.round:.1f} ms", flush=True)

    @staticmethod
    def nested(card, across=160, rounds=(32, 12, 6)):
        """The light found in large cells first, where a round goes far."""
        import os
        rounds = tuple(int(x) for x in os.environ["NEST"].split(",")) if "NEST" in os.environ else rounds
        b = None
        for i, n in enumerate(rounds):
            b = Body(card, across >> (len(rounds) - 1 - i), n, b)
        b.rounds = -1
        return b

    def seen(s, width, height, samples, which=3, **g):
        k, sum_ = kernel("seen.slang", "csSeen"), room(width * height, 16)
        for n in range(samples):
            for r in range(0, height, 64):
                s.c.run(k, (width, 64), dict(width=width, height=height, rows=64, row=r, samples=1, seed=n + 1, part=which, **g), gSum=sum_, **s.have)
        return sum_.to_numpy().view(np.float32).reshape(height, width, 4) / samples
