"""Cause C's toys: a ReplacementTransform's clean-up (`Scene.replace`) with no play of a group
new to the scene (A) and no `self.add` between plays (B) before it. Shared by both sides:
each case is (name, leaves, groups, scene adds, steps); a step is ("FadeIn", x) or ("RT", src, dst)."""
CASES = [
    ("C1 target on top, source listed", ["a", "o", "b"], [], ["a", "o"], [("FadeIn", "b"), ("RT", "a", "b")]),
    ("C2 target new, source in a listed group", ["p", "r", "q", "t"], [("g", ["p", "r"])], ["g", "q"], [("RT", "p", "t")]),
    ("C3 target on top, source in a listed group", ["p", "r", "q", "t"], [("g", ["p", "r"])], ["g", "q"], [("FadeIn", "t"), ("RT", "p", "t")]),
    ("C4 target in a later listed group", ["p", "q", "t", "r"], [("h", ["p", "q"]), ("j", ["t", "r"])], ["h", "j"], [("RT", "p", "t")]),
    ("C5 target in an earlier listed group", ["t", "r", "p", "q"], [("j", ["t", "r"]), ("h", ["p", "q"])], ["j", "h"], [("RT", "p", "t")]),
    ("C6 target listed after the source", ["a", "b", "o"], [], ["a", "b", "o"], [("RT", "a", "b")]),
    ("C7 target listed before the source", ["b", "a", "o"], [], ["b", "a", "o"], [("RT", "a", "b")]),
    ("C8 target a member of the source's group", ["p", "t", "r"], [("g", ["p", "t", "r"])], ["g"], [("RT", "p", "t")]),
]
