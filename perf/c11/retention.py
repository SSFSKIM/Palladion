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
    shared = len(used.intersection(unique))
    # Frame keys already are fixed-width, content-derived hashes. Retain
    # the smallest k distinct values independent of order, not k positions.
    bottom = sorted(unique)[:entries]
    return dict(entries=entries, lru=fetched, keep_recent=len(used.intersection(tail)),
                keep_first=len(used.intersection(opening)), oracle=min(entries, shared),
                bottom_k=len(used.intersection(bottom)),
                expected_random=shared*len(bottom)/len(unique) if unique else 0)


def lookahead(first, edit, entries, *, window, announced, bypass, free_holds=False):
    """Farthest next use with a sliding position window and optional bypass on ties.

    The retained set includes the current request as an eviction candidate.
    The next-use table is an offline shortcut; selection can only see distances
    inside the active window. Never load a picture that has already been lost.
    """
    keys = [*first, *edit]
    end = len(keys)
    absent = end + 1
    upcoming, after = {}, [absent]*end
    requests = [i for i in range(end) if not free_holds or i in (0, len(first)) or keys[i] != keys[i-1]]
    for i in reversed(requests):
        after[i] = upcoming.get(keys[i], absent)
        upcoming[keys[i]] = i
    fetched, seen = 0, set()
    cache = OrderedDict()
    for i in requests:
        k = keys[i]
        if i >= len(first):
            fetched += k in cache and k not in seen
            seen.add(k)
        cache[k] = after[i]
        cache.move_to_end(k)
        if len(cache) <= entries:
            continue
        stop = len(first) if i < len(first) and not announced else end
        if window is not None:
            stop = min(stop, i+1+window)
        # Beyond the horizon all entries tie. Either bypass a new
        # absentee or evict the least recent of the tied entries.
        if bypass and after[i] >= stop:
            del cache[k]
            continue
        victim = None
        farthest = -1
        for candidate, use in cache.items():
            if use > farthest:
                victim, farthest = candidate, use
                if use >= stop:
                    break
        del cache[victim]
    return fetched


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
    forecasts = {}

    def policies(entries):
        if entries not in forecasts:
            forecasts[entries] = []
            for window in (64, 512, None):
                for announced in (False, True):
                    for bypass in (False, True):
                        opts = dict(window=window, announced=announced, bypass=bypass)
                        forecasts[entries].append(dict(opts, hits=lookahead(first, edit, entries, **opts),
                            free_holds_hits=lookahead(first, edit, entries, **opts, free_holds=True)))
        return forecasts[entries]

    payloads = []
    for w, h in [(1280, 720), (1920, 1080), (3840, 2160)]:
        for fmt, size in [("rgba32f", w*h*16), ("srgb8a", w*h*4), ("nv12-video-only", w*h*3//2)]:
            budgets = [dict(bytes=b, lookahead=policies(b//size), **hits(first, edit, b//size))
                       for b in (2**28, 2**30, 2**32, 2**33)]
            payloads.append(dict(format=fmt, extent=[w, h], picture_bytes=size, all_shared_bytes=shared*size,
                                 lru_for_all_bytes=lo*size, budgets=budgets))
    return dict(provenance="frame-key simulation; tight payloads, not allocations, hits on hardware or time",
                shared=shared, lru_for_all=lo, payloads=payloads,
                boundaries=[hits(first, edit, n) for n in sorted({shared, max(0, lo-1), lo})])
