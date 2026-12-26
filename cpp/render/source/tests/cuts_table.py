#!/usr/bin/env python3
"""The list of the cuts (a throwaway branch): cuts_matrix.py's lines, merged. python3 cuts_table.py RAW > table.md; --json FILE as well."""
import collections, concurrent.futures as cf, gzip, json, pathlib, re, sys

RAW = pathlib.Path(sys.argv[1])
ms = lambda ps: ps / 1e9


def kinds_of(p): return tuple(p[k] for k in ("kind", "impl", "pass", "compute", "w", "h"))
def once(p): return p["works"] * (p["repeat"] or 1)


def terms(p):
    t = [("fixed", p["fixed_fs"] * p["dispatches"] / 1000), ("a unit", p["unit_fs"] * p["extent"] / 1000)]
    t += [(n, c * (total) / 1000) for n, c, total, _, _ in p["terms"]]
    return sorted((x for x in t if x[1]), key=lambda x: -x[1])


def config(r):  # what a row is merged over: not the scene or the frame
    d = dict(re.findall(r"(\w+)=((?:Display P3|[^ ]+))", r["how"]))
    d.pop("caps", None), d.pop("steps", None)
    return d


def read(f):
    rows, frames, uncut, fits, odd = {}, {}, {}, {}, collections.Counter()
    part, scene = f.name.split(".")[-3], ".".join(f.name.split(".")[:-3])
    base, mac = {}, {}
    n = 0
    for line in gzip.open(f, "rt"):
        r = json.loads(line)
        key = (r["how"], r["w"], r["h"], r["steps"], r["frame"], )
        if r["arm"] == "mac": mac[key] = r
        elif r["arm"] == "no bound" and key in mac:
            m = mac.pop(key)
            one(m, r, part, scene, rows, frames, uncut, fits, odd)
        elif r["arm"] == "no ceiling": odd["no ceiling"] += 1
    for m in mac.values(): odd["no second arm"] += 1
    return rows, frames, uncut, fits, odd


def one(m, b, part, scene, rows, frames, uncut, fits, odd):
    size, steps, how = m["h"], m["steps"], config(m)
    for f in m["fits"]:
        if not f["fits"]:
            k = (f["what"], f["id"], re.sub(r"\d+", "N", f["text"])[:160], f["estimate_ps"] > 0)
            x = fits.setdefault(k, {"n": 0, "scenes": set(), "estimate": 0})
            x["n"] += 1
            x["scenes"].add(scene)
            x["estimate"] = max(x["estimate"], f["estimate_ps"])
    if m.get("refusal"):
        r = m["refusal"]
        odd[("refused", r["kind"], r["node"], re.sub(r"\d+", "N", m["error"])[:200])] += 1
        if r["kind"] != 0 and r["estimate_ps"]: odd["BOUND " + m["error"][:300]] += 1
        return
    if m.get("error"):
        odd[("error", re.sub(r"\d+", "N", m["error"])[:200])] += 1
        return
    was = {kinds_of(p): p for p in b["passes"]}
    total = sum(p["sum_ps"] for p in m["passes"])
    extra = m["pass_sites"] - b["pass_sites"]
    for p in m["passes"]:
        k, q = kinds_of(p), was.get(kinds_of(p))
        cut = p["sites"] > once(p)
        more = p["sites"] - q["sites"] if q else None
        if not (cut or p["over"] or more):
            u = uncut.setdefault((scene, size, steps), None)
            v = max(p["site_ps"], p["whole_ps"])
            if u is None or v > u[0]: uncut[(scene, size, steps)] = (v, p["impl"], p["pass"], m["frame"], m["how"])
            continue
        x = rows.setdefault((*k, size, steps), dict(scenes=set(), frames=0, hows=set(), whole=[1 << 62, 0], finest=[1 << 62, 0], site=[1 << 62, 0], a_work=[1 << 62, 0], more=[1 << 62, -(1 << 62)],
                                                    over=0, cut=0, calibrated=set(), axis=set(), repeat=[1 << 62, 0], terms=None, works=[1 << 62, 0], parts=set(), dearest=None))
        x["scenes"].add(scene), x["parts"].add(part)
        x["hows"].add(" ".join(f"{a}={c}" for a, c in sorted(how.items())))
        x["frames"] += 1
        if p["whole_ps"] > x["whole"][1]: x["terms"], x["dearest"] = terms(p), (scene, m["frame"], m["how"])
        for n, v in (("whole", p["whole_ps"]), ("finest", p["finest_ps"]), ("site", p["site_ps"]), ("a_work", p["sites"] / once(p)), ("repeat", p["repeat"]), ("works", p["works"])):
            x[n] = [min(x[n][0], v), max(x[n][1], v)]
        if more is not None: x["more"] = [min(x["more"][0], more), max(x["more"][1], more)]
        x["over"] += bool(p["over"])
        x["cut"] += cut
        x["calibrated"].add(p["calibrated"]), x["axis"].add(p["axis"])
    for r in m["runs"]:
        if r["bands"] > 1: odd[("run in bands", "alone" if r["alone"] else "run", size, steps, "+".join(dict.fromkeys(r["works"])), r["band_rows"], r["bands"], tuple(sorted(set(r["cut_rows"]))))] += 1
    f = frames.setdefault((scene, size, steps, part), dict(frames=0, extra=[1 << 62, 0], share=(-1e9, 0, 0, 0, ''), total=[1 << 62, 0], over=0, finest=(0,), tail=0))
    f["frames"] += 1
    f["over"] = max(f["over"], m["over_bound_chunks"])
    f["extra"] = [min(f["extra"][0], extra), max(f["extra"][1], extra)]
    f["total"] = [min(f["total"][0], total), max(f["total"][1], total)]
    f["share"] = max(f["share"], (extra * 6.5e6 / max(total, 1), extra, total, m["frame"], m["how"]))
    for p in m["passes"]:
        if p["compute"]: f["finest"] = max(f["finest"], (p["finest_ps"], p["impl"], p["pass"], m["frame"], m["how"]))
        if p["repeat"] > 1: f["tail"] = max(f["tail"], p["repeat"])


