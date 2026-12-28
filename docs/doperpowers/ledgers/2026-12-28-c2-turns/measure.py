"""How people turn who stand: of each turn on the spot in the recordings, when each part goes and how far it is ahead of the next: `python3 measure.py <folder of .bvh> <out.json>`."""
import sys, os, glob, math, json
import numpy as np
from concurrent.futures import ProcessPoolExecutor

def bvh(path):
    lines = open(path).read().split("\n"); names, parents, offs, chans, stack = [], [], [], [], []
    i = 0
    while not lines[i].startswith("MOTION"):
        w = lines[i].split()
        if w and w[0] in ("ROOT", "JOINT"): names.append(w[1]); parents.append(stack[-1] if stack else -1); offs.append(None); chans.append([]); last = len(names) - 1
        elif w and w[0] == "End": names.append(names[-1] + " end"); parents.append(stack[-1]); offs.append(None); chans.append([]); last = len(names) - 1
        elif w and w[0] == "{": stack.append(last)
        elif w and w[0] == "}": stack.pop()
        elif w and w[0] == "OFFSET": offs[stack[-1]] = [float(x) for x in w[1:]]
        elif w and w[0] == "CHANNELS": chans[stack[-1]] = w[2:]
        i += 1
    n, dt = int(lines[i + 1].split()[1]), float(lines[i + 2].split()[2])
    data = np.array([l.split() for l in lines[i + 3:i + 3 + n] if l.strip()], float)
    return names, parents, np.array(offs), chans, data, dt

def rot(axis, a):
    c, s = np.cos(np.radians(a)), np.sin(np.radians(a)); R = np.tile(np.eye(3), (len(a), 1, 1)); i, j = {"X": (1, 2), "Y": (2, 0), "Z": (0, 1)}[axis]
    R[:, i, i] = c; R[:, j, j] = c; R[:, i, j] = -s; R[:, j, i] = s
    return R

def fk(path):
    names, parents, offs, chans, data, dt = bvh(path); step = max(1, round(1 / 60 / dt)); data = data[1::step]; dt *= step  # its first row is a T
    P, R, k = {}, {}, 0
    for j, name in enumerate(names):
        p = parents[j]; pos = np.tile(offs[j], (len(data), 1)); M = np.tile(np.eye(3), (len(data), 1, 1))
        for c in chans[j]:
            v = data[:, k]; k += 1
            if c.endswith("position"): pos[:, "XYZ".index(c[0])] += v
            else: M = M @ rot(c[0], v)
        if p < 0: P[name], R[name] = pos, M
        else: q = names[p]; P[name] = P[q] + np.einsum("nij,nj->ni", R[q], pos); R[name] = R[q] @ M
    return P, R, dt

yaw = lambda v: np.unwrap(np.arctan2(v[:, 0], v[:, 2]))  # up is y, and at rest it looks to z
def smooth(x, k):
    w = np.hanning(2 * k + 3)[1:-1]; w /= w.sum(); return np.convolve(np.pad(x, k, "edge"), w, "valid")

