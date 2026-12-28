"""Offline, one estimate per target pixel. Colour values are premultiplied."""

from time import perf_counter

import numpy as np
from fit import features, fit, luma, mean, rebuild


def guides(p):
    return features(p.base("quiet"), p.albedo, p.metal, p.normal, p.z, p.rough, "shape")


def components(p):
    base = p.base("quiet")
    lamp = (base - p.own).clip(0)
    shadow = p.base("shaded") - base
    # Newly classified glints do not have a lobe of their own in the record.
    # Account for the held light once, assign its share in proportion to the lobes.
    rest = (p.carry("full") - p.base("shaded")).clip(0)
    mirror = p.reflected / (p.matte + p.reflected).clip(1e-8) * rest
    return lamp, shadow, rest - mirror, mirror


def shrink(target, predicted, variance, strength):
    # Estimate what fraction of the local difference is real structure.
    # A 3x3 window avoids following single path outliers.
    err = mean(luma(target - predicted) ** 2, 1)
    noise = mean(variance, 1)
    trust = np.minimum(1, strength * noise / (err + 1e-9))
    return target + trust[..., None] * (predicted - target)


def predict(p, x, radii=(1, 2, 1), damping=0.001, protect=True):
    lamp, shadow, matte, mirror = components(p)
    # Demodulate lamp visibility: a model near a dim lamp should not be
    # dominated by observations on the far side of a bright edge.
    w = (p.cover.mean(axis=2) > 0).astype("f")
    g = luma(lamp).clip(0.001)
    visibility = shadow / g[..., None]
    v = fit(x, visibility, w * (g > 0.001), radii[0], damping)
    s = (v * g[..., None]).clip(-lamp, 0)
    if protect:
        s = shrink(shadow, s, p.direct_var, 1.0)
    parts = [s]
    for source, carrier, r in ((matte, p.albedo, radii[1]), (mirror, p.metal, radii[2])):
        level = luma(carrier).clip(0.02)
        incoming = source / level[..., None]
        y = fit(x, incoming, w * (level > 0.02), r, damping) * level[..., None]
        y = np.where((level <= 0.02)[..., None], source, y.clip(0))
        parts.append(y)
    return parts


def variants(p):
    x = guides(p)
    lamp, sh, a, b = components(p)
    for label, radii in [("small", (1, 2, 1)), ("wide", (2, 4, 2))]:
        t = perf_counter()
        s, m, r = predict(p, x, radii)
        print("fit-seconds", label, round(perf_counter() - t, 3), flush=True)
        yield label, rebuild(p, "quiet", s + m + r)
        yield label + "-raw-shadow", rebuild(p, "shaded", m + r)
        yield label + "-protected", rebuild(p, "quiet", s + shrink(a + b, m + r, p.variance, 0.91))
        if label == "small":
            yield "only-shadow", rebuild(p, "quiet", s + a + b)
            yield "only-matte", rebuild(p, "shaded", m + b)
            yield "only-mirror", rebuild(p, "shaded", a + r)


def code(x):
    y = (0.2126 * x[..., 0] + 0.7152 * x[..., 1] + 0.0722 * x[..., 2]).clip(0)
    return np.where(y <= 0.0031308, 12.92 * y, 1.055 * y ** (1 / 2.4) - 0.055) * 255


def blocks(e):
    h, w = np.array(e.shape) // 8
    return (e[: 8 * h, : 8 * w] ** 2).reshape(h, 8, w, 8).mean((1, 3))


def score(x, y, z=None, n=64):
    d = code(x) - code(y)
    m = blocks(d)
    q = np.sqrt(np.quantile(m, [0.99, 0.999]))
    if z is not None:
        m = m - blocks(z)
    return [
        *q,
        *np.sqrt(np.maximum(0, np.quantile(m, [0.99, 0.999]))),
        np.mean(d),
        np.std(d),
        np.mean(np.maximum(m, 0)) * n / 9,
    ]


def transport(parts, src, dst):
    # Represent each component relative to its own source of contrast.
    # The ramp avoids amplifying a nearly absent lobe.
    a = (src.base("quiet") - src.own).clip(0)
    b = (dst.base("quiet") - dst.own).clip(0)
    factors = [(a, b, 0.001), (src.albedo, dst.albedo, 0.02), (src.metal, dst.metal, 0.02)]
    result = []
    for c, (old, new, floor) in zip(parts, factors):
        ratio = (new + floor) / (old + floor)
        result.append(c * ratio.clip(0, 4))
    return result


def combine(p, parts, hold=0.0):
    # Carry the correction to each quarter without discarding light
    # variation in the part explicitly kept sharp (including shadow edges).
    v, a, b = parts
    q = p.quiet
    sh = p.shaded - q
    original = p.full - p.shaded

    def move(x, y, support):
        avg = x.mean(2)
        shape = support / support.mean(2, keepdims=True).clip(1e-8)
        ratio = x / avg[:, :, None].clip(1e-8)
        weight = np.where((avg > 1e-8)[:, :, None], (1 - hold) * shape + hold * ratio, shape)
        return y[:, :, None] * weight

    # Keep the shape of the shadow where present; never remove more
    # than the primary contribution at a quarter.
    shadow = (-sh).clip(0)
    avg = shadow.mean(2)
    vis = np.where(
        (avg > 1e-7)[:, :, None], shadow / avg[:, :, None].clip(1e-7), q / q.mean(2, keepdims=True).clip(1e-8)
    )
    direct = (q + v[:, :, None] * vis).clip(0)
    return direct + move(original, a + b, p.cover[..., None])


def guard(spatial, donor, weight, variance, scale=1):
    # Test a local change in the incoming light itself. A mirror's
    # reflected scene need not agree when its surface does. Avoid making
    # the centre's own uncertainty vanishingly small at a missed path.
    delta = luma(donor - spatial)
    err = mean(delta**2, 1)
    noise = mean(variance, 1)
    relative = (0.0002 + 0.04 * abs(luma(spatial))) ** 2
    return weight / (1 + (err / (scale * (noise + relative))) ** 2)
