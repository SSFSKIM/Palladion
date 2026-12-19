"""The making order: one count orders plain reads, `.animate` chains, base edits and timeline
items by when the script made them (`plain_reads`, `edits`, `timeline.animation.Item`).

A leaf: it imports nothing from `palladion`, so the package's init (`edits`) takes the count
without waiting on `plain_reads`, which another thread may be importing at the same time."""

import itertools

SEQ = itertools.count()
