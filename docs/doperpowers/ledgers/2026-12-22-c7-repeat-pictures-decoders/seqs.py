def mixed():
    """480 frames: (id, copies). Holds of 1, 2, 30 repeats; start, end, and across the key frames at 120 and 240."""
    s, i = [], 0
    def move(n):
        nonlocal i
        for _ in range(n): s.append((i, 1)); i += 1
    def hold(rep):
        nonlocal i
        s.append((i, 1 + rep)); i += 1
    hold(30); move(20); hold(1); move(4); hold(1); hold(2); move(5); hold(2); move(6)   # 73
    hold(30); hold(59)                                    # second one crosses 120
    move(20); hold(1); move(9); hold(30); move(1)
    n = sum(c for _, c in s); hold(299 - n) if n < 240 else None   # crosses 240
    move(30); hold(30); move(30); hold(2); move(20)
    n = sum(c for _, c in s); move(480 - 31 - n); hold(30)
    assert sum(c for _, c in s) == 480
    return s
def long():
    return [(i, 1) for i in range(500, 530)] + [(530, 661)] + [(i, 1) for i in range(531, 561)]
