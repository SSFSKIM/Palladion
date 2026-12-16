"""Small independent falsifiers for the slat shot. Run with python3 -B check.py."""
from math import isclose
import unittest
import shot


class Exposure(unittest.TestCase):
    def test_label_schedule(self):
        # The whole sequence, including equal-area point swaps, must survive a crop.
        template = shot.compile_stroke(shot.Work())
        for j in range(-8, 9):
            start = 10 + j/32
            for x in range(14, 20):
                self.assertEqual(shot.classes(start, x, shot.Work()),
                                 shot.lookup(start, x, template, shot.Work()))

    def test_shifted(self):
        # A glint moving across the Screen stroke at 1/8 nominal roughness.
        # Endpoint reuse must not carry over an opaque gap or cross lanes.
        for f, x in ((8, 16), (6, 11), (14, 27), (9, 18)):
            for phase in (-3/16, 5/64, 1/512):
                opts = dict(phase=phase, rough=.005, shift=-.09375)
                a = shot.expose(f, x, **opts)
                b = shot.uniform(f, x, 8192, **opts)
                self.assertAlmostEqual(a.code, b.code, delta=.005)
                self.assertAlmostEqual(a.energy, b.energy, delta=.0001)
                for pack in (1, 4, 8):
                    c = shot.expose(f, x, pack=pack, **opts)
                    self.assertEqual(a[:2], c[:2])
                    self.assertLessEqual(c.work.peak, 4*pack)
                    self.assertLessEqual(a.work.norms, c.work.norms)

    def test_glint(self):
        # Symmetric sweep of a constant-width strip across the entire lobe.
        # Time integral = width / speed, minus the analytically known tails.
        # Clip the upper edge to the centre for the second case.
        for edge in (0.125, 0.0):
            def norm(z):
                return (z*z + .5**2)**.5
            expected = (norm(1.125)-norm(.875)+norm(1+edge)-norm(1-edge)) / 4
            self.assertAlmostEqual(shot.mass(-1.125, .875, -1+edge, 1+edge, .5),
                                   expected, places=13)
        self.assertAlmostEqual(shot.mass(-1, -1, 1, 1, 1), 2**-.5)

    def test_cover(self):
        # Track the only lit point: either fully hide it or reveal it.
        lit = [0, 0, 4, 0]
        hidden = (.25, (False, False, True, False))
        open_ = (.25, (False, True, False, False))
        self.assertEqual(shot.pool(hidden, lit), 0)
        self.assertAlmostEqual(shot.pool(open_, lit), 4/3)
        # Same area, new point, so even the exposed radiance cannot pool.
        pair = [(hidden, .5, 0), (open_, .5, 2/3)]
        self.assertLess(shot.finish(pair), shot.finish([(open_, 1, 2/3)]))

    def test_intervals(self):
        # Direct time sampling does not use roots, primitive or interval traversal.
        for f in range(16):
            for x in {round(1+1.875*f), round(2+1.875*f), (f*5)%32}:
                with self.subTest(f=f, x=x):
                    a = shot.expose(f, x)
                    b = shot.uniform(f, x, 2048)
                    self.assertTrue(isclose(a.energy, b.energy, abs_tol=.0001), (a, b))
                    self.assertAlmostEqual(a.code, b.code, delta=.01)
                    self.assertEqual(a.work.runs, b.work.runs)


if __name__ == "__main__":
    unittest.main()
