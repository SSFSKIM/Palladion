"""The two figures, cut from ink: outlines in metres, x the way they look (he to +x), y up, worked out for any second.

Each part is a ring of points whose number never changes, so that all of it is one mesh whose points move."""

import math

import numpy as np


def ease(x):
    x = np.clip(x, 0, 1)
    return x*x*x*(x*(6*x - 15) + 10)


def soft(points, n):
    """A closed smooth ring through `points` (Catmull and Rom's, centripetal), n points evenly along it."""
    p = np.asarray(points, float)
    k = len(p)
    out = []
    for i in range(k):
        a, b, c, d = p[i - 1], p[i], p[(i + 1) % k], p[(i + 2) % k]
        t0 = 0
        t1 = t0 + max(np.linalg.norm(b - a), 1e-9)**.5
        t2 = t1 + max(np.linalg.norm(c - b), 1e-9)**.5
        t3 = t2 + max(np.linalg.norm(d - c), 1e-9)**.5
        t = np.linspace(t1, t2, 24, endpoint=False)[:, None]
        A1 = (t1 - t)/(t1 - t0)*a + (t - t0)/(t1 - t0)*b
        A2 = (t2 - t)/(t2 - t1)*b + (t - t1)/(t2 - t1)*c
        A3 = (t3 - t)/(t3 - t2)*c + (t - t2)/(t3 - t2)*d
        B1 = (t2 - t)/(t2 - t0)*A1 + (t - t0)/(t2 - t0)*A2
        B2 = (t3 - t)/(t3 - t1)*A2 + (t - t1)/(t3 - t1)*A3
        out.append((t2 - t)/(t2 - t1)*B1 + (t - t1)/(t2 - t1)*B2)
    q = np.concatenate(out)
    q = np.concatenate([q, q[:1]])
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
    at = np.linspace(0, s[-1], n, endpoint=False)
    return np.stack([np.interp(at, s, q[:, 0]), np.interp(at, s, q[:, 1])], 1)


def turned(p, a, about=(0, 0)):
    c, s = math.cos(a), math.sin(a)
    q = np.asarray(p, float) - about
    return np.stack([c*q[..., 0] - s*q[..., 1], s*q[..., 0] + c*q[..., 1]], -1) + about


def spline(xs, ys, at):
    """A smooth line through (xs, ys) that never swings past them (Fritsch and Carlson)."""
    xs, ys = np.asarray(xs, float), np.asarray(ys, float)
    h, d = np.diff(xs), np.diff(ys)/np.diff(xs)
    m = np.zeros_like(ys)
    m[0], m[-1] = d[0], d[-1]
    for i in range(1, len(xs) - 1):
        m[i] = 0 if d[i - 1]*d[i] <= 0 else 3*(h[i - 1] + h[i])/((2*h[i] + h[i - 1])/d[i - 1] + (h[i] + 2*h[i - 1])/d[i])
    i = np.clip(np.searchsorted(xs, at, side="right") - 1, 0, len(xs) - 2)
    t = (at - xs[i])/h[i]
    t = np.clip(t, 0, 1)
    return ((2*t**3 - 3*t**2 + 1)*ys[i] + (t**3 - 2*t**2 + t)*h[i]*m[i] + (3*t**2 - 2*t**3)*ys[i + 1] + (t**3 - t**2)*h[i]*m[i + 1])


def limb(a, b, c, widths, n=9):
    """A sleeve or a trouser leg along a, b, c, bent round at b: a ring, one side down and the other back up."""
    a, b, c = (np.asarray(p, float) for p in (a, b, c))
    t = np.linspace(0, 1, 2*n + 1)
    # a line that rounds its corner
    r = .24
    pts = []
    for s in t:
        if s < .5 - r/2:
            pts.append(a + (b - a)*s/.5)
        elif s > .5 + r/2:
            pts.append(b + (c - b)*(s - .5)/.5)
        else:
            u = (s - .5 + r/2)/r
            p, q = a + (b - a)*(1 - r), b + (c - b)*r
            pts.append((1 - u)**2*p + 2*u*(1 - u)*b + u*u*q)
    m = np.array(pts)
    d = np.gradient(m, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True) + 1e-12
    w = spline([0, .25, .5, .75, 1], widths, t)[:, None]/2
    side = np.stack([-d[:, 1], d[:, 0]], 1)
    return np.concatenate([m + side*w, (m - side*w)[::-1]])


