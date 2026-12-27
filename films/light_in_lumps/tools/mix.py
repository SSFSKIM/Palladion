"""tools/py tools/mix.py : the level of every noise of the film, against the voice where both sound.

Run it after the storyboards of the scenes (../run film.py --scene X --storyboard --every 3), which say when each sound and each word comes.
It writes sound/mix/<name>.wav, one file for each use: low while someone speaks, forward between the words. The scripts play those at gain 0.
Loudness is that of 400 ms, in LUFS. The voice stands near -20. FREE: the loudest place where nobody speaks; UNDER: the most there may be under words.
"""
import glob, json, os, random, re, sys, wave
import numpy as np
from scipy import signal as S
from scipy.ndimage import maximum_filter1d
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
R, FLICKS = 48000, 705600000
BLOBS = os.path.expanduser("~/.local/share/palladion/blobs/sha256/")
SCENES = dict(smithy="s1", daughter="s1", pail="s1", hump="s2", old="s3", steps="s4", seasons="s4", hertz="s5", zinc="s6", night_="s8")
UNDER = -37.
#          name            raw                free
TABLE = [("smithy_anvil1", "anvil1", -24), ("smithy_anvil2", "anvil2", -21), ("smithy_anvil3", "anvil3", -18), ("smithy_fire", "fire", -30), ("smithy_swallows", "swallows", -33),
         ("smithy_rag", "rag", -30), ("daughter_swallows", "swallows", -27), ("pail_fire", "fire", -30), ("pail_feet", "feet", -23), ("pail_splash", "splash", -17), ("pail_breath", "breath", -24),
         ("pail_title", "title", -21), ("hump_pure", "pure", -26), ("hump_hotter", "hotter", -24), ("old_climb", "climb", -22), ("old_roar", "roar", -22), ("steps_bend", "bend", -23),
         ("steps_meet", "meet", -18), ("steps_rain", "rain", -28), ("steps_embers", "embers", -28), ("seasons_seasons", "seasons", -22),
         ("hertz_cracks1", "cracks7", -22), ("hertz_cracks2", "cracks4", -22), ("hertz_cracks3", "cracks5", -22), ("hertz_cracks4", "cracks7", -22), ("hertz_cracks5", "cracks4", -22), ("hertz_cracks6", "cracks2", -22),
         ("hertz_cracks7", "cracks12", -23), ("hertz_ticks1", "ticks", -27), ("hertz_ticks2", "ticks", -26), ("hertz_ticks3", "ticks", -26), ("hertz_pen", "pen", -30),
         ("zinc_first", "", -19), ("zinc_crowd", "", -21), ("zinc_faster", "", -19), *((f"zinc_tap{k}", "tap", -20) for k in range(1, 7)), ("zinc_red1", "redhum", -22), ("zinc_red2", "redhum", -19),
         ("zinc_absorb", "absorb", -20), ("zinc_pump", "pump", -30), ("zinc_slide", "slide", -26), ("zinc_shave", "shave", -25), ("zinc_anvil", "anvil_far", -20), ("zinc_same", "same", -24), ("zinc_h", "title", -21), ("steps_rest", "title", -23),
         ("night_embers", "embers", -28), ("night_crickets", "crickets", -29), ("night_last", "last", -21), ("night_hiss", "hiss", -17),
         *((f"{k}_air", "air", -40) for k in ("hump", "old", "steps", "hertz", "zinc", "night"))]                # the drawn scenes are never quite silent


