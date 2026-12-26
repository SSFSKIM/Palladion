"""shot4_true.py: is what the words and lines say true in every frame? Measured from the drawn places, not from the formulas that made them."""
import numpy as np, math, shot4_plan as P
worst = 0; bad = []
for f in range(P.N):
    t = f / P.FPS; (h, d) = P.reading(t); pole, _ = P.project([0, 0, 1.05], t); hub = P.project([0, 0, 0], t)[0]
    if t > P.ARRIVE + .02:                      # the angle as it lies in the picture, from London's hand to the gold one, both in the equator's plane
        a, b = (P.project(P.geo(x, 0., P.RIM), t)[0] - hub for x in (0., float(P.noon(t)))); seen = math.degrees(math.atan2(a[0] * b[1] - a[1] * b[0], a @ b))
    else: seen = -float(P.noon(t))
    if d:
        e = abs(float(d[:-1]) - seen); worst = max(worst, e); hours = seen / 15
        ok = e <= .75 and (abs(hours - (5 + 7 / 60)) < .03 if "min" in h else int(h[:-2]) <= hours + .04 < int(h[:-2]) + 1.04)
        if not ok: bad.append((f, h, d, round(seen, 2)))
s = P.unit(P.sun(8.5)); print("degrees off at most", round(worst, 2), "| false frames", bad, "| sun over Kingston at the end:", round(90 - math.degrees(math.acos(float(P.geo(P.KINGSTON, 17.9) @ s))), 1), "deg high, longitude", round(math.degrees(math.atan2(s[1], s[0])), 2), "| ship at", np.round([math.degrees(math.atan2(*P.track(1.)[[1, 0]])), math.degrees(math.asin(P.track(1.)[2]))], 2))
print([(f, *P.reading(f / 24)) for f in (155, 160, 165, 170, 175, 185, 193, 194, 195, 196, 200)])
