"""tools/py tools/mix.py [film.wav] : the sound beside the voice: real noises (sound/real), and the score, both set against the voice.

Run it after the storyboards of the scenes (../run film.py --scene X --storyboard --every 3), which say when each sound and each word comes.
It writes sound/mix/<name>.wav, one file for each use: low while someone speaks, forward between the words. The scripts play those at gain 0.
With a name it also writes the whole film's sound there, the voice with it, for listening. Loudness is that of 400 ms, in LUFS; the voice stands near -17.5.
"""
import glob, json, os, re, sys, wave
import numpy as np
from scipy import signal as S
from scipy.ndimage import maximum_filter1d, median_filter
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
R, FLICKS = 48000, 705600000
BLOBS = os.environ.get("BLOBS", os.path.expanduser("~/.local/share/palladion/blobs/sha256/"))
SCENES = dict(smithy="s1", daughter="s1", pail="s1", hump="s2", old="s3", steps="s4", seasons="s4", hertz="s5", zinc="s6", night_="s8")
# The score: file, from and to in the file, where that begins in the film (scene, seconds, or the start of a narration), the loudest place with no words, fades in and out
SCORE = [("m1_iron", 0., 52.0, ("pail", "title", "end", -.35), -23.5, .05, 5.),      # the cello with the title; its strings swell when the Sun is reached
         ("m2_old", 0., 35.2, ("steps", None, None, -35.2), -21.5, .05, .02),  # its strings come in as the glow climbs, and are full when the light floods the smithy; they stop with the white
         ("m3_planck", 0., 84.8, ("steps", "one", "exactly", .4 - 59.0), -23.5, .05, 2.),   # its answer begins where the curve lies on the measured one
         ("m4b_hertz", 0., 43.8, ("hertz", None, None, .1), -23.5, .05, 1.),
         ("m8_zinc", 0., 21.5, ("zinc", None, None, 1.8), -25., .05, 1.),
         ("m7_pit", 0., 44.5, ("zinc", "place", "end", -41.3), -24.5, .05, 1.),
         ("m5b_millikan", 0., 47.0, ("zinc", "number", "start", .1 - 26.5), -22., .05, 1.),   # the cello sings with "The same number"
         ("m6_night", 0., 33.9, ("night_", "lump", "end", -.1 - 15.), -21.5, .05, 2.6)]    # its second phrase follows the last word
UNDER = 7.                                                       # the score goes down by so much under words
#         free   under words (LUFS, the loudest 400 ms)
LEVEL = dict(smithy_anvil1=(-24, -40), smithy_anvil2=(-22, -40), smithy_anvil3=(-20, -40), smithy_swallows=(-36, -40), daughter_swallows=(-31, -36), pail_splash=(-27, -36), old_roar=(-21.5, -26),
             hertz_cracks=(-31, -36), hertz_cracks2=(-34, -38), hertz_cracks5=(-33, -37), hertz_cracks6=(-34, -38), hertz_pane=(-22, -24), hertz_pen=(-31.5, -33.5), zinc_tap=(-32, -35), zinc_shave=(-39, -41), night_hiss=(-25.5, -34))
# what lies under a whole scene: it stands still, and gives way by three decibels only, slowly
BEDS = dict(smithy_fire=-37, pail_fire=-37, daughter_field=-43, steps_rain=-37, seasons_clock=-39, zinc_pump=-41, night_embers=-43, night_crickets=-39, air=-45, pail_field=-48)