def turns(path):
    try: P, R, dt = fk(path)
    except Exception as e: return []
    n = len(P["Hips"]);
    if n < 60: return []
    L = float(np.median(np.linalg.norm(P["LeftUpLeg"] - P["LeftLeg"], axis=1) + np.linalg.norm(P["LeftLeg"] - P["LeftFoot"], axis=1)))
    line = lambda a, b: yaw(np.stack([-(P[a] - P[b])[:, 2], 0 * P[a][:, 0], (P[a] - P[b])[:, 0]], 1))  # the way that a line from right to left faces
    z = np.array([0, 0, 1.0]); Y = {"head": yaw(R["Head"] @ z), "chest": line("LeftArm", "RightArm"), "hips": line("LeftUpLeg", "RightUpLeg"),
        "left": yaw(P["LeftToeBase"] - P["LeftFoot"]), "right": yaw(P["RightToeBase"] - P["RightFoot"])}
    k = 4; Y = {a: smooth(v, k) for a, v in Y.items()}
    hip = P["Hips"] / L; ankle = {s: P[f"{a}Foot"] / L for s, a in (("left", "Left"), ("right", "Right"))}; toe = {s: P[f"{a}ToeBase"] / L for s, a in (("left", "Left"), ("right", "Right"))}
    speed = np.gradient(smooth(Y["hips"], 6), dt); go = np.abs(speed) > math.radians(20)
    out, i = [], 0
    while i < n:
        if not go[i]: i += 1; continue
        s = np.sign(speed[i]); j = i; quiet = 0
        while j < n - 1 and quiet < 12:  # goes on through a short pause
            j += 1; quiet = 0 if speed[j] * s > math.radians(20) else quiet + 1
            if speed[j] * s < -math.radians(12): break
        a, b = max(i - 30, 0), min(j + 18, n - 1)
        th = Y["hips"][min(j + 6, n - 1)] - Y["hips"][max(i - 6, 0)]
        went = np.linalg.norm((hip[b] - hip[a])[[0, 2]]); before = np.linalg.norm((hip[i] - hip[max(i - 30, 0)])[[0, 2]]); after = np.linalg.norm((hip[min(j + 30, n - 1)] - hip[j])[[0, 2]])
        if abs(th) > math.radians(12) and a > 0 and b < n - 1 and went < .55 and before < .16 and after < .16:
            row = dict(file=os.path.basename(path)[:-4], at=round(i * dt, 2), angle=math.degrees(abs(th)), went=went); t0 = max(i - 45, 0); t1 = min(j + 40, n - 1)
            sgn = np.sign(th); first, second = ("left", "right") if sgn > 0 else ("right", "left")
            for part in ("head", "chest", "hips", "left", "right"):
                v = sgn * Y[part][t0:t1]; lo, hi = np.median(v[:8]), np.median(v[-8:]); d = hi - lo
                name = {first: "first", second: "second"}.get(part, part); row[name + " by"] = math.degrees(d)
                if d > math.radians(8):
                    w = np.maximum.accumulate((v - lo) / d); row[name] = [round((t0 + int(np.argmax(w > q))) * dt - i * dt, 3) for q in (.1, .5, .9)]
            m = lambda x: math.degrees(np.max(x)); seg = slice(t0, t1); feet = (Y["left"] + Y["right"]) / 2
            of = lambda p: sgn * (Y[p][seg] - np.median(Y[p][t0:t0 + 8]))
            row["head ahead"], row["chest ahead"], row["hips ahead"] = m(of("head") - of("chest")), m(of("chest") - of("hips")), m(of("hips") - (of("left") + of("right")) / 2)
            row["dip"] = float(np.median(hip[t0:t0 + 8, 1]) - hip[seg, 1].min()); row["head dip"] = float((np.median(P["Head"][t0:t0 + 8, 1]) - P["Head"][seg, 1].min()) / L)
            steps = []
            for f in ("left", "right"):
                move = smooth(np.linalg.norm(np.gradient(toe[f], dt, axis=0), axis=1), 2) > .55; u = t0
                while u < t1:
                    if not move[u]: u += 1; continue
                    e = u
                    while e < t1 and move[e]: e += 1
                    if (e - u) * dt > .1: steps.append((round((u - i) * dt, 3), round((e - i) * dt, 3), {first: "first", second: "second"}[f], round(math.degrees(sgn * (Y[f][min(e + 2, n - 1)] - Y[f][max(u - 2, 0)])), 1),
                                                         round(float(np.linalg.norm((ankle[f][e] - ankle[f][u])[[0, 2]])), 3), round(float(ankle[f][u:e, 1].max() - min(ankle[f][u, 1], ankle[f][e, 1])), 3)))
                    u = e
            row["steps"] = sorted(steps); out.append(row)
        i = j + 1
    return out

if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "*.bvh")))
    with ProcessPoolExecutor(4) as pool: rows = [r for rs in pool.map(turns, files, chunksize=4) for r in rs]
    json.dump(rows, open(sys.argv[2], "w")); print(len(files), "files", len(rows), "turns")
