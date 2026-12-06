"""Structural correspondence between two typeset equations (S2 provenance prototype).

Input per equation: the `s2 prov` record (items with provenance node ranges, syntax tree).
Output: a deterministic list of (source atom, target atom) pairs plus fade-outs/fade-ins,
where an atom is the set of glyphs/marks carrying one syntax node id.

Rules, in order:
 1. Identical subtrees (same whitespace-normalised LaTeX) are matched top-down, largest
    first; ties broken by source position, then target position. A matched subtree carries
    every atom inside it.
 2. Remaining atoms are grouped by key: a character's text; a synthesized mark's command
    (`\\frac`, `\\sqrt`, delimiter token). Within a key, occurrences pair in reading order.
 3. Keyed correspondences given by the author override rule 2 for that key: "many" maps all
    m source occurrences onto all n target occurrences (m > n merges contiguous runs,
    m < n splits a source into copies), e.g. x + x -> 2x, a(b + c) -> ab + ac.
Nothing iterates a set or a hash order, so results do not depend on PYTHONHASHSEED or on
the order the inputs are listed in.
"""
import json, re, subprocess, sys

WS = re.compile(r"\s+")


def norm(s):
    return WS.sub("", s)


class Eq:
    def __init__(self, rec):
        self.tex = rec["tex"]
        self.tree = rec["tree"]  # (l0, l1, kind, parent, text)
        items = rec["r"]["items"]
        # canonical item order: by provenance node, then position; independent of input order
        self.items = sorted(items, key=lambda i: (i["l0"], i["l1"], i["node"], round(i["x0"], 4), round(i["y0"], 4), i["k"]))
        atoms = {}
        for idx, it in enumerate(self.items):
            atoms.setdefault((it["l0"], it["l1"], it["node"]), []).append(idx)
        self.atoms = sorted(atoms.items())  # [((l0,l1,kind), [item idx])]
        b = self.tex.encode()
        self.atom_text = {a: b[a[0]:a[1]].decode() for a, _ in self.atoms}

    def atom_key(self, a):
        t = self.atom_text[a]
        if a[2] in ("Char",) or len(t) <= 1:
            return "c:" + t
        m = re.match(r"\\[A-Za-z]+", t)
        if m:  # synthesized mark or symbol command: keyed by the command name
            return "m:" + m.group(0) if a[2] == "ItemCmd" else "s:" + m.group(0)
        return "t:" + norm(t)

    def subtrees(self):
        """(normalised text, l0, l1) of tree nodes that contain at least two atoms."""
        out = []
        for (l0, l1, kind, parent, text) in self.tree:
            if kind.startswith("Token") or kind == "ScopeRoot":
                continue
            inside = [a for a, _ in self.atoms if l0 <= a[0] and a[1] <= l1]
            if len(inside) >= 2:
                out.append((norm(text), l0, l1))
        return sorted(set(out))


def match(src, dst, keyed=None):
    keyed = keyed or {}
    pairs = []
    used_s, used_d = set(), set()
    # 1. identical subtrees, largest first
    st, dt = src.subtrees(), dst.subtrees()
    by_text = {}
    for t, l0, l1 in dt:
        by_text.setdefault(t, []).append((l0, l1))
    cands = []
    for t, l0, l1 in st:
        for (m0, m1) in by_text.get(t, []):
            cands.append((-len(t), l0, m0, l1, m1, t))
    cands.sort()
    taken_s, taken_d = [], []
    def overlaps(iv, lst):
        return any(not (iv[1] <= a or b <= iv[0]) for a, b in lst)
    for _, l0, m0, l1, m1, t in cands:
        if overlaps((l0, l1), taken_s) or overlaps((m0, m1), taken_d):
            continue
        sa = [a for a, _ in src.atoms if l0 <= a[0] and a[1] <= l1]
        da = [a for a, _ in dst.atoms if m0 <= a[0] and a[1] <= m1]
        if len(sa) != len(da):
            continue
        taken_s.append((l0, l1)); taken_d.append((m0, m1))
        for x, y in zip(sa, da):
            pairs.append((x, y, "subtree")); used_s.add(x); used_d.add(y)
    # 2./3. leaf atoms by key
    sk, dk = {}, {}
    for a, _ in src.atoms:
        if a not in used_s:
            sk.setdefault(src.atom_key(a), []).append(a)
    for a, _ in dst.atoms:
        if a not in used_d:
            dk.setdefault(dst.atom_key(a), []).append(a)
    fades_out, fades_in = [], []
    for key in sorted(set(sk) | set(dk)):
        S, D = sk.get(key, []), dk.get(key, [])
        mode = keyed.get(key[2:]) or keyed.get(key)
        if mode == "many" and S and D:
            m, n = len(S), len(D)
            if m >= n:
                for i, a in enumerate(S):
                    pairs.append((a, D[i * n // m], "merge" if m > n else "key"))
            else:
                for j, b in enumerate(D):
                    pairs.append((S[j * m // n], b, "split"))
        else:
            for a, b in zip(S, D):
                pairs.append((a, b, "key"))
            fades_out += S[len(D):]
            fades_in += D[len(S):]
    pairs.sort()
    return {"pairs": [[list(a), list(b), how, src.atom_text[a], dst.atom_text[b]] for a, b, how in pairs],
            "fade_out": [[list(a), src.atom_text[a]] for a in sorted(fades_out)],
            "fade_in": [[list(b), dst.atom_text[b]] for b in sorted(fades_in)]}


def prov(texs, binary):
    p = subprocess.run([binary, "prov"], input="\n".join(texs) + "\n", capture_output=True, text=True, check=True)
    recs = [json.loads(l) for l in p.stdout.splitlines()]
    for r in recs:  # timings are not part of the result
        r["r"]["t_convert_us"] = r["r"]["t_compile_us"] = 0
    return recs