def read(path):
    with wave.open(path) as w:
        r, c = w.getframerate(), w.getnchannels()
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, c) / 32768.
    if r != R: x = S.resample_poly(x, R // 1000, r // 1000)
    return np.repeat(x, 2, 1) if c == 1 else x


def write(path, x):
    w = wave.open(path, "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(R)
    w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes()); w.close()


HP = np.array([[1.53512485958697, -2.69169618940638, 1.19839281085285, 1, -1.69065929318241, .73248077421585], [1, -2, 1, 1, -1.99004745483398, .99007225036621]])


def loud(x, step=480):
    """Loudness of the 400 ms round each 10 ms."""
    c = np.cumsum(np.pad((S.sosfilt(HP, x, axis=0) ** 2).sum(1), (9601, 9600))); p = np.maximum(c[19200:] - c[:-19200], 0)[:len(x)] / 19200
    return -.691 + 10 * np.log10(p[::step] + 1e-9)


def real(name, a=0., b=None, low=None, high=None, rise=.004, fall=.05):
    """A stretch of a recording, dulled above `low` Hz and thinned below `high`."""
    x = read(f"sound/real/{name}.wav")
    if low: x = S.sosfiltfilt(S.butter(2, low, "low", fs=R, output="sos"), x, axis=0)
    if high: x = S.sosfiltfilt(S.butter(2, high, "high", fs=R, output="sos"), x, axis=0)
    x = x[int(a * R):int(b * R) if b else None].copy(); n, m = max(int(rise * R), 1), int(fall * R)
    x[:n] *= np.linspace(0, 1, n)[:, None]; x[-m:] *= np.linspace(1, 0, m)[:, None]; return x


def bed(long, *parts, over=1.5):
    """The parts one after another, again and again, each over the end of the one before."""
    n = int(over * R); ramp = np.sin(np.linspace(0, np.pi / 2, n))[:, None]; z = np.zeros((int(long * R) + 20 * R, 2)); i = k = 0
    while i < long * R:
        x = parts[k % len(parts)].copy(); x[:n] *= ramp; x[-n:] *= ramp[::-1]; e = min(len(x), len(z) - i); z[i:i + e] += x[:e]; i += len(x) - n; k += 1
    return z[:int(long * R)]


def hall(x, long, wet, dark=3500, seed=3):
    """The room answers: a tail of `long` seconds, `wet` of what sounds, duller than it."""
    g = np.random.default_rng(seed); n = int(long * R); d = np.exp(-5.5 * np.arange(n) / n)[:, None] * np.minimum(1, np.arange(n) / R / .012)[:, None]
    h = S.sosfilt(S.butter(1, dark, "low", fs=R, output="sos"), g.standard_normal((n, 2)), axis=0) * d; h /= np.sqrt((h ** 2).sum(0))
    return x + wet * np.stack([S.fftconvolve(x[:, c], h[:, c])[:len(x)] for c in (0, 1)], 1)


def even(x, most=1.5):
    """What ticks and pops above its own breath is pressed down to it, low and high apart."""
    out = 0
    for lo, hi in ((None, 500), (500, 1800), (1800, None)):
        q = x if lo is None else S.sosfiltfilt(S.butter(2, lo, "high", fs=R, output="sos"), x, axis=0)
        q = q if hi is None else S.sosfiltfilt(S.butter(2, hi, "low", fs=R, output="sos"), q, axis=0)
        k = 96; e = np.sqrt((q[:len(q) // k * k].reshape(-1, k, 2) ** 2).mean((1, 2))) + 1e-7; m = median_filter(e, 401); g = np.minimum(1, most * m / maximum_filter1d(e, 5))
        out = out + q * np.interp(np.arange(len(q)) / k, np.arange(len(g)) + .5, np.convolve(np.pad(g, 2, "edge"), np.ones(5) / 5, "valid"))[:, None]
    return out


def first(name, near, before=.003, **kw):
    """A stretch that begins at the first strong sound after `near` seconds."""
    wet = kw.pop("wet", 0); x = np.abs(read(f"sound/real/{name}.wav")).max(1); i = int(near * R); q = x[i:i + int(1. * R)]; at = near + np.argmax(q > .25 * q.max()) / R - before
    long = kw.pop("long"); x = real(name, at, at + long, **kw); return hall(np.pad(x, ((0, R // 2), (0, 0))), .45, wet, 2600) if wet else x


def noise(name, long):
    kind = name.split("_", 1)[1]
    if kind == "air": return bed(long, real("lab", 1, 19, low=600), over=3)
    if kind[:5] == "anvil":                                       # heavier than the recording, and in the smithy's room
        k = int(kind[5]) - 1; x = first("blows", (4.6, 7.0, 9.5)[k], long=(1.25, 1.25, 2.2)[k], fall=.5, high=45); tone = (.93, 1., .88)[k]; x = S.resample(x, int(len(x) / tone))
        body = S.sosfilt(S.butter(2, 260, "low", fs=R, output="sos"), x, axis=0); g = np.random.default_rng(k); n = int(.5 * R)
        tail = S.sosfilt(S.butter(1, 2500, "low", fs=R, output="sos"), g.standard_normal((n, 2)) * np.exp(-np.arange(n) / R / .11)[:, None], axis=0)
        wet = np.stack([S.fftconvolve(x[:, c], tail[:, c])[:len(x)] for c in (0, 1)], 1); return x + 1.6 * body + wet / np.abs(wet).max() * np.abs(x).max() * .16
    if kind in ("fire", "embers"):
        # three stretches of it at once, evened, so that no single tick stands out
        a, b, c = (even(real("forge", *q, low=3800, high=50), 1.2) for q in ((37.2, 44.8), (1.7, 6.5), (24.1, 26.7)))
        return (bed(long, a, b) + bed(long, b, a[::-1]) + bed(long, c, c[::-1], over=.8)) * np.minimum(1, .15 + np.arange(int(long * R)) / R / 2.5)[:, None]
    if name == "smithy_swallows": return real("birds", 0., 13.3, low=5200, high=300, rise=1., fall=.2)
    if name == "daughter_swallows": return real("birds", 12.3, 18.1, low=6500, high=300, rise=.2, fall=1.)
    if kind == "field" and name[0] == "p": return bed(long, real("hay", 20, 29, low=2600, high=150)) * np.interp(np.arange(int(long * R)) / R, (0, 3, 9), (1, .8, 0))[:, None]
    if kind == "field": return bed(long, real("hay", 20, 29, low=2600, high=150))
    if kind == "clock": return hall(bed(long, real("clock", .1, 13.9), over=.05), .5, .45, 2600) * np.minimum(1, np.arange(int(long * R)) / R / .8)[:, None]
    if kind == "splash": return real("hands", .47, 2.38, low=9000, high=70, rise=.015, fall=.5)
    if kind == "roar":                                       # the light comes, sinks a little, and rises to the white, where it is cut off with the picture
        n = int(long * R); t = np.arange(n) / R; a = real("blaze", .5, 8.6, rise=.05, fall=2.); b = real("blaze", .5, 3.4, rise=.4, fall=.01); z = np.zeros((n, 2))
        z[:len(a)] += a[:n]; i = n - len(b); z[i:] += 1.1 * b; z /= np.abs(z).max(); w = np.interp(t, (0, .9, 3, 6.9, long - .8, long), (0, .5, .3, .3, .75, .9))[:, None]
        wind, air = (q / np.abs(q).max() for q in (bed(long, real("hay", 1, 28, low=2200, high=180)), bed(long, real("hay", 1, 28, high=1500), over=2)))
        return z + .5 * wind * w + .35 * air * w ** 3 * np.interp(t, (6.9, long), (.1, 1))[:, None]
    if kind == "rain": return bed(11., real("rain", 7, 16, low=7000, high=150)) * np.minimum(1, np.minimum(np.arange(11 * R) / R, (11 - np.arange(11 * R) / R) / 4))[:, None]
    if kind == "pane": return real("pane", .15, 1.3, high=80, fall=.3)
    if kind == "pen": return real("nib", 2.05, 5.0, low=5000, high=250, rise=.05, fall=.5)
    if kind[:3] == "tap": return first("dots", (.4, 2.1, 4.2, 5.9, 2.1, .4)[int(kind[3]) - 1], long=.4, fall=.2, wet=.35)
    if kind == "pump": return bed(15., real("lab", 1, 19, low=500)) * np.minimum(1, np.minimum(np.arange(15 * R) / R / 1.5, (15 - np.arange(15 * R) / R) / 4))[:, None]
    if kind == "shave":
        z = np.zeros((int(1.3 * R), 2))
        for at, a in ((.04, .45), (.42, 1.5), (.80, 2.5)): q = real("shave", a, a + .36, low=4200, rise=.05, fall=.12); i = int(at * R); z[i:i + len(q)] += q
        return z
    if kind == "crickets": return bed(long, real("crickets", 1, 14, low=6500), over=2.5) * np.minimum(1, np.arange(int(long * R)) / R / 2.5)[:, None]
    if kind == "hiss": 
        x = real("quench2", .6, 7.4, low=6500, rise=.08, fall=2.2); return hall(even(x, 1.8), .6, .2, 3000)      # one bar, one sizzle that dies away
    if kind[:6] == "cracks":                                      # single sparks, each on a stroke that is seen (painted.slang's stroke()), many when the picture comes to them, then fewer
        t = np.arange(0, 12, 1 / 2000); n = np.floor(6.6 * t + .55 * np.sin(2.1 * t) + .35 * np.sin(5.3 * t + 1)); strokes = t[1:][np.diff(n) > 0]
        z = np.zeros((int(5. * R), 2)); coil = real("coil", 7.6, 9.95, high=350); coil /= np.abs(coil).max(); g = np.random.default_rng(int(kind[6]))
        for k, m in enumerate(((0, 2, 3, 7, 12), (0, 4), (), (0, 6), (1,), (0, 3), (0, 9))[int(kind[6]) - 1]):
            far = name[-1] in "256"; n = int(1.5 * R); t = np.arange(n) / R; y = np.zeros((n, 2))      # each another: one tear of the running coil's crackle, or two close together, longer or shorter, brighter or duller, and the hall after it
            for d in (0, g.uniform(.035, .09))[:1 + (g.random() < .55)]:
                q = int(d * R); at = int(g.uniform(0, 1.8) * R); long_ = g.uniform(.012, .03) if far else (.05, .12, .03, .09, .07)[(k + int(kind[6])) % 5] * g.uniform(.8, 1.2); u = t[:n - q]
                c = np.pad(coil[at:at + int(.45 * R)], ((0, n), (0, 0)))[:n - q] * (np.minimum(1, u / .0015) * np.exp(-u / long_))[:, None]; c = c / np.abs(c).max()
                y[q:] += c * (1 if not d else g.uniform(.35, .8))
            if not far:                                           # the blow in it, out of a spark in a real hall
                b = (.27, 5.36, 2.86)[k % 3]; b = real("hall", b, b + 1.2, high=150, rise=.002, fall=.5); b = S.resample(b, int(len(b) * g.uniform(.82, 1.12)))[:n]; y[:len(b)] += b / np.abs(b).max() * (.4, .16, .3)[k % 3]
            y = S.sosfilt(S.butter(1, g.uniform(3500, 10000) * (.8 if far else 1), "low", fs=R, output="sos"), y, axis=0); y = hall(y, 1.3, .28 if far else .4, 3200, seed=m) if far else hall(y, 1.7, .55, 3600, seed=m); y *= g.uniform(.6, 1) / np.abs(y).max()
            i = int(strokes[m] * R); e = min(len(y), len(z) - i); z[i:i + e] += y[:e]
        return z
    raise KeyError(name)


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


def ride(on, down, up, gap=0.):
    """1 where words are, with a slope of `down` seconds before them and `up` seconds after; gaps shorter than `gap` count as words."""
    on = on.copy(); k = np.flatnonzero(on)
    for a, b in zip(k[:-1], k[1:]):
        if 1 < b - a < gap * 100: on[a:b] = 1
    g = on.astype(float)
    for i in range(1, len(g)): g[i] = max(g[i], g[i - 1] - .01 / up)
    for i in range(len(g) - 2, -1, -1): g[i] = max(g[i], g[i + 1] - .01 / down)
    return g * g * (3 - 2 * g)


if __name__ == "__main__":
    os.makedirs("sound/mix", exist_ok=True); [os.remove(f) for f in glob.glob("sound/mix/*.wav")]
    begin, t, info = {}, 0., {}
    for scene in SCENES: info[scene] = times(scene); begin[scene] = t; t += round(info[scene][3] * 60) / 60
    total = t; on = np.zeros(int(total * 100) + 600); voice = np.zeros((int((total + 5) * R), 2)); said = {}
    for scene, (sounds, starts, locks, long) in info.items():
        print(f"== {scene} at {begin[scene]:.2f}, {long:.2f} s:", "  ".join(f"{n} {begin[scene] + s:.2f}{'' if v else '?'}" for n, (s, v, _) in starts.items()))
        for n, (s, *_) in starts.items():
            h = locks[n]["blob"][7:]; q = read(BLOBS + h[:2] + "/" + h); i = int((begin[scene] + s) * R); voice[i:i + len(q)] += q[:len(voice) - i]
            W = [(w["w"], begin[scene] + s + w["t0"] / FLICKS, begin[scene] + s + w["t1"] / FLICKS) for w in locks[n]["speech"]["words"]]; said[scene, n] = W
            for _, a, b in W: on[int(a * 100):int(b * 100) + 3] = 1
    near = ride(on, .12, .35, .5); calm = ride(on, .5, 1.3, 1.6); at100 = np.arange(len(on))
    stem = np.zeros_like(voice)
    for file, a, b, (scene, n, what, d), free, rise, fall in SCORE:
        at = begin[scene] + d
        if n: at = d + (said[scene, n][0][1] if what == "start" else said[scene, n][-1][2] if what == "end" else next(w for w in said[scene, n] if w[0].lower().startswith(what))[1])
        x = real(file, a, b, rise=rise, fall=fall); m = loud(x); top = np.percentile(m, 99)
        lift = np.convolve(np.pad(np.clip(.45 * (top - m), 0, 9), 60, "edge"), np.hanning(121) / np.hanning(121).sum(), "valid")      # what is soft in the playing comes a little nearer
        x *= 10 ** ((free - top + np.interp(np.arange(len(x)) / 480, np.arange(len(m)), lift)) / 20)[:, None]
        g = 10 ** (-UNDER * np.interp(at * 100 + np.arange(len(x)) / 480, at100, calm) / 20); i = int(at * R); x = x * g[:, None]; e = min(len(x), len(stem) - i); stem[i:i + e] += x[:e]
        print(f"   {file}: {at:.2f} to {at + b - a:.2f}")
    whole = voice + 0
    for scene, (sounds, _, _, long) in info.items():
        o, n = round(begin[scene] * R), round(long * R)
        for name, at in sorted(sounds.items(), key=lambda x: x[1]):
            at = max(at, 0.)
            if name.endswith("_music"): y = stem[o:o + n]
            else:
                still = BEDS.get(name) or BEDS.get(name.split("_")[-1]); gain = calm if still else near
                free, under = (still, still - 3) if still else LEVEL.get(name) or LEVEL[name.rstrip("0123456789")]
                x = noise(name, long - at)[:int((long - at) * R)]; m = loud(np.pad(x, ((0, R // 2), (0, 0))))
                if not np.abs(x).max(): y = np.zeros((4800, 2))
                else:
                    g = free + (under - free) * np.interp((begin[scene] + at) * 100 + np.arange(len(x)) / 480, at100, gain) - np.percentile(m, 90 if still else 99.5); y = x * 10 ** (g / 20)[:, None]
                if scene == "night_": u = long - at - np.arange(len(y)) / R; y = y * np.clip((u - .9) / 4.5, 0, 1)[:, None] ** 1.5      # the night goes out with the picture, down to nothing
                y = .42 * np.tanh(y / .42)                        # a blow's first millisecond is rounded off
                if o + (at + len(y) / R) * R > o + n - 9600 and name.split("_")[1] not in ("swallows", "roar"): e = min(len(y), 9600); y[-e:] *= np.linspace(1, 0, e)[:, None]
            if np.abs(y).max() > .5: print(f"   {name}: peak {20 * np.log10(np.abs(y).max()):.1f} dB, loudest {loud(y).max():.1f}")
            write(f"sound/mix/{name}.wav", y); i = o + int(at * R); e = min(len(y), len(whole) - i); whole[i:i + e] += y[:e]
    k = min(len(on), len(loud(voice))); v, z, talk = loud(voice)[:k], loud(whole - voice)[:k], on[:k] > 0
    print(f"voice {np.median(v[talk]):.1f}; all else under words: {np.median(z[talk]):.1f} in the middle, {np.percentile(z[talk], 98):.1f} at the most; where nobody speaks {np.median(z[~talk]):.1f}, {z[~talk].max():.1f} the loudest; peak {20 * np.log10(np.abs(whole).max()):.1f} dB at {np.abs(whole).max(1).argmax() / R:.2f}")
    for a in range(0, int(total), 20): q = slice(a * 100, a * 100 + 2000); print(f"{a:4d} s: voice {np.percentile(v[q], 90):.0f}  rest under words {np.median(z[q][talk[q]]) if talk[q].any() else 0:.0f}  rest between {np.median(z[q][~talk[q]]) if (~talk[q]).any() else 0:.0f}, {z[q].max():.0f} at most")
    if len(sys.argv) > 1: write(sys.argv[1], whole[:int(total * R)] * 10 ** (min(5., -20 * np.log10(np.abs(whole).max()) - .5) / 20))
