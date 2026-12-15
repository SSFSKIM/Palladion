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


def test_video_floor_never_rounds_up_to_an_extra_frame():
    from perf.c11 import retention
    r = retention.study("abc", "abd")
    sizes = {p["format"]:p for p in r["payloads"] if p["extent"] == [1920, 1080]}
    assert sizes["rgba32f"]["all_shared_bytes"] == 2*1920*1080*16
    assert sizes["srgb8a"]["all_shared_bytes"] == 2*1920*1080*4
    nv = sizes["nv12-video-only"]
    assert nv["all_shared_bytes"] == 6220800
    assert next(c for c in nv["budgets"] if c["bytes"] == 2**30)["entries"] == 345
