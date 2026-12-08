"""Manim's space and sequence helpers the shapes use, ported operation for operation.

Ported from `manim/utils/space_ops.py` (`angle_of_vector`, `cartesian_to_spherical`,
`cross`, `line_intersection`, `perpendicular_bisector`, `midpoint`, `compass_directions`,
`regular_vertices`) and `manim/utils/iterables.py` (`adjacent_n_tuples`,
`adjacent_pairs`) of Manim CE 0.20.1 (MIT; licences in this directory, NOTICE.md).
"""

from __future__ import annotations

import numpy as np

from palladion.mobject.manim_math import angle_between_vectors, normalize, rotate_vector  # noqa: F401 (re-exported)
from palladion.theme.constants import OUT, RIGHT, TAU


def angle_of_vector(vector) -> float:
    if isinstance(vector, np.ndarray) and len(vector.shape) > 1:
        if vector.shape[0] < 2:
            raise ValueError("Vector must have the correct dimensions. (2, n)")
        c_vec = np.empty(vector.shape[1], dtype=np.complex128)
        c_vec.real = vector[0]
        c_vec.imag = vector[1]
        return np.angle(c_vec)
    return np.angle(complex(*vector[:2]))


def cartesian_to_spherical(vec) -> np.ndarray:
    norm = np.linalg.norm(vec)
    if norm == 0:
        return np.zeros(3)
    r = norm
    phi = np.arccos(vec[2] / r)
    theta = np.arctan2(vec[1], vec[0])
    return np.array([r, theta, phi])


def cross(v1, v2) -> np.ndarray:
    return np.array([v1[1] * v2[2] - v1[2] * v2[1], v1[2] * v2[0] - v1[0] * v2[2], v1[0] * v2[1] - v1[1] * v2[0]])


def line_intersection(line1, line2) -> np.ndarray:
    if any(np.array([line1, line2])[:, :, 2].reshape(-1)):
        raise ValueError("Coords must be in the xy-plane.")
    padded = (np.pad(np.array(i)[:, :2], ((0, 0), (0, 1)), constant_values=1) for i in (line1, line2))
    line1, line2 = (cross(*i) for i in padded)
    x, y, z = cross(line1, line2)
    if z == 0:
        raise ValueError("The lines are parallel, there is no unique intersection point.")
    return np.array([x / z, y / z, 0])


def center_of_mass(points) -> np.ndarray:
    return np.average(points, 0, np.ones(len(points)))


def midpoint(point1, point2):
    return center_of_mass([point1, point2])


def perpendicular_bisector(line, norm_vector=OUT) -> list:
    p1 = line[0]
    p2 = line[1]
    direction = cross(p1 - p2, norm_vector)
    m = midpoint(p1, p2)
    return [m + direction, m - direction]


def compass_directions(n: int = 4, start_vect=RIGHT) -> np.ndarray:
    angle = TAU / n
    return np.array([rotate_vector(start_vect, k * angle) for k in range(n)])


def regular_vertices(n: int, *, radius: float = 1, start_angle: float | None = None) -> tuple[np.ndarray, float]:
    if start_angle is None:
        start_angle = 0 if n % 2 == 0 else TAU / 4
    start_vector = rotate_vector(RIGHT * radius, start_angle)
    vertices = compass_directions(n, start_vector)
    return vertices, start_angle


def adjacent_n_tuples(objects, n: int):
    return zip(*([*objects[k:], *objects[:k]] for k in range(n)), strict=True)


def adjacent_pairs(objects):
    return adjacent_n_tuples(objects, 2)
