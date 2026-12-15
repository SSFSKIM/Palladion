# Cube Shell — C12 development workload

An original mesh-only diagram for the identity 6³ − 5³ = 91. One warm outer shell
and a blue interior use 216 instances of the same 12-triangle mesh. The last
corner unit slides into place. The gaps separate units for legibility; this
illustrates **count**, not the physical volume occupied by the inset boxes.

Six seconds at 30 Hz: hold, key-light intensity, key-light rotation, corner
motion, camera orbit, hold. `cube_shell.lesson()` builds the base. The
`revised=True` version changes key-light intensity only. `renumber=True`
inserts a non-drawing tracker before the surfaces; the colour keys agree
while all 216 opening entity indices change. No imported assets, expression
surfaces, screen labels, shadows or indirect lighting. All units are
translucent. This is neither a holdout nor a complete narrated lesson.

Build with the renderer's own SDK and tool. From the repository root:

    tools/env cmake --build --preset release --target pld-ir pld-cube-shell
    tools/env python3 -B cpp/render/view3d/tests/test_cube_shell.py

The probe uses the real package evaluator and a trace mesh store. With one
shutter step it proves stationary intervals before description and counts
candidate draws intersecting the changed regions (including old locations).
At eight steps it independently counts views after within-frame sharing and
the pixels in one full opening plus the swept 16×16-aligned regions of the
remaining views. Counts do not establish rendered equality, useful GPU work
or time. In particular, time-dependent lights in the current package writer
are sampled at shutter opening, not once per shutter step.
