"""Live box reads keep the family whose extremum they contribute to.

The node alone is insufficient: two groups may hold the same drawable and
only one may be edited. The extra identity is a compile-time distinction
only. The emitted Read has the ordinary node, channel, component and frame.
"""

from dataclasses import dataclass

from palladion import expr as X
from palladion.core.nodes import ReadTarget


@dataclass(frozen=True, eq=False, repr=False)
class FamilyBox(ReadTarget):
    root: object = None

    def _key(self):
        return (*super()._key(), id(self.root))


def in_family(read, root):
    target = read.owner
    return X.read(FamilyBox(target.node, target.channel, target.property, target.component,
                            target.captured, target.frame, root))