def read(path):
    with wave.open(path) as w:
        r, c = w.getframerate(), w.getnchannels()
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, c) / 32768.
    if r != R: x = S.resample_poly(x, R // 1000, r // 1000)
    return np.repeat(x, 2, 1) if c == 1 else x


HP = np.array([[1.53512485958697, -2.69169618940638, 1.19839281085285, 1, -1.69065929318241, .73248077421585], [1, -2, 1, 1, -1.99004745483398, .99007225036621]])


def loud(x, step=480):
    """Loudness of the 400 ms round each 10 ms."""
    c = np.cumsum(np.pad((S.sosfilt(HP, x, axis=0) ** 2).sum(1), (9601, 9600))); p = np.maximum(c[19200:] - c[:-19200], 0)[:len(x)] / 19200
    return -.691 + 10 * np.log10(p[::step] + 1e-9)


def raw(name, file, long=5.):
    if file == "air":                                             # a quiet room, and the film's low D in it
        r, s = np.random.default_rng(len(name)), np.arange(int(long * R)) / R; k = np.fft.rfftfreq(len(s), 1 / R)
        side = [np.fft.irfft((r.standard_normal(len(k)) + 1j * r.standard_normal(len(k))) / np.maximum(k, 40) ** .9 * (k > 25) / (1 + (k / 900) ** 4), len(s)) for _ in (0, 1)]
        low = [sum(a * np.sin(2 * np.pi * f * s + p) * (1 + .3 * np.sin(2 * np.pi * w * s + p + e)) for f, a, w, p in ((73.42, 1, .11, 0), (110.13, .6, .07, 1), (146.83, .3, .05, 2))) for e in (0, 1.2)]
        x = np.stack([a / a.std() + .8 * b / b.std() for a, b in zip(side, low)], 1); n = R // 4; x[:n] *= np.linspace(0, 1, n)[:, None]; return x * .05
    if file and ("cracks" in file or file == "ticks"):             # a crack's first millisecond would go over full scale in the finished file
        x = read(f"sound/{file}.wav"); top = .3 * np.abs(x).max(); return top * np.tanh(x / top)
    if file: return read(f"sound/{file}.wav")
    src = open("s6.py").read(); space = dict(random=random, np=np)
    exec(src[src.index("RED, UV"):src.index("def zinc")], space)
    tick = read("sound/tick.wav")

    def lay(hits):
        x = np.zeros((int((max(t for t, *_ in hits) + 2) * R), 2))
        for t, level, tone in hits:
            q = S.resample(tick, int(len(tick) / tone)) if tone != 1 else tick
            i = int(t * R); x[i:i + len(q)] += level * q[:len(x) - i]
        return x
    if name == "zinc_first":
        first = eval(re.search(r"first = (\[.*?\])\n", src, re.S).group(1)); return lay([(e[1], 1., 1.) for e in first])
    if name == "zinc_faster": return lay([(0, .8, 1.1225), (.65, .9, 1.1892), (1.3, 1., 1.2247)])          # the taller the bar, the higher the tone
    table, n, ticks, _ = space["many"]()                          # who starts deeper leaves slower: a lower tone, and none higher than the first
    deep = [table[1, k, 0] / 255 for k in range(n) if table[1, k, 1] == 0]
    r = np.random.default_rng(5)
    return lay([(t, r.uniform(.5, 1), .62 + .38 * (.58 - d) / .58) for t, d in zip(ticks, deep)])


def times(scene):
    """When each sound begins, and each narration, from the scene's storyboard."""
    text = open(f"out/film.{scene}.storyboard.md").read()
    rows = [[c.strip() for c in l.split("|")[1:-1]] for l in text.split("## Actions")[1].split("\n") if re.match(r"\| \d", l)]
    sounds = {}
    for r in rows:
        if r[3] == "sound":
            n = r[5].split(".wav")[0]; b = re.search(r"begins ([\d.]+) s before", r[5])
            sounds[n] = int(r[0]) / 60 - (float(b.group(1)) if b else 0)
    order = re.findall(r'narrate\("(\w+)"', open(SCENES[scene] + ".py").read())
    locks = {os.path.basename(f)[:-5]: json.load(open(f)) for f in glob.glob(f"film.{scene}.lock/assets/*.json")}
    order = [n for n in order if n in locks]
    # what was said in which three seconds
    said = [(float(m) * 60 + float(s), float(d), w.split()) for m, s, d, w in re.findall(r"^\| \d+ \| \d+ \| (\d+):([\d.]+) \| ([\d.]+) s \| ([^|]*) \|", text, re.M)]
    stream = [(t - d, t, w) for t, d, ws in said for w in ws]
    starts, k, clean = {}, 0, lambda w: re.sub(r"\W", "", w).lower()
    for n in order:
        W = [(clean(w["w"]), w["t0"] / FLICKS, w["t1"] / FLICKS) for w in locks[n]["speech"]["words"]]
        lo, hi = -1e9, 1e9
        for (a, b, w), (v, t0, _) in zip(stream[k:], W):
            assert clean(w) == v, (scene, n, w, v)
            lo, hi = max(lo, a - t0 - .06), min(hi, b - t0 + .06)
        k += len(W)
        votes = []
        for r in rows:
            q = re.search(r'"([^"]+)"', r[6])
            if q: votes += [(int(r[0]) / 60 - t0, 3) for v, t0, _ in W if v == clean(q.group(1))]
            q = re.match(r"([\d.]+) s after the start of the narration|(the start of the narration)", r[7])
            if q: votes.append((int(r[0]) / 60 - float(q.group(1) or 0), 1))
        votes = [(v, w) for v, w in votes if lo <= v <= hi]
        starts[n] = max(votes, key=lambda v: sum(w for u, w in votes if abs(u - v[0]) < .06))[0] if votes else (lo + hi) / 2
        starts[n] = (max(starts[n], 0.), bool(votes), hi - lo)
    return sounds, starts, locks, int(re.search(r"(\d+) frames", text).group(1)) / 60


def words_of(starts, locks, long):
    """1 at each 10 ms where someone speaks; gaps shorter than 0.8 s count as speech."""
    on = np.zeros(int(long * 100) + 400)
    spans = sorted((s + w["t0"] / FLICKS, s + w["t1"] / FLICKS) for n, (s, *_) in starts.items() for w in locks[n]["speech"]["words"])
    end = -9
    for a, b in spans:
        if a - end < .8: a = end
        on[int(max(a, 0) * 100):int(b * 100) + 5] = 1; end = b
    return on


if __name__ == "__main__":
    os.makedirs("sound/mix", exist_ok=True)
    table = {n: (f, free) for n, f, free in TABLE}
    if "raw" in sys.argv:                                         # first files, so that the storyboards can be drawn
        for n, (f, _) in table.items():
            x = raw(n, f); w = wave.open(f"sound/mix/{n}.wav", "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(R)
            w.writeframes((np.clip(x * .3, -1, 1) * 32767).astype("<i2").tobytes()); w.close()
        sys.exit()
    for scene in SCENES:
        sounds, starts, locks, long = times(scene)
        print(f"== {scene} {long:.1f} s:", "  ".join(f"{n} {s:.2f}{'' if v else '?'}" for n, (s, v, _) in starts.items()))
        on = words_of(starts, locks, long)
        voice = np.zeros((int((long + 4) * R), 2))
        for n, (s, *_) in starts.items():
            h = locks[n]["blob"][7:]; q = read(BLOBS + h[:2] + "/" + h); i = int(s * R); voice[i:i + len(q)] += q[:len(voice) - i]
        parts = []
        for n, at in sorted(sounds.items(), key=lambda x: x[1]):
            f, free = table[n]; free -= 2.5 * ('anvil' not in n); x = raw(n, f, long)[:max(int((long - at) * R), 1)]
            e = min(len(x), int(.6 * R)); x[-e:] *= np.linspace(1, 0, e)[:, None]      # nothing sounds over the end of its scene
            if "cracks" in n:                                     # until the spark is struck anew, in another picture
                later = [t for m, t in sounds.items() if "cracks" in m and t > at + .01]
                if later: x = x[:int((min(later) - at) * R)]; x[-960:] *= np.linspace(1, 0, 960)[:, None]
            m = loud(x); parts.append((n, at, x, m, free, on[np.clip(int(at * 100) + np.arange(len(m)), 0, len(on) - 1)] > 0))
        v = maximum_filter1d(loud(voice), 100); k = min(len(v), len(on)); v, on = v[:k], on[:k]; talk = on > 0
        for under in np.arange(UNDER, -60, -.5):                  # several noises at once lie lower, each of them
            z = np.zeros_like(voice); files = {}
            for n, at, x, m, free, words in parts:
                top = free - m.max(); g = np.where(words, np.minimum(top, under - m - 9 * n.endswith('air')), top)
                i = np.arange(len(g))                             # down just before a word (100 dB a second), slowly up after it (20)
                g = np.minimum.accumulate((g + i)[::-1])[::-1] - i; g = np.minimum.accumulate(g - .2 * i) + .2 * i
                y = x * 10 ** (np.interp(np.arange(len(x)) / 480, np.arange(len(m)), g) / 20)[:, None]; files[n] = y
                i = int(max(at, 0) * R); q = y[max(int(-at * R), 0):][:max(len(z) - i, 0)]; z[i:i + len(q)] += q
            l = loud(z)[:k]; gap = v - l
            if not talk.any() or np.percentile(gap[talk], 2) >= 16.5: break
        for n, y in files.items():
            w = wave.open(f"sound/mix/{n}.wav", "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(R); w.writeframes((np.clip(y, -1, 1) * 32767).astype("<i2").tobytes()); w.close()
        print(f"   each at most {under:.1f} under words; voice {np.median(v[talk]):.1f}; all noises together lie {np.percentile(gap[talk], 2):.1f} dB lower at the nearest, {np.median(gap[talk]):.1f} in the middle;"
              f" where nobody speaks: {np.percentile(l[~talk], 50):.1f} in the middle, {l[~talk].max():.1f} the loudest")
