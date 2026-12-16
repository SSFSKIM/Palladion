"""The transfer study has an independent point oracle; no native build."""
import unittest

import reflector as r


class Transfer(unittest.TestCase):
    def test_glint_through_pane(self):
        # Independent chord intersections and direct shading vs projected
        # quadrature. The probe crosses a moving beam and pane on this frame.
        for x, y in ((5.125, 3.625), (5.875, 3.375), (6.375, 3.125)):
            args = (x, y, 2.5, .035, True)
            ref = r.sample(*args, r.Count(), 32, True)
            result = r.event_lane(*args, r.Count(), 'gauss')
            for actual, expected in zip(result, ref):
                self.assertAlmostEqual(actual, expected, delta=.00002)

    def test_skewed_panel(self):
        # The peak can be right up against a cut. The symmetric rule then
        # samples a different visibility state.
        for centre, var in ((.12, .064), (.97, .008), (.48, .03)):
            nodes = r.pair(0., 1., centre, var)
            self.assertTrue(all(0 <= t <= 1 and w > 0 for t, w in nodes))
            self.assertAlmostEqual(sum(w for t, w in nodes), 1.)
            self.assertAlmostEqual(sum(w*t for t, w in nodes), centre)
            self.assertAlmostEqual(sum(w*(t-centre)**2 for t, w in nodes), var)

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

    def test_skewness(self):
        # On [0,1] the integral of t³/(1+t²)² is (log 2)/2 - 1/4.
        from math import log
        mass, u, var = r.moments(0., 1., 0., 1.)
        rule = r.gauss(0., 1., 0., 1., mass, u, var)
        self.assertAlmostEqual(mass*sum(w*t**3 for t, w in rule), log(2)/2-.25)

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
