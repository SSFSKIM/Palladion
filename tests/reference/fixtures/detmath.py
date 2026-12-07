"""sin, cos and tan computed with IEEE-754 double additions and multiplications only.

The fixture generators must write the same bytes on every host (C1 K5.a compares strip
buffers built from them across the Mac and the L4), and the platform libm is not specified
to round its transcendental functions the same way everywhere. These are musl's ports of
fdlibm's kernels and medium-range argument reduction (error under 1 ulp), which CPython
evaluates in a fixed order with no fused multiply-add, so every host gets the same bits.

The kernels and the reduction are translated from musl's src/math/__sin.c, __cos.c, __tan.c
and __rem_pio2.c, which derive from FreeBSD's msun and carry Sun's notice, preserved here:

  ====================================================
  Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
  Copyright 2004 Sun Microsystems, Inc.  All Rights Reserved.  (__tan.c)

  Developed at SunPro, a Sun Microsystems, Inc. business.
  Permission to use, copy, modify, and distribute this
  software is freely granted, provided that this notice
  is preserved.
  ====================================================

musl's own changes to those files are under its MIT licence:
Copyright (c) 2005-2020 Rich Felker, et al. Permission is hereby granted, free of charge, to
any person obtaining a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the
Software, and to permit persons to whom the Software is furnished to do so, subject to the
following conditions: The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS",
WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE
OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
"""
import struct

_TOINT = 1.5 / 2.220446049250313e-16
_PIO4 = 7.85398163397448278999e-01
_PIO4LO = 3.06161699786838301793e-17
_INVPIO2 = 6.36619772367581382433e-01
_PIO2_1 = 1.57079632673412561417e+00
_PIO2_1T = 6.07710050650619224932e-11
_PIO2_2 = 6.07710050630396597660e-11
_PIO2_2T = 2.02226624879595063154e-21
_PIO2_3 = 2.02226624871116645580e-21
_PIO2_3T = 8.47842766036889956997e-32

_S1 = -1.66666666666666324348e-01
_S2 = 8.33333333332248946124e-03
_S3 = -1.98412698298579493134e-04
_S4 = 2.75573137070700676789e-06
_S5 = -2.50507602534068634195e-08
_S6 = 1.58969099521155010221e-10

_C1 = 4.16666666666666019037e-02
_C2 = -1.38888888888741095749e-03
_C3 = 2.48015872894767294178e-05
_C4 = -2.75573143513906633035e-07
_C5 = 2.08757232129817482790e-09
_C6 = -1.13596475577881948265e-11

_T = (3.33333333333334091986e-01, 1.33333333333201242699e-01, 5.39682539762260521377e-02,
      2.18694882948595424599e-02, 8.86323982359930005737e-03, 3.59207910759131235356e-03,
      1.45620945432529025516e-03, 5.88041240820264096874e-04, 2.46463134818469906812e-04,
      7.81794442939557092300e-05, 7.14072491382608190305e-05, -1.85586374855275456654e-05,
      2.59073051863633712884e-05)


def _bits(x):
    return struct.unpack('<Q', struct.pack('<d', x))[0]


def _high(x):
    return _bits(x) >> 32


def _ksin(x, y, iy):
    z = x * x
    w = z * z
    r = _S2 + z * (_S3 + z * _S4) + z * w * (_S5 + z * _S6)
    v = z * x
    if iy == 0:
        return x + v * (_S1 + z * r)
    return x - ((z * (0.5 * y - v * r) - y) - v * _S1)


def _kcos(x, y):
    z = x * x
    w = z * z
    r = z * (_C1 + z * (_C2 + z * _C3)) + w * w * (_C4 + z * (_C5 + z * _C6))
    hz = 0.5 * z
    w = 1.0 - hz
    return w + (((1.0 - w) - hz) + (z * r - x * y))


def _rem_pio2(x):
    """x = n * pi/2 + (y0 + y1), for |x| < 2**20 * pi/2 (fdlibm's medium path)."""
    ix = _high(x) & 0x7fffffff
    if ix >= 0x413921fb:
        raise ValueError(f'detmath: |{x}| is outside the medium argument range')
    fn = x * _INVPIO2 + _TOINT - _TOINT
    n = int(fn)
    r = x - fn * _PIO2_1
    w = fn * _PIO2_1T
    y0 = r - w
    ex = ix >> 20
    ey = (_bits(y0) >> 52) & 0x7ff
    if ex - ey > 16:
        t = r
        w = fn * _PIO2_2
        r = t - w
        w = fn * _PIO2_2T - ((t - r) - w)
        y0 = r - w
        ey = (_bits(y0) >> 52) & 0x7ff
        if ex - ey > 49:
            t = r
            w = fn * _PIO2_3
            r = t - w
            w = fn * _PIO2_3T - ((t - r) - w)
            y0 = r - w
    y1 = (r - y0) - w
    return n, y0, y1


def sin(x):
    x = float(x)
    ix = _high(x) & 0x7fffffff
    if ix <= 0x3fe921fb:
        return x if ix < 0x3e500000 else _ksin(x, 0.0, 0)
    n, y0, y1 = _rem_pio2(x)
    q = n & 3
    if q == 0:
        return _ksin(y0, y1, 1)
    if q == 1:
        return _kcos(y0, y1)
    if q == 2:
        return -_ksin(y0, y1, 1)
    return -_kcos(y0, y1)


def cos(x):
    x = float(x)
    ix = _high(x) & 0x7fffffff
    if ix <= 0x3fe921fb:
        return 1.0 if ix < 0x3e46a09e else _kcos(x, 0.0)
    n, y0, y1 = _rem_pio2(x)
    q = n & 3
    if q == 0:
        return _kcos(y0, y1)
    if q == 1:
        return -_ksin(y0, y1, 1)
    if q == 2:
        return -_kcos(y0, y1)
    return _ksin(y0, y1, 1)


def tan(x):
    """tan for |x| <= pi/4, the only range the generators use."""
    x = float(x)
    hx = _high(x)
    if (hx & 0x7fffffff) > 0x3fe921fb:
        raise ValueError(f'detmath.tan: |{x}| > pi/4')
    if (hx & 0x7fffffff) < 0x3e400000:
        return x
    y = 0.0
    big = (hx & 0x7fffffff) >= 0x3FE59428
    sign = hx >> 31
    if big:
        if sign:
            x, y = -x, -y
        x = (_PIO4 - x) + (_PIO4LO - y)
        y = 0.0
    z = x * x
    w = z * z
    r = _T[1] + w * (_T[3] + w * (_T[5] + w * (_T[7] + w * (_T[9] + w * _T[11]))))
    v = z * (_T[2] + w * (_T[4] + w * (_T[6] + w * (_T[8] + w * (_T[10] + w * _T[12])))))
    s = z * x
    r = y + z * (s * (r + v) + y) + s * _T[0]
    w = x + r
    if big:
        v = 1.0 - 2.0 * (x + (r - w * w / (w + 1.0)))
        return -v if sign else v
    return w
