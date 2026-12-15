"""Counterfactual reuse of whole pictures under a fixed payload budget. No clocks."""
from collections import OrderedDict


def hits(first, edit, entries):
    """Count only first use of each edit key. Earlier misses can evict future hits."""
    used = set(edit)
    unique = dict.fromkeys(first)
    opening = list(unique)[:entries]
    tail = list(dict.fromkeys(reversed(first)))[:entries]
    cache = OrderedDict.fromkeys(reversed(tail))
    seen = set()
    fetched = 0
    for k in edit:
        fetched += k in cache and k not in seen
        seen.add(k)
        cache[k] = None
        cache.move_to_end(k)
        if len(cache) > entries:
            cache.popitem(last=False)
    return dict(entries=entries, lru=fetched, keep_recent=len(used.intersection(tail)),
                keep_first=len(used.intersection(opening)), oracle=min(entries, len(used.intersection(unique))))


def study(first, edit):
    """All positions use the same hypothetical format, transform and extent within each replay."""
    shared = len(set(first) & set(edit))
    # LRU's stack property: adding capacity cannot remove a hit. A new
    # prefix of the edit may need slots beyond the whole original.
    lo, hi = 0, len(set(first) | set(edit))
    while lo < hi:
        mid = (lo + hi)//2
        if hits(first, edit, mid)["lru"] == shared:
            hi = mid
        else:
            lo = mid+1
    payloads = []
    for w, h in [(1280, 720), (1920, 1080), (3840, 2160)]:
        for fmt, size in [("rgba32f", w*h*16), ("srgb8a", w*h*4), ("nv12-video-only", w*h*3//2)]:
            budgets = [dict(bytes=b, **hits(first, edit, b//size)) for b in (2**28, 2**30, 2**32, 2**33)]
            payloads.append(dict(format=fmt, extent=[w, h], picture_bytes=size, all_shared_bytes=shared*size,
                                 lru_for_all_bytes=lo*size, budgets=budgets))
    return dict(provenance="frame-key simulation; tight payloads, not allocations, hits on hardware or time",
                shared=shared, lru_for_all=lo, payloads=payloads,
                boundaries=[hits(first, edit, n) for n in sorted({shared, max(0, lo-1), lo})])
