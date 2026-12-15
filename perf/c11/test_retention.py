"""Whole-picture storage sensitivity, not timing or cache behavior of a renderer."""
def test_scan_pollution_and_holds():
    from perf.c11 import retention
    for n, want in [(0, (0, 0, 0, 0)), (3, (0, 2, 3, 3)), (4, (3, 3, 3, 3))]:
        r = retention.hits("aabbcd", "aabbbce", n)
        assert (r["lru"], r["keep_recent"], r["keep_first"], r["oracle"]) == want


def test_new_keys_before_a_shared_suffix_can_evict_even_a_complete_original():
    from perf.c11 import retention
    report = retention.study("abcd", "xyzd")
    assert report["shared"] == 1 and report["lru_for_all"] == 4
    assert retention.study("abcd", "wxyz")["lru_for_all"] == 0
    assert retention.study("aaaa", "xyza")["lru_for_all"] == 4
    assert retention.hits("aabbac", "aaabac", 1)["lru"] == 0
    assert retention.hits("aabbac", "aaabac", 1)["keep_recent"] == 1


def test_lookahead_cannot_consult_an_unannounced_next_job():
    from perf.c11.retention import lookahead
    # At b the next use is two requests away, and it cannot be
    # recovered by the time c is seen if it wasn't retained then.
    assert lookahead("abc", "bbb", 1, window=None, announced=False, bypass=True) == 0
    assert lookahead("abc", "bbb", 1, window=1, announced=True, bypass=True) == 0
    assert lookahead("abc", "bbb", 1, window=2, announced=True, bypass=True) == 1
    assert lookahead("abc", "bbb", 1, window=None, announced=True, bypass=True) == 1
    # With no visible reuse during the first job the tie policy alone
    # determines whether a or c survives.
    for bypass in (False, True):
        assert lookahead("abc", "ccc", 1, window=None, announced=False, bypass=bypass) == int(not bypass)
        assert lookahead("abc", "aaa", 1, window=None, announced=False, bypass=bypass) == int(bypass)


def test_lookahead_does_not_evade_capacity_or_count_repeats():
    from perf.c11.retention import lookahead
    assert lookahead("aab", "caa", 0, window=64, announced=True, bypass=True) == 0
    # Repeating an edit key can displace a future *first* hit: the
    # policy minimizes misses in general, not just first-use misses.
    assert lookahead("abc", "xxyabc", 2, window=None, announced=True, bypass=True) == 1
    assert lookahead("abc", "xxyabc", 2, window=None, announced=True, bypass=True, free_holds=True) == 2
    # A hold still occupies *time*, and a new job cannot borrow its predecessor's last frame for free.
    assert lookahead("abc", "ccc", 1, window=None, announced=False, bypass=False, free_holds=True) == 1
    assert lookahead("abbbc", "bbb", 1, window=2, announced=True, bypass=True, free_holds=True) == 0


def test_bottom_k_freezes_distinct_prior_hashes_across_order_and_edit_scans():
    from perf.c11.retention import hits
    for original in ("abccde", "edcbba"):
        r = hits(original, "xyyabz", 2)
        assert r["bottom_k"] == 2 and r["expected_random"] == .8
        assert hits(original, "xyyabz", 17)["expected_random"] == 2
        assert hits(original, "xyeee", 2)["bottom_k"] == 0


def test_video_floor_never_rounds_up_to_an_extra_frame():
    from perf.c11 import retention
    r = retention.study("abc", "abd")
    sizes = {p["format"]:p for p in r["payloads"] if p["extent"] == [1920, 1080]}
    assert sizes["rgba32f"]["all_shared_bytes"] == 2*1920*1080*16
    assert sizes["srgb8a"]["all_shared_bytes"] == 2*1920*1080*4
    nv = sizes["nv12-video-only"]
    assert nv["all_shared_bytes"] == 6220800
    assert next(c for c in nv["budgets"] if c["bytes"] == 2**30)["entries"] == 345
