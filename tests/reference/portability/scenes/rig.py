"""A moving baked rig: a two-joint 3D arm whose joints the build steps frame by frame (a damped
pendulum and one it drives), and a 2D group carried by a spring. Frame n's pose follows from
frames 0 to n-1, so a pose that was not baked, or that a renderer kept from the frame before,
would differ when the frames are drawn in another order."""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Camera, Group, Light
from palladion.timeline.animation import Animation


def facing(back, up=(0.0, 0.0, 1.0)):
    """The rotation (x, y, z, w) that turns local +Z to `back` and local +Y near `up`."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = math.sqrt(1.0 + np.trace(m)) / 2
    return ((m[2, 1] - m[1, 2]) / (4 * w), (m[0, 2] - m[2, 0]) / (4 * w), (m[1, 0] - m[0, 1]) / (4 * w), w)


def limb(radius, length, color, key):
    """A capsule-like limb hanging from its joint at the origin."""
    return P.ParametricSurface(
        lambda u, v: (radius * X.sin(math.pi * v) * X.cos(u), radius * X.sin(math.pi * v) * X.sin(u), -length * v),
        u_range=(0, math.tau), v_range=(0.02, 0.98), resolution=(24, 24), color=color, roughness=0.4, key=key)


class Swing(Animation):
    """Steps each joint's (angle, speed) and turns the joint by the angle about its y axis: the
    shoulder is a damped pendulum, and the elbow one that the shoulder's speed drives."""

    def emit(self, compiler, interval):
        speed = upper.node.read("value", 1)
        for state, joint, rest, drive in ((upper, shoulder, 1.2, 0.0), (lower, elbow, 0.0, speed)):
            state.node.step("value", lambda s: (
                s.value[0] + s.dt * s.value[1],
                s.value[1] + s.dt * (-14.0 * X.sin(s.value[0] - rest) - 0.6 * s.value[1] - 4.0 * drive)),
                during=interval)
            half = state.node.read("value", 0) / 2
            joint.step("rotation", lambda s: (0.0, X.sin(half), 0.0, X.cos(half)), during=interval)


scene = P.Scene(fps=30)
upper, lower = P.ValueTracker(0.0, key="upper"), P.ValueTracker(0.0, key="lower")
elbow, shoulder = Group(key="elbow"), Group(key="shoulder")
elbow.translation, shoulder.translation = (0, 0, -1.7), (0, 0, 2.2)
elbow.add(limb(0.22, 1.5, "#ffbc65", "forearm").node)
shoulder.add(limb(0.3, 1.8, "#3c8fd8", "arm").node, elbow)
badge = P.VGroup(P.RoundedRectangle(width=3.8, height=0.9, corner_radius=0.2, color="#64c1db", key="plate"),
                 P.Text("baked, frame by frame", font_size=26, key="words")).shift((-4.4, -3.1, 0))

camera = Camera(key="camera")
camera.translation, camera.rotation = (5.0, -6.5, 2.2), facing((5.0, -6.5, 1.8))
sun = Light(kind="directional", key="sun")
sun.rotation, sun.illuminance = facing((0.5, -0.6, 0.7)), 5.0
sky = Light(kind="environment", key="sky")
sky.color, sky.illuminance = (0.6, 0.68, 0.85), 0.4

scene.add(upper, lower, P.Mobject(shoulder), badge, P.Mobject(camera), P.Mobject(sun), P.Mobject(sky))
scene.timeline = P.Parallel(Swing(run_time=5, key="swing"),
                            P.SpringTo(badge, (4.0, -2.6, 0), stiffness=40, damping=3, run_time=5, key="carried"))

if __name__ == "__main__":
    P.run(scene)
