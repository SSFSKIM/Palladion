"""Small independent falsifiers for the slat shot. Run with python3 -B check.py."""
from math import isclose
import unittest
import shot


class Exposure(unittest.TestCase):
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