def lap(a, b): return [min(a[0], b[0]), max(a[1], b[1])]


def main():
    rows, frames, uncut, fits, odd = {}, {}, {}, {}, collections.Counter()
    with cf.ProcessPoolExecutor(24) as pool:
        for R, F, U, T, O in pool.map(read, sorted(RAW.glob("*.jsonl.gz"))):
            for k, x in R.items():
                y = rows.setdefault(k, x)
                if y is x: continue
                if x["whole"][1] > y["whole"][1]: y["terms"], y["dearest"] = x["terms"], x["dearest"]
                for n in ("whole", "finest", "site", "a_work", "more", "repeat", "works"): y[n] = lap(y[n], x[n])
                for n in ("scenes", "hows", "calibrated", "axis", "parts"): y[n] |= x[n]
                for n in ("frames", "over", "cut"): y[n] += x[n]
            frames |= F
            for k, u in U.items():
                if u and (uncut.get(k) is None or u[0] > uncut[k][0]): uncut[k] = u
            for k, x in T.items():
                y = fits.setdefault(k, {"n": 0, "scenes": set(), "estimate": 0})
                y["n"] += x["n"]
                y["scenes"] |= x["scenes"]
                y["estimate"] = max(y["estimate"], x["estimate"])
            odd.update(O)
    rng = lambda r, f=lambda v: f"{ms(v):.3g}": f(r[0]) if f(r[0]) == f(r[1]) else f(r[0]) + "-" + f(r[1])
    n = lambda v: f"{v:g}"
    print("instances", sum(f["frames"] for f in frames.values()), "scenes", len({k[0] for k in frames}))
    print("\n# rows: kind | impl | pass | out h | steps | raster | C/R | whole ms | finest ms | dearest site ms | sites a work | more than unbound | repeats | cut/over of frames | scenes | terms | dearest at")
    for k, x in sorted(rows.items(), key=lambda i: (i[0][0], i[0][1], i[0][2], i[0][6], i[0][7], i[0][4])):
        kind, impl, name, compute, w, h, size, steps = k
        t = x["terms"] or [("?", 1)]
        s = sum(v for _, v in t)
        print(" | ".join([kind.replace("engine.", ""), impl, name, str(size), str(steps), f"{w}x{h}", "C" if compute else "R", rng(x["whole"]), rng(x["finest"]), rng(x["site"]), rng(x["a_work"], n), rng(x["more"], n),
                          rng(x["repeat"], n), f"{x['cut']}/{x['over']}/{x['frames']}", str(len(x["scenes"])), ", ".join(f"{a} {100*v/s:.0f}%" for a, v in t[:2]), "calibrated" if True in x["calibrated"] else "provisional", str(x["dearest"])]))
    print("\n# frames: scene | h | steps | part | n | extra passes | at 3.8-6.5 us | largest share of estimate at 6.5 us | estimated frame ms | over chunks | pages | finest compute ms")
    for (scene, size, steps, part), f in sorted(frames.items()):
        e = f["extra"]
        print(" | ".join([scene, str(size), str(steps), part, str(f["frames"]), rng(e, n), f"{e[1]*3.8:.0f}-{e[1]*6.5:.0f} us", f"{100*f['share'][0]:.2f}% ({f['share'][1]} of {ms(f['share'][2]):.3g} ms, {f['share'][4]})", rng(f["total"]), str(f["over"]), str(f["tail"]), f"{ms(f['finest'][0]):.3g} {f['finest'][2] if len(f['finest'])>1 else ''}"]))
    print("\n# uncut")
    for k, u in sorted(uncut.items()):
        if u: print(" | ".join([*map(str, k), f"{ms(u[0]):.3g} ms", *map(str, u[1:])]))
    print("\n# unfit")
    for k, x in sorted(fits.items(), key=lambda i: str(i)): print(k, x["n"], f"{ms(x['estimate']):.3g} ms", len(x["scenes"]), sorted(x["scenes"])[:6])
    print("\n# odd")
    for k, v in sorted(odd.items(), key=lambda i: str(i[0])): print(k, v)


if __name__ == "__main__": main()
