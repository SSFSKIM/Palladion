import unittest
from random import Random
import search


class Sweeps(unittest.TestCase):
    def test_interval(self):
        # Both end tests miss a crossing; a disk held all shutter has no roots.
        self.assertEqual(search.interval(1., 1., (0., 1., 2., 0., .5)), (.25, .75))
        self.assertEqual(search.interval(1., 1., (1., 1., 0., 0., .5)), (0., 1.))
        self.assertIsNone(search.interval(1., 1., (0., 1.5, 2., 0., .5)))

    def test_row_clips(self):
        rng = Random(41)
        discs = [(rng.uniform(-8, 20), rng.uniform(-8, 16), rng.uniform(-16, 16),
                  rng.uniform(-16, 16), rng.uniform(.03, 2)) for _ in range(100)]
        discs += [(2., 0., 0., 9., .126), (12., 4., -12., 0., .3),
                  (.375, .125, 0., 0., .05)]
        self.assertEqual(search.visit(discs, 'all')[0], search.visit(discs, 'row')[0])


if __name__ == '__main__':
    unittest.main()
