"""Same-grid pairs of [tight NV12 source, tight NV12 decode] SHA-256s."""
import re

from . import evidence, native_panel


def validate(series):
    evidence.require(all(isinstance(pair, list) and len(pair) == 2
                         and all(isinstance(k, str) and re.fullmatch(evidence.SHA, k) for k in pair)
                         for pair in series), "invalid picture identities")


def changes(before, after):
    """Same position and whole-film set comparisons answer different questions."""
    evidence.require(len(before) == len(after) > 0, "need two complete, aligned films")
    for series in (before, after):
        validate(series)
    a, b = zip(*before, strict=True)
    c, d = zip(*after, strict=True)
    source = [x != y for x, y in zip(a, c)]
    decoded = [x != y for x, y in zip(b, d)]
    return dict(positions=len(source), source_changed=native_panel._ranges(source),
                decoded_changed=native_panel._ranges(decoded),
                same_source_different_decode=native_panel._ranges(not s and t for s, t in zip(source, decoded)),
                new_sources=len(set(c)-set(a)), new_decodes=len(set(d)-set(b)))
