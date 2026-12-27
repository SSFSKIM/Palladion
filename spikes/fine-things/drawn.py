"""A body drawn as strands' pieces in tiles: draw.slang's passes, and how long each takes."""
import time

import numpy as np
import slangpy as spy

from card import buf, device, kernel, room

D = {n: kernel("draw.slang", n) for n in ("csPoints", "csPieces", "csArgs", "csCount", "csBefore", "csPlace", "csRanges", "csTiles", "csGround")}


class Drawn:
    def __init__(s, body, width, height, pairs=1 << 22):
        s.b, s.c, s.width, s.height, s.pairs = body, body.c, width, height, pairs
        s.tiles = ((width + 7) // 8, (height + 7) // 8)
        s.points, s.count, s.args = room(s.c.strands * s.c.points, 32), room(1, 4), room(4, 4)
        s.keys, s.other, s.counts = room(pairs, 8), room(pairs, 8), room(8193 * 256, 4)
        s.range, s.ground, s.picture = room(s.tiles[0] * s.tiles[1], 8), room(width * height, 16), room(width * height, 16)
        mid = s.c.P.reshape(-1, 4)[:, :3]
        s.lo, s.hi = mid.min(0), mid.max(0)

    def passes(s, cam, cam1, kept, slots=1, ramp=.25, full=None, spread=0., own=1, dark=False):
        """(name, record) of each; `kept`: how many strands are drawn, for `full` of them"""
        c, n = s.c, s.c.strands
        full = full or n
        kept = float(min(kept, n))
        k = np.arange(int(np.ceil(kept)))
        r = 0. if kept >= n else ramp
        has = np.clip((kept - k) / max(r * kept, 1), 0, 1).sum()
        s.wider = full / has
        P = c.points
        corners = np.array([[x, y, z] for x in (s.lo[0], s.hi[0]) for y in (s.lo[1], s.hi[1]) for z in (s.lo[2], s.hi[2])]) - cam["at"]
        far = corners @ cam["ahead"]
        w = dict(eye=cam["at"], tan_=cam["tan"], right=cam["right"], cover=float(spread), up=cam["up"], tilesX=s.tiles[0], ahead=cam["ahead"], slots=slots, eye1=cam1["at"], kept=int(np.ceil(kept)), right1=cam1["right"], wider=float(s.wider), up1=cam1["up"], ramp=r, ahead1=cam1["ahead"], tilesY=s.tiles[1], nearest=float(max(far.min(), 1e-3)), farthest=float(far.max()))
        w = {a: ([float(x) for x in b] if isinstance(b, np.ndarray) else b) for a, b in w.items()}
        g = dict(width=s.width, height=s.height, most=s.pairs, spare0=s.b.sharp)
        have = c.have | s.b.have | dict(gPoint=s.points, gPairs=s.count, gMany=s.args, w=w)

        def go(name, threads, more, g2={}):
            v = dict(have)
            for x in more:
                v.pop(x, None)
            if name in ("csPairs",):
                v.pop("gPairs")
            return name, lambda e: D[name].dispatch(thread_count=threads, vars={**v, **more, "g": c.args(**g, **g2)}, command_encoder=e)
        many = lambda: s.found
        out = [go("csPoints", [w["kept"] * P, 1, 1], dict(gPointOut=s.points), dict(part=0 if own else 8)),
               ("clear", lambda e: e.clear_buffer(s.count)),
               go("csPieces", [w["kept"] * P, 1, 1], dict(gKeyOut=s.keys)),
               go("csArgs", [1, 1, 1], dict(gArgs=s.args))]
        blocks = (s.found + 1023) // 1024
        a, b = s.keys, s.other
        for i in range(4):
            out += [go("csCount", [blocks * 256, 1, 1], dict(gCounts=s.counts, gKey=a), dict(part=8 * i)), go("csBefore", [256 * 256, 1, 1], dict(gCounts=s.counts)), go("csPlace", [blocks * 256, 1, 1], dict(gCounts=s.counts, gKey=a, gKeyOut=b), dict(part=8 * i))]
            a, b = b, a
        out += [("clear", lambda e: e.clear_buffer(s.range)), go("csRanges", [s.found, 1, 1], dict(gKey=a, gRangeOut=s.range)), go("csTiles", [s.tiles[0] * 8, s.tiles[1] * 8, 1], dict(gKey=a, gRange=s.range, gGround=s.ground, gPicture=s.picture))]
        s.first = go("csGround", [s.width, s.height, 1], dict(gGroundOut=s.ground), dict(part=64 if dark else 0))
        return out

    def draw(s, cam, cam1=None, kept=1e9, slots=1, timed=0, solids=True, **more):
        cam1, s.found = cam1 or cam, 1
        device.wait()

        def run(steps, times=1):
            e = device.create_command_encoder()
            for _ in range(times):
                for _, f in steps:
                    f(e)
            device.submit_command_buffer(e.finish())
            t = time.time()
            device.wait()
            return (time.time() - t) * 1000 / times
        p = s.passes(cam, cam1, kept, slots, **more)
        if solids:
            run([s.first] + p[:4])
        else:  # nothing behind: far, and without light
            e = device.create_command_encoder()
            e.copy_buffer(s.ground, 0, buf(np.tile(np.array([0, 0, 0, 1e6], np.float32), s.width * s.height), 16), 0, s.width * s.height * 16)
            device.submit_command_buffer(e.finish())
            run(p[:4])
        s.found = int(s.args.to_numpy().view(np.uint32)[3])
        p = s.passes(cam, cam1, kept, slots, **more)
        run(p)
        s.times = {}
        if timed:
            run(p, 4)
            groups = {"points and their light": p[:1], "pieces in tiles": p[1:4], "order": p[4:18], "tiles": p[18:]}
            for name, q in groups.items():
                if name == "pieces in tiles":
                    q = p[1:4]
                s.times[name] = min(run(q, timed) for _ in range(3))
            s.times["all"] = min(run(p, timed) for _ in range(3))
        return s.picture.to_numpy().view(np.float32).reshape(s.height, s.width, 4)