def two_bones(a, c, la, lb, way):
    """Where the joint between lies: `way` 1 or -1, which side of the line from a to c."""
    a, c = np.asarray(a, float), np.asarray(c, float)
    d = c - a
    L = min(np.linalg.norm(d), .9995*(la + lb))
    e = d/np.linalg.norm(d)
    x = (la*la - lb*lb + L*L)/(2*L)
    y = math.sqrt(max(la*la - x*x, 0))
    return a + e*x + way*y*np.array([-e[1], e[0]]), a + e*L


# ---------------------------------------------------------------- him: what doesn't bend
HEAD = .94*soft([(-.01, .300), (.045, .300), (.088, .272), (.108, .232), (.111, .205), (.104, .190), (.122, .165), (.153, .140),
                 (.147, .127), (.124, .124), (.146, .112), (.180, .090), (.204, .045), (.214, -.010), (.212, -.070), (.196, -.130), (.170, -.185),
                 (.150, -.165), (.115, -.120), (.070, -.085), (.020, -.070), (-.040, -.055), (-.095, -.040), (-.110, -.010), (-.158, .012), (-.144, .040),
                 (-.128, .080), (-.130, .130), (-.122, .185), (-.098, .247), (-.058, .288)], 100)
# a wide soft hat, a little dented: brim and crown in one ring; its own origin is the middle of the brim
HAT = soft([(-.215, -.022), (-.10, -.004), (.00, .000), (.10, -.006), (.205, -.036), (.214, -.027), (.150, .010), (.118, .030),
            (.112, .080), (.096, .128), (.055, .143), (.010, .128), (-.040, .142), (-.090, .134), (-.112, .092), (-.120, .035),
            (-.150, .018), (-.222, -.010)], 80)
SHOE = soft([(-.075, .075), (-.078, .02), (-.070, .0), (.02, .0), (.15, .0), (.190, .008), (.195, .028), (.165, .050), (.10, .066),
             (.055, .095), (-.03, .100)], 40)
HAND = soft([(-.03, -.028), (.035, -.036), (.085, -.024), (.098, .002), (.075, .022), (.03, .032), (-.03, .028)], 24)

# the coat: how far its front and its back lie from the back's line, by height
LEVELS = np.array([1.485, 1.44, 1.38, 1.30, 1.20, 1.10, 1.00, .90, .80, .70, .60, .53])
FRONT = np.array([.045, .070, .102, .144, .200, .244, .264, .262, .242, .220, .210, .208])
BACK = np.array([-.085, -.125, -.160, -.176, -.168, -.150, -.130, -.126, -.142, -.168, -.198, -.220])

THIGH, SHIN, HIP, ANKLE = .405, .405, .872, .085


def steps(start, stop, first, tempo, length):
    """Footfalls (seconds, place, which foot) of a walk from `start` to `stop`, the last one setting the feet beside each other."""
    n = max(int(round((stop - start)/length)), 1)
    length = (stop - start)/n
    falls = [(first + tempo*(k + 1), start + length*(k + .5), k % 2) for k in range(n)]
    falls.append((first + tempo*(n + 1.02), stop + .05, n % 2))
    falls.append((first + tempo*(n + 1.80), stop - .09, 1 - n % 2))          # and the other foot comes up beside it
    return falls, length


