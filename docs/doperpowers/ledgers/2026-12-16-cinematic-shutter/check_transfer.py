"""The transfer study has an independent point oracle; no native build."""
import unittest

import reflector as r


class Transfer(unittest.TestCase):
    def test_disk(self):
        # Unit sweep across a tangent, a near miss, then two roots inside a shutter.
        moving = (0., 0., 2., 0., .5)
        self.assertEqual(r.events(1., .5, 0, moving), [])
        self.assertEqual(r.events(1., .50001, 0, moving), [])
        self.assertEqual(r.events(1., 0., 0, moving), [.25, .75])

    def test_measure(self):
        # D denominator 1+t² over [-1,1]. Moments of (1+t²)^(-2).
        from math import pi
        m, centre, var = r.moments(-1., 1., 0., 1.)
        self.assertAlmostEqual(m, .5+pi/4)
        self.assertAlmostEqual(centre, 0.)
        self.assertAlmostEqual(var*m, pi/4-.5)

    def test_point_limit(self):
        # A tiny window should reduce to evaluating the real angular response
        # even when the light is off both axes.
        for u, x, y in ((2.75, 5.1, 3.3), (.125, .4, 1.7), (6.75, 10.5, 6.5)):
            for alpha in (.002, .035):
                lobe = r.project(x, y, alpha)
                flux = r.integrate(lobe, u-.000001, u+.000001, None)
                expected = r.direct(x, y, u, alpha)
                self.assertAlmostEqual(flux/.000002/expected, 1., delta=.000001)


if __name__ == "__main__":
    unittest.main()
