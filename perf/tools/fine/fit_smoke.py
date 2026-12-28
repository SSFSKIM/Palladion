import numpy as np
from fit import Pixel, fit, rebuild, warp
from fit_parts import variance
from fit_ratio import images

# Known affine jump, no depth cues. Smoothing the direct sum would blur this.
y, x = np.mgrid[:240, :360]
rng = np.random.default_rng(1234)
feature = np.stack([x > y + 40, np.cos(0.18 * y), (y % 27 < 4)], axis=-1).astype("f")
answer = feature @ np.array([[0.6, 0.1, 0.03], [0.05, 0.05, 0.04], [0.12, 0.18, 0.1]], dtype="f") + 0.06
noise = rng.normal(0, 0.12, size=answer.shape).astype("f")
w = np.ones_like(x, dtype="f")
for r in (2, 4, 7):
    out = fit(feature, answer + noise, w, r)
    assert np.mean((out - answer) ** 2) < 0.1 * np.mean(noise**2)
assert np.array_equal(warp(feature, (y, x)), feature)
assert np.max(np.abs(fit(feature, answer, w, 3, ridge=0.0001) - answer)) < 0.003


# Two bright quarters, one dim, one uncovered. The requested mean must
# survive lifting and darkening, and no uncovered sample may acquire light.
s = np.array([[[[0.1, 0.3, 0.4], [0.2, 0.6, 0.7], [0.01, 0.02, 0.03], [0, 0, 0]]]], dtype="f")
p = Pixel(s, s, s, np.array([[[1.0, 1.0, 0.3, 0.0]]], dtype="f"), *([None] * 10))
for change in ([-0.01, -0.05, 0], [0.01, 0.02, 0.4]):
    out = rebuild(p, "shaded", np.array([[change]], dtype="f"))
    assert np.allclose(out.mean(axis=2), s.mean(axis=2) + change)
    assert not out[:, :, 3].any()


# Counting lit samples would suggest 1/3 visibility. The one bright lamp
# contributes 3/(1+3+1) to the sum. Use that on a different base.
def row(lamp, lit):
    def quarters(x):
        return np.broadcast_to(np.array(x, dtype="f")[None, :, None, None], (1, 3, 4, 3))

    empty = np.zeros((1, 3, 3), dtype="f")
    return Pixel(
        quarters(lit),
        quarters(lamp),
        quarters(lit),
        np.ones((1, 3, 4), dtype="f"),
        empty,
        empty,
        None,
        None,
        None,
        None,
        empty,
        empty,
        empty,
        None,
    )


source = row([1, 3, 1], [0, 3, 0])
target = row([2, 2, 2], [0, 0, 0])
assert np.allclose(dict(images(source, target, False))["box1"][0, 1], 1.2)

# Enumerate all independent signs of look, direction pair, primary lamps
# and continuations. One shader record packs root means over four members.
bits = np.arange(2048)[:, None] >> np.arange(11)
sign = 2 * (bits & 1) - 1
rest = 2 * sign[:, [1, 1, 2, 2]] + 4 * sign[:, 3:7]
direct = 20 + sign[:, 0:1] + 3 * sign[:, 7:]
all_light = direct + rest


def saved(value, pairs):
    return sum(np.mean((value[:, i] - value[:, j]) ** 2) * 0.5 for i, j in pairs) / 4


paired = [(0, 1), (2, 3)]
planes = np.sqrt([np.mean(all_light**2), saved(rest, paired), saved(rest, [(0, 2), (1, 3)]), saved(direct, paired)])
assert np.allclose(variance(planes, all_light.mean()), [4.0, 9.0, 16.0, 1.0])