class Him:
    """An old man walks from `start` to `stop`, stands, and takes off his hat."""

    def __init__(self, start, stop, first, tempo=.53, length=.64, hat=6.0):
        self.start, self.stop, self.first, self.hat = start, stop, first, hat
        self.falls, self.length = steps(start, stop, first, tempo, length)
        self.tempo = tempo
        # the hips: over the middle of the feet, seen through a soft window
        t = np.arange(0, 12, 1/240)
        feet = [np.full_like(t, start + .07), np.full_like(t, start - .07)]
        for s, x, f in self.falls:
            a = ease((t - (s - .43*tempo*1.6))/(.86*tempo))
            feet[f] = feet[f] + a*(x - feet[f])
        self.t, self.feet = t, feet
        w = np.hanning(int(.62*240))
        w /= w.sum()
        m = np.pad((feet[0] + feet[1])/2, len(w)//2, mode="edge")
        self.hips = np.convolve(m, w, "same")[len(w)//2:len(w)//2 + len(t)]

    def foot(self, f, t):
        """Where the foot stands, how high it is and how it is tilted."""
        x, lift, tilt = np.interp(t, self.t, self.feet[f]), 0., 0.
        for s, _, g in self.falls:
            if g == f:
                u = (t - (s - .43*self.tempo*1.6))/(.86*self.tempo)
                if 0 < u < 1:
                    lift += .075*math.sin(math.pi*u**.8)**1.5
                    tilt += -.55*math.sin(math.pi*min(u*1.6, 1))*(1 - u)**.5 + .30*math.sin(math.pi*np.clip((u - .45)/.75, 0, 1))
                elif 1 <= u < 1.25:  # the toe goes down after the heel has come
                    tilt += .30*math.sin(math.pi*.55/.75)*(1 - ease((u - 1)/.25))
        return x, lift, tilt

    def pace(self, t):
        d = .02
        return float((np.interp(t + d, self.t, self.hips) - np.interp(t - d, self.t, self.hips))/(2*d))

    def at(self, t):
        """All rings at second t, by name, from the back to the front."""
        v = self.pace(t)
        go = min(abs(v)/.95, 1)
        x = float(np.interp(t, self.t, self.hips))
        swing = float(np.interp(t, self.t, self.feet[0]) - np.interp(t, self.t, self.feet[1]))   # which foot is ahead, and how far
        up = HIP - .040*(abs(swing)/.6)**2 - .004 + .004*math.sin(1.9*t)
        hip = np.array([x, up])
        h = self.hat
        reach = ease((t - h)/.62)                       # the hand goes up to the brim
        lift = ease((t - h - .66)/.62)                   # and takes the hat off
        bow = ease((t - h - .55)/.85)
        lean = -.045 + .055*go + .24*bow - .035*math.sin(math.pi*np.clip((t - h + .35)/.9, 0, 1))
        out = {}

        legs = []
        for f in (0, 1):
            fx, fy, tilt = self.foot(f, t)
            sole = np.array([fx, fy])
            pivot = sole + ((.13, 0) if tilt < 0 else (-.06, 0))
            ankle = turned(sole + (-.02, ANKLE), tilt, pivot)
            top = hip + (.012*(1 if f == 0 else -1), 0)
            knee, ankle = two_bones(top, ankle, THIGH, SHIN, 1)
            shoe = turned(SHOE + sole, tilt, pivot)
            legs.append((limb(top + (0, .03), knee, ankle + (0, -.035), (.200, .185, .150, .140, .150)), shoe))
        out["leg1"], out["shoe1"] = legs[1]
        out["leg0"], out["shoe0"] = legs[0]

        # the coat hangs from the shoulders: its skirts swing after the legs and trail in the walk
        s = np.clip((HIP + .12 - LEVELS)/(HIP + .12 - LEVELS[-1]), 0, 1)
        w = spline([0, 1], [0, 1], s)
        flap = .030*math.sin(2.1*t + .7) + .012*math.sin(5.3*t)
        ahead = .11*np.clip(abs(swing) - .15, 0, 1)
        front = FRONT + w*(ahead*.95 - .05*go + .006*math.sin(3.1*t))
        back = BACK - w*(ahead*.60 + .07*go) - w**2*(.02 + flap*.7)
        breath = .004*math.sin(1.9*t)
        n = 30
        at = np.linspace(LEVELS[0], LEVELS[-1], n)
        fr = spline(-LEVELS, front + breath*(1 - w), -at)
        ba = spline(-LEVELS, back, -at)
        yy = at + (up - HIP)
        bend = np.clip((yy - up)/.5, 0, 1)**1.2
        ring = np.concatenate([np.stack([x + fr, yy], 1), np.stack([x + ba, yy], 1)[::-1]])
        curve = np.concatenate([bend, bend[::-1]])
        c, sn = np.cos(-lean*curve), np.sin(-lean*curve)
        q = ring - hip
        out["coat"] = np.stack([c*q[:, 0] - sn*q[:, 1], sn*q[:, 0] + c*q[:, 1]], 1) + hip
        body = lambda p: turned(np.asarray(p, float) + (x, up - HIP), -lean, hip)  # noqa: E731

        neck = body((-.015, 1.475))
        nod = -.03 - lean*.6 - .20*bow + .07*ease((t - h + .9)/.5)*(1 - bow) + .012*math.sin(1.3*t) + .02*go*math.sin(2*math.pi*(t - self.first)/self.tempo)
        head = lambda p: turned(np.asarray(p, float) + neck, nod, neck)  # noqa: E731
        out["head"] = head(HEAD)
        seat = head((.002, .222))                        # where the hat sits
        shoulder = body((-.035, 1.375))
        rest = body((-.175, .985))                       # the hands lie on his back
        rest = rest + (.004*math.sin(2*math.pi*(t - self.first)/self.tempo)*go, 0)
        brim = head((.185, .205))
        away = body((.47, 1.60)) + (.0, .012*math.sin(2.3*t))
        # the hand: an arc from the back, in front of the chest, up to the brim, then out with the hat
        way = np.array([rest, body((.10, 1.02)), body((.40, 1.30)), brim])
        u = reach
        b = [(1 - u)**3, 3*u*(1 - u)**2, 3*u*u*(1 - u), u**3]
        hand = sum(k*p for k, p in zip(b, way))
        v2 = lift
        mid = (brim + away)/2 + (.03, .16)
        hand = hand if lift == 0 else (1 - v2)**2*brim + 2*v2*(1 - v2)*mid + v2*v2*away
        long = ease(u/.5)                                # an arm on the back is seen shortened
        elbow, wrist = two_bones(shoulder, hand, .25 + .06*long, .215 + .07*long, -1)
        out["arm"] = limb(shoulder, elbow, wrist, (.150, .150, .128, .105, .098))
        d = wrist - elbow
        a = math.atan2(d[1], d[0])
        out["hand"] = turned(HAND, a) + wrist
        tilt = nod + .06*reach*(1 - lift) - .62*lift + .02*math.sin(2.3*t)*lift
        hold = (.190, -.030)                             # where on the brim the hand has it
        place = seat if lift == 0 else None
        if place is None:                                # it goes with the hand from here on
            grip0 = seat + turned(hold, nod + .06)
            place = hand + (grip0 - brim)*(1 - lift) + (.045*lift, .02*lift) - turned(hold, tilt)
        out["hat"] = turned(HAT, tilt) + place
        return out


# ---------------------------------------------------------------- her: she looks to -x, at him
BUN = soft([(-.02, .245), (-.065, .228), (-.092, .190), (-.098, .160), (-.112, .138), (-.100, .124), (-.098, .104), (-.082, .076), (-.040, .066),
            (.0, .05), (.03, .06), (.066, .10), (.092, .135), (.125, .150), (.150, .180), (.143, .220), (.105, .235), (.070, .225), (.03, .244)], 60)


class Her:
    """She stands on the hill and lifts a hand at `when`."""

    def __init__(self, when=7.0):
        self.when = when

    def at(self, t):
        up = ease((t - self.when)/.75)
        sway = .010*math.sin(1.3*t)
        wind = lambda k, y: .035*math.sin(3.1*t + k + 2.2*y) + .02*math.sin(5.7*t + 2*k)  # noqa: E731
        L = np.array([1.42, 1.36, 1.28, 1.18, 1.08, 1.00, .92, .75, .50, .25, .03, .0])
        F = np.array([-.045, -.085, -.120, -.128, -.095, -.080, -.100, -.150, -.200, -.245, -.285, -.280])   # towards him
        B = np.array([.045, .070, .085, .080, .070, .075, .150, .230, .285, .345, .420, .425])
        n = 34
        at = np.linspace(L[0], L[-1], n)
        w = np.clip((1.0 - at)/1.0, 0, 1)
        f = spline(-L, F, -at) + sway*np.clip(at, 0, 1.4) + .25*w*np.array([wind(0, y) for y in at])*.6
        b = spline(-L, B, -at) + sway*np.clip(at, 0, 1.4) + w**1.3*(.05 + np.array([wind(1.4, y) for y in at]))
        out = {"dress": np.concatenate([np.stack([f, at], 1), np.stack([b, at], 1)[::-1]])}
        neck = np.array([sway*1.4, 1.40])
        out["head"] = turned(BUN + neck, .04 + .03*math.sin(.9*t) - .05*up, neck)
        out["neck"] = limb(neck + (0, -.05), neck + (0, .02), neck + (.0, .10), (.085, .075, .072, .072, .075), 4)
        shoulder = neck + (-.01, -.075)
        rest, high = np.array([-.150, 1.005]), np.array([-.36, 1.70])
        mid = np.array([-.52, 1.25])
        hand = (1 - up)**2*rest + 2*up*(1 - up)*mid + up*up*high + (up*.03*math.sin(7.5*(t - self.when)), 0)
        elbow, wrist = two_bones(shoulder, hand, .19 + .08*up, .17 + .10*up, 1)
        out["arm"] = limb(shoulder, elbow, wrist, (.105, .092, .075, .060, .050))
        d = wrist - elbow
        out["hand"] = turned(HAND*.8, math.atan2(d[1], d[0])) + wrist
        return out


def triangles(ring):
    """Ear clipping of one simple ring."""
    p = np.asarray(ring, float)
    area = np.sum(p[:, 0]*np.roll(p[:, 1], -1) - np.roll(p[:, 0], -1)*p[:, 1])/2
    idx = list(range(len(p))) if area > 0 else list(range(len(p)))[::-1]
    q = p[idx]
    e = np.roll(q, -1, 0) - q
    f = np.roll(e, -1, 0)
    if (e[:, 0]*f[:, 1] - e[:, 1]*f[:, 0] >= -1e-12).all():          # convex: a fan
        return np.array([(idx[0], idx[i], idx[i + 1]) for i in range(1, len(idx) - 1)])
    cross = lambda a, b, c: (b[0] - a[0])*(c[1] - a[1]) - (b[1] - a[1])*(c[0] - a[0])  # noqa: E731
    out = []
    while len(idx) > 3:
        best = None
        for i in range(len(idx)):
            a, b, c = p[idx[i - 1]], p[idx[i]], p[idx[(i + 1) % len(idx)]]
            k = cross(a, b, c)
            if k <= 1e-14:
                continue
            q = p[[j for j in idx if j not in (idx[i - 1], idx[i], idx[(i + 1) % len(idx)])]]
            inside = ((b[0] - a[0])*(q[:, 1] - a[1]) - (b[1] - a[1])*(q[:, 0] - a[0]) >= -1e-12) & \
                     ((c[0] - b[0])*(q[:, 1] - b[1]) - (c[1] - b[1])*(q[:, 0] - b[0]) >= -1e-12) & \
                     ((a[0] - c[0])*(q[:, 1] - c[1]) - (a[1] - c[1])*(q[:, 0] - c[0]) >= -1e-12)
            if inside.any():
                continue
            shape = k/(np.sum((a - b)**2) + np.sum((b - c)**2) + np.sum((c - a)**2))
            if best is None or shape > best[0]:
                best = (shape, i)
        if best is None:
            idx.pop(0)
            continue
        i = best[1]
        out.append((idx[i - 1], idx[i], idx[(i + 1) % len(idx)]))
        idx.pop(i)
    out.append(tuple(idx))
    return np.array(out)
