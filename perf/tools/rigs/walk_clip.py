"""A girl in a coat walks, stops and waves: a development clip for judging how the arithmetic moves, drawn with cairo.

    python3 perf/tools/rigs/walk_clip.py OUT.mp4 [--twos] [--sheet OUT.png] [--no-springs] [--no-overlap]"""
import argparse
import math
import subprocess

import cairo
import numpy as np

import rigmath as R

A = np.asarray
FPS, W, H, SS = 24, 1280, 720, 2
INK, COAT, SHADE, SKIN, BLUSH, HAIR, NAVY, BOOT, SCARF = (
    "#2a1a2e", "#d9553b", "#a93850", "#f3c4a2", "#e79a86", "#4a2438", "#2c3a63", "#4b2b2b", "#f2b63d")
LIGHT = R.unit(A([[-.55, .62]]))[0] * .83
LIGHT = A([*LIGHT, .56])


def rgb(h):
    return tuple(int(h[i:i + 2], 16) / 255 for i in (1, 3, 5))


class Girl:
    THIGH, SHIN, ARM, FORE, BACK = .70, .70, .50, .46, (.42, .42, .22)

    def __init__(self, distance, springs=True, overlap=True, pushed=False):
        self.w = (R.Walk(distance, stride=1.12, bounce=.13, lean=.20, swing=.95, lift=.30, toes_up=.55, toes_off=-1.0) if pushed
                  else R.Walk(distance, stride=1.0, bounce=.045, lean=.10, swing=.6, lift=.17))
        self.pushed = pushed
        self.springs = springs
        late = {"elbow": .05, "hand": .09, "head": .05, "neck": .03} if overlap else {}
        D = math.radians
        n = self.w.end
        go, step = .55, .46 if pushed else .5
        self.stop = go + step * n
        s = self.stop
        self.q = lambda t: float(R.hermite([go, go + 1.15 * step, s - 1.15 * step, s], [0, 1, n - 1, n], t))
        rest = dict(lean=0, dip=0, neck=0, head=0, shoulder=0, elbow=D(12), hand=0, look=0)
        self.act = R.Act({
            0: rest,
            .38: rest | dict(lean=D(5), dip=-.07, head=D(-4), look=.2),   # she gathers herself
            .75: rest | dict(lean=0, look=.5),
            s - .1: rest,
            s + .22: rest | dict(lean=D(-7), dip=-.07, head=D(5)),        # and comes to a stop over her feet
            s + .55: rest | dict(lean=D(1), look=-.2),
            s + .75: rest | dict(lean=D(3), dip=-.03, shoulder=D(-14), elbow=D(30), look=-.6),
            s + 1.08: rest | dict(lean=D(-7), shoulder=D(112), elbow=D(48), hand=D(8), head=D(9), look=-1),
            s + 1.30: rest | dict(lean=D(-8), shoulder=D(108), elbow=D(8), hand=D(-26), head=D(11), look=-1),
            s + 1.52: rest | dict(lean=D(-6), shoulder=D(110), elbow=D(52), hand=D(24), head=D(8), look=-1),
            s + 1.74: rest | dict(lean=D(-8), shoulder=D(108), elbow=D(8), hand=D(-26), head=D(11), look=-1),
            s + 1.96: rest | dict(lean=D(-6), shoulder=D(110), elbow=D(52), hand=D(24), head=D(8), look=-1),
            s + 2.45: rest | dict(lean=D(1), dip=-.02),
            s + 2.8: rest}, late)
        if pushed:  # every pose further from rest, and the way there longer
            for k, p in self.act.keys.items():
                self.act.keys[k] = {c: v * (1.7 if c in ("lean", "dip", "head", "neck") else 1.0) for c, v in p.items()}
        self.length = s + 3.4
        self.bake()

    def body(self, t):
        c, q = self.act(t), self.q(t)
        ql = {k: self.q(t - v) for k, v in dict(arm=.03, fore=.10).items()}
        lean, _, _ = self.w.manner(q)
        turn = self.w.manner(self.q(t - .02))[1]
        hips = A([self.w.body(q) + c["dip"] * -.2, self.w.hips(q, self.THIGH + self.SHIN) + c["dip"]])
        up = math.pi / 2 + lean + c["lean"]
        back = R.chain(hips, up, self.BACK, [-.9 * lean - .6 * c["lean"], .2 * lean + .5 * c["lean"] + c["neck"]])
        out = dict(back=back, up=up, turn=turn, head=up - .75 * (up - math.pi / 2) + c["head"], look=c["look"], legs=[], arms=[], feet=[])
        for side in (0, 1):  # 0 far, 1 near
            sg = 1 if side else -1
            hip = hips + A([-sg * .06 * turn, -.02 * sg * turn])
            ankle, pitch = self.w.foot(side, q)
            ankle = ankle + A([-.05 * sg, .035 * (1 - side)])
            out["legs"].append(R.two_bones(hip, ankle, self.THIGH, self.SHIN, bend=1, soft=.05, stretch=1))
            out["feet"].append((ankle, pitch))
            arm = self.w.manner(ql["arm"])[2][side] - .10 * self.w.amount(q) * 0
            fore = self.w.manner(ql["fore"])[2][side]
            sh = back[2] + A([sg * .10 * turn, -.06 + .03 * sg * turn + (.05 * max(c['shoulder'], 0) if side else 0)])
            a = -math.pi / 2 + arm + (up - math.pi / 2) * .4 + (c["shoulder"] if side else 0) + .06
            b = max(.16, .42 + .75 * fore) * self.w.amount(q) + (c["elbow"] if side else math.radians(12)) * (1 - self.w.amount(q))
            out["arms"].append((R.chain(sh, a, (self.ARM, self.FORE), [b]), a + b + (c["hand"] if side else 0)))
        return out

    def bake(self):
        """The springs, stepped on ones over the whole clip."""
        self.loose = []
        scarf = R.LooseChain([.2] * 4, [0, .1, .05, 0], 1.45 if self.pushed else 1.9, .22 if self.pushed else .32, .84, .55)
        hair = R.LooseChain([.17] * 4, [0, .25, .2, .1], 1.7 if self.pushed else 2.3, .2 if self.pushed else .3, .86, .75)
        skirt = R.Follower([0.0, 0.0], 2.2, .38)
        for f in range(int(self.length * FPS) + 2):
            b = self.body(f / FPS)
            neck, head = b["back"][2], b["back"][3]
            hr = head + R.turn(A([-.33, .36]), b["head"] - math.pi / 2)
            hips = b["back"][0]
            if not self.springs and f:
                scarf.P = hair.P = None
            self.loose.append(dict(
                scarf=scarf(neck + A([-.12, .02]), math.radians(200), 1 / FPS),
                hair=hair(hr, math.radians(215), 1 / FPS),
                hem=skirt(hips, 1 / FPS) - hips if self.springs else A([0.0, 0.0])))

    def draw(self, d, t):
        b, l = self.body(t), self.loose[min(round(t * FPS), len(self.loose) - 1)]
        leg, arm = R.profile(.34, .27, .2), R.profile(.25, .225, .19)
        full = (self.THIGH, self.SHIN)

        def limb(J, L, r, base, dark, far=False, n=.0):
            sp = R.Spine(J, L, round=.16)
            d.fill(sp.band(lambda u: r(u) + .022), INK)
            d.fill(sp.band(r), mix(base, "#241a38", .28) if far else base)
            s = np.linspace(0, sp.length, 60)
            _, tan, _, _ = sp.frame(s)
            q, side = R.terminator(R.left(tan), LIGHT, .30)
            lo = np.where(side > 0, -1.0, q)
            hi = np.where(side > 0, q, 1.0)
            f = lambda v: (lambda u: np.interp(u, s / sp.length, v))
            d.fill(sp.band(r, f(lo), f(np.maximum(hi, lo)), caps=False), mix(dark, "#241a38", .28) if far else dark)
            return sp

        def boot(ankle, pitch, far):
            p = A([(-.10, -.12), (-.115, .0), (-.10, .13), (.09, .13), (.10, .03), (.20, -.01), (.255, -.07), (.24, -.12)])
            p = R.turn(p, pitch) + ankle
            d.fill(smooth(p, .3), INK, grow=.022)
            d.fill(smooth(p, .3), mix(BOOT, "#241a38", .28) if far else BOOT)

        def hand(at, way, far, wave=False):
            c = mix(SKIN, "#241a38", .24) if far else SKIN
            p = A([(-.03, -.075), (.1, -.085), (.17, -.045), (.185, .02), (.1, .085), (-.03, .07)])
            th = A([(.03, .05), (.09, .13), (.135, .13), (.12, .06)])
            for q in (th, p):
                d.fill(smooth(R.turn(q, way) + at, .5), INK, grow=.02)
            for q in (th, p):
                d.fill(smooth(R.turn(q, way) + at, .5), c)

        # behind the body
        J, w = b["arms"][0]
        hand(J[-1], w, True)
        limb(J, (self.ARM, self.FORE), arm, COAT, SHADE, far=True)
        tail = R.Spine(l["hair"], [.17] * 4, round=.08)
        hp = R.profile(.16, .27, .24, .05)
        d.fill(tail.band(lambda u: hp(u) + .02), INK)
        d.fill(tail.band(hp), HAIR)
        for side in (0, 1):
            boot(*b["feet"][side], side == 0)
            limb(b["legs"][side], full, leg, NAVY, "#1f2747", far=side == 0)
        # the coat: a body on the back's curve whose skirt hangs from the hips and trails
        hips, chest, neck, head = b["back"]
        up = R.unit(A([chest - hips]))[0]
        knees = [J[0] + .55 * (J[1] - J[0]) for J in b["legs"]]
        lo, hi = min(k[0] for k in knees), max(k[0] for k in knees)
        drag = np.clip(l["hem"], -.22, .22) * A([.9, .4])
        y = hips[1] - .43
        back_, front = A([lo - .27, y]) + drag, A([hi + .24, y]) + drag * .7
        w = b["turn"]
        S = lambda p, k: p + k * R.left(up)
        coat = A([S(neck, .12) + .06 * up, S(chest, .235 + .03 * abs(w)) + .02 * up, S(hips, .235), back_, (back_ + front) / 2 + A([0, -.035]) + drag * .2,
                  front, S(hips, -.215), S(chest, -.225 - .04 * abs(w)), S(neck, -.11) + .06 * up])
        d.fill(smooth(coat, .72, {3, 5}), INK, grow=.024)
        d.fill(smooth(coat, .72, {3, 5}), COAT)
        sh = A([S(neck, .02), S(chest, -.02 - .10 * w), S(hips, -.03 + .05 * w), (back_ * .35 + front * .65), front, S(hips, -.215), S(chest, -.225 - .04 * abs(w)), S(neck, -.11)])
        d.fill(smooth(sh, .72, {3, 4}), SHADE)
        d.line([S(neck, -.14), S(chest, -.155 - .05 * w), S(hips, -.15 + .04 * w), front * .86 + back_ * .14 + A([0, .02])], INK, .012)
        # head
        top = head + R.turn(A([.05, .33]), b["head"] - math.pi / 2)
        a, look = b["head"] - math.pi / 2, .35 + .55 * (b["look"] + 1) / 2
        T = lambda p: R.turn(A(p, float), a) + top
        d.fill(R.Spine([neck - .05 * up, T((-.04, -.2))], round=0).band(.085), SKIN)
        face = A([(-.36, .02), (-.27, -.27), (-.02, -.40), (.22, -.33), (.35, -.10), (.36, .12), (.2, .34), (-.08, .42), (-.32, .28)])
        d.fill(smooth(T(face), 1), INK, grow=.022)
        d.fill(smooth(T(face), 1), SKIN)
        yaw = .75 * look
        P = lambda p, lift=0: T(R.globe(A(p, float), (0, 0), (.37, .41), yaw, lift=lift)[0])
        th = np.linspace(0, 2 * math.pi, 24, endpoint=False)
        blink = .12 if (t % 2.3) < .1 else 1.0
        for ex in (-.13, .13):
            d.fill(P(np.stack([ex + .034 * np.cos(th), -.03 + .058 * blink * np.sin(th)], -1)), INK)
            d.fill(P(np.stack([ex * 1.55 + .05 * np.cos(th), -.15 + .032 * np.sin(th)], -1)), BLUSH)
            d.line(P(A([(ex - .045, .085), (ex, .108), (ex + .045, .09)])), HAIR, .02)
        smile = .5 + .5 * (b["look"] < -.4)
        d.line(P(A([(-.06, -.185), (0, -.185 - .035 * smile), (.06, -.185)])), INK, .016)
        d.line(P(A([(-.012, -.085), (.016, -.1), (-.006, -.115)]), .12), BLUSH, .02)
        cap = A([(-.40, -.16), (-.44, .12), (-.33, .38), (-.05, .52), (.24, .44), (.385, .2), (.37, .03), (.27, .17), (.10, .235),
                 (-.10, .17), (-.19, .0), (-.23, -.17)])
        d.fill(smooth(T(cap), .85, {6, 11}), INK, grow=.02)
        d.fill(smooth(T(cap), .85, {6, 11}), HAIR)
        # scarf: a tail and the wrap
        sc = R.Spine(l["scarf"], [.2] * 4, round=.08)
        sp = R.profile(.14, .18, .2, .22)
        d.fill(sc.band(lambda u: sp(u) + .02), INK), d.fill(sc.band(sp), SCARF)
        wrap = R.Spine([S(neck, .16) + .07 * up, S(neck, 0) + .01 * up, S(neck, -.15) + .06 * up], round=.08)
        d.fill(wrap.band(.115), INK), d.fill(wrap.band(.095), SCARF)
        # the near arm
        J, w = b["arms"][1]
        hand(J[-1], w, False)
        limb(J, (self.ARM, self.FORE), arm, COAT, SHADE)


