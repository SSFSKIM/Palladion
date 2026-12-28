"""Writes cpp/render/view3d/src/lens_places.inc from nine files of anneal.cpp's, given in the order of the table: of the pixels that ask one by
one, of those of 2 x 2 and of those of 4 x 4, with 2, with 4 and with 8 places each.

python3 shaders/view3d/lens_places/table.py FILE.. > cpp/render/view3d/src/lens_places.inc
"""

import sys

# engine.lens.mirrors' points of the lens (lens.cpp, lens_points): the place takes where a mirrored thing is seen from the one it is given.
POINTS = [(0.0078, -0.0156), (-0.3798, -0.6659), (-0.7107, 0.2696), (0.4079, -0.5562), (-0.0043, 0.5868), (-0.1688, -0.1349), (0.0607, 0.3062), (0.6519, 0.0657)]


def shared(at):
    """Which of the points each place is given: as many places to each, and all of them as near as can be."""
    far = [[(p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 for q in POINTS] for p in at]
    whose = [i % 8 for i in range(len(at))]
    better = True
    while better:
        better = False
        for a in range(len(at)):
            for b in range(a):
                i, j = whose[a], whose[b]
                if far[a][j] + far[b][i] < far[a][i] + far[b][j] - 1e-9:
                    whose[a], whose[b], better = j, i, True
    return whose


def main(files):
    print("// Written by shaders/view3d/lens_places/table.py: right and down on the lens and the moment, in parts of 10000, and the point of engine.lens.mirrors.")
    print("constexpr std::int16_t kLensTables[3][3][16 * kLensPlaces][4] = {")
    for k in range(3):
        print("{")
        for level in range(3):
            n = 2 << level
            at = [tuple(map(float, line.split())) for line in open(files[3 * k + level])]
            assert len(at) == 16 * n, files[3 * k + level]
            whose, rows = shared(at), [None] * 16
            for y in range(4):
                for x in range(4):
                    # A pixel's row is its number along lens.slang's order of 4 x 4, and those of one point stand side by side there.
                    e = (x ^ y) & 3
                    row = (e & 1) | (y & 1) << 1 | (e & 2) << 1 | (y & 2) << 2
                    mine = sorted(range((y * 4 + x) * n, (y * 4 + x + 1) * n), key=lambda i: whose[i])
                    rows[row] = ",".join("{%d,%d,%d,%d}" % (*(round(1e4 * v) for v in at[i]), whose[i]) for i in mine)
            print("{" + ",\n".join(rows) + "},")
        print("},")
    print("};")


main(sys.argv[1:])