def mix(a, b, k):
    a, b = rgb(a), rgb(b)
    return "#%02x%02x%02x" % tuple(round(255 * (x * (1 - k) + y * k)) for x, y in zip(a, b))


def smooth(p, tension=1.0, corners=()):
    """A closed smooth outline through p, with corners where named."""
    p = A(p, float)
    n = len(p)
    out = []
    t = (np.roll(p, -1, 0) - np.roll(p, 1, 0)) / 6 * tension
    u = np.linspace(0, 1, 13)[:-1, None]
    for i in range(n):
        j = (i + 1) % n
        a = p[i] + (0 if i in corners else 1) * t[i]
        b = p[j] - (0 if j in corners else 1) * t[j]
        out.append((1 - u) ** 3 * p[i] + 3 * u * (1 - u) ** 2 * a + 3 * u * u * (1 - u) * b + u ** 3 * p[j])
    return np.concatenate(out)


class Draw:
    def __init__(self):
        self.s = cairo.ImageSurface(cairo.FORMAT_RGB24, W * SS, H * SS)
        self.c = cairo.Context(self.s)

    def camera(self, x, y, zoom):
        k = zoom * H * SS / 5.2
        self.c.set_matrix(cairo.Matrix(k, 0, 0, -k, W * SS / 2 - k * x, H * SS * .5 + k * y))

    def path(self, p):
        self.c.new_path()
        for q in p:
            self.c.line_to(*q)

    def fill(self, p, color, alpha=1.0, grow=0.0):
        self.path(p), self.c.close_path()
        self.c.set_source_rgba(*rgb(color), alpha)
        if grow:
            self.c.set_line_width(2 * grow), self.c.set_line_join(cairo.LINE_JOIN_ROUND), self.c.stroke_preserve()
        self.c.fill()

    def line(self, p, color, width):
        p = A(p, float)
        self.c.new_path(), self.c.move_to(*p[0])
        t = np.gradient(p, axis=0) / 3
        for i in range(len(p) - 1):
            self.c.curve_to(*(p[i] + t[i]), *(p[i + 1] - t[i + 1]), *p[i + 1])
        self.c.set_source_rgb(*rgb(color)), self.c.set_line_width(width), self.c.set_line_cap(cairo.LINE_CAP_ROUND), self.c.stroke()

    def world(self, camx):
        c = self.c
        c.identity_matrix()
        g = cairo.LinearGradient(0, 0, 0, H * SS)
        for k, h in ((0, "#f7c9a0"), (.55, "#f6dcb8"), (.8, "#fbeed6")):
            g.add_color_stop_rgb(k, *rgb(h))
        c.set_source(g), c.paint()
        rng = np.random.default_rng(5)
        for depth, col, base, amp in ((.25, "#e9b490", 1.9, .8), (.5, "#d79a86", 1.1, .6)):
            self.camera(camx * depth, 1.65, 1)
            x = np.linspace(-8, 14, 200)
            y = base + amp * (.5 * np.sin(x * .9 + 3 * depth) + .3 * np.sin(x * 2.1 + 9 * depth))
            self.fill(np.concatenate([np.stack([x, y], -1), [(14, -3), (-8, -3)]]), col)
        self.camera(camx, 1.65, 1)
        self.fill(A([(-20, 0.05), (30, 0.05), (30, -3), (-20, -3)]), "#8d5a66")
        self.fill(A([(-20, 0.05), (30, 0.05), (30, -.03), (-20, -.03)]), "#a7707a")
        for x in np.arange(-10, 20, 1.3):
            z = rng.uniform(-.85, -.2)
            self.line([(x + rng.uniform(-.4, .4), z), (x + rng.uniform(.5, 1.0), z)], "#7a4a5a", .02)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out"), ap.add_argument("--twos", action="store_true"), ap.add_argument("--pushed", action="store_true"), ap.add_argument("--follow", action="store_true", help="the camera keeps her in the middle"), ap.add_argument("--sheet")
    ap.add_argument("--no-springs", action="store_true"), ap.add_argument("--no-overlap", action="store_true")
    a = ap.parse_args()
    girl = Girl(5.6, not a.no_springs, not a.no_overlap, a.pushed)
    n = int(girl.length * FPS)
    cam = R.Follower([0.0], .5, 1.0)
    at = lambda t: (1.0 if a.follow else .72) * girl.w.body(girl.q(t)) + (.12 if a.follow else .3)
    cam.x = cam.u = A([at(0)])
    cams = [float(cam(A([at(f / FPS + (.3 if a.follow else 0))]), 1 / FPS)[0]) for f in range(n)]
    d = Draw()
    ff = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "bgr0", "-s", f"{W * SS}x{H * SS}", "-r", str(FPS),
                           "-i", "-", "-vf", f"scale={W}:{H}:flags=area", "-c:v", "libx264", "-crf", "16", "-pix_fmt", "yuv420p", a.out], stdin=subprocess.PIPE)
    cells = []
    for f in range(n):
        t = R.on_twos(f / FPS, FPS) if a.twos else f / FPS
        d.world(cams[f])
        h = girl.body(t)["back"][0]
        d.c.save(), d.c.translate(h[0], -.02), d.c.scale(1, .11)
        d.c.arc(0, 0, .62, 0, 7), d.c.set_source_rgba(.25, .1, .25, .35), d.c.fill(), d.c.restore()
        girl.draw(d, t)
        d.s.flush()
        ff.stdin.write(bytes(d.s.get_data()))
        if a.sheet and f % max(n // 24, 1) == 0 and len(cells) < 24:
            cells.append(np.ndarray((H * SS, W * SS, 4), np.uint8, bytes(d.s.get_data()))[::4, ::4, 2::-1])
    ff.stdin.close(), ff.wait()
    if a.sheet:
        from PIL import Image
        g = np.concatenate([np.concatenate(cells[i:i + 4], 1) for i in range(0, len(cells) - 3, 4)], 0)
        Image.fromarray(g).save(a.sheet)
    print(a.out, n, "frames")


if __name__ == "__main__":
    main()
