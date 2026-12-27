"""tools/py tools/mix.py [raw]: every noise of the film, one file for each use, set against the voice where both sound.
Run it after ./check.sh, whose storyboards say when each noise and each word comes. `raw` writes first files, so that the film can be built.
Loudness is that of 400 ms, in LUFS. FREE: the loudest place where nobody speaks. UNDER: the most a noise may have under words.
After ../light_in_lumps/tools/mix.py."""
import os, sys, wave
import numpy as np
from scipy import signal as S
from scipy.ndimage import maximum_filter1d
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from when import times
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
R, BLOBS = 48000, os.path.expanduser("~/.local/share/palladion/blobs/sha256/")
SCENES = "hands slice stacks cone sides pour another".split()
UNDER = -37.
FREE = dict(hands_wheel=-29, another_wheel=-30, slice_lay=-24, cone_stand=-24, stacks_ticks=-27, stacks_clack1=-25, stacks_clack2=-25, stacks_clack3=-26, pour_kiln=-27, pour_pour=-25, pour_spoon=-29,
            sides_bottom=-31, sides_top=-31, sides_left=-31, sides_right=-31, sides_all=-31, **{f"{n}_air": -44 for n in SCENES})
rng = np.random.default_rng(5)

def band(x, low, high):
    F = np.fft.rfft(x); q = np.fft.rfftfreq(len(x), 1/R)
    return np.fft.irfft(F/(1 + (low/np.maximum(q, 1))**4)/(1 + (q/high)**4), len(x))

def hiss(n, low, high):
    x = band(rng.normal(size=n), low, high)
    return x/x.std()

def turning(speed):
    """A potter's wheel at `speed` turns a second, sample by sample: motor, bearing, wet clay."""
    n = len(speed); turn = np.cumsum(speed)/R; q = speed/max(speed.max(), 1e-6)
    motor = hiss(n, 45, 150)*.55 + .35*np.sin(2*np.pi*np.cumsum(18 + 34*q)/R)
    rub = hiss(n, 250, 1100)*.22*(.6 + .4*np.sin(2*np.pi*turn))*q
    return (motor*q**.7 + rub)*np.minimum(1, q*8)

def knock(loud=1.):
    """Fired clay set down on a wooden bench: the wood, and the hollow pot."""
    t = np.arange(int(.9*R))/R
    x = sum(a*np.exp(-t/d)*np.sin(2*np.pi*f*t) for f, a, d in ((96, 1., .07), (171, .8, .06), (318, .45, .05), (437, .5, .11), (905, .16, .05), (1480, .07, .03)))
    x += hiss(len(t), 700, 5000)*.10*np.exp(-t/.006)
    return x*loud

def lay(hits, sound):
    x = np.zeros(int((max(t for t, _ in hits))*R) + len(sound) + R//4)
    for t, a in hits:
        i = int(t*R); x[i:i + len(sound)] += a*sound
    return x

def read(path):
    with wave.open(path) as w:
        r, c = w.getframerate(), w.getnchannels()
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, c).mean(1)/32768.
    return x if r == R else S.resample_poly(x, R//100, r//100)

def raw(name, long=60., takes=()):
    at = {n: s for n, s, *_ in takes}; kind = name.split("_")[1]
    if kind == "air":
        n = int(long*R); x = np.fft.irfft((rng.normal(size=n//2 + 1) + 1j*rng.normal(size=n//2 + 1))/np.maximum(np.fft.rfftfreq(n, 1/R), 45)**.9
                                          *(np.fft.rfftfreq(n, 1/R) > 25)/(1 + (np.fft.rfftfreq(n, 1/R)/900)**4), n)
        x = x/x.std(); e = R//3; x[:e] *= np.linspace(0, 1, e); return x*.05
    if name == "hands_wheel":                                     # as it goes: up in the first two seconds, down after the clip, once more round at the question
        t = np.arange(int(long*R))/R; a = at.get("ask", 26.); b = at.get("width", 30.) + 2.2
        return turning(np.interp(t, [0, .5, 1.2, 2.6, 8, 16], [0, 0, .12, .33, .305, 0]) + .11*np.sin(np.pi*np.clip((t - a)/(b - a), 0, 1))**2)*.3
    if name == "another_wheel":
        t = np.arange(int(long*R))/R; e = long - 8            # the clip: at rest when it begins
        return turning(np.interp(t, [0, e - 3.6, e, e + .3, e + 1.2, long], [.305, .305, 0, 0, .29, .29]))*.3
    if kind in ("lay", "stand"): return lay([(.25, .35), (.33, 1.), (.47, .28)] if kind == "lay" else [(.30, 1.), (.44, .4), (.53, .16)], knock())
    if kind == "ticks": return lay([((k + .4)*.3, .8 + .2*(k % 3 == 0)) for k in range(12)], read("sounds/tick.wav"))
    if kind.startswith("clack"): return read("sounds/clack.wav")
    if kind == "kiln":                                            # fire behind a door: a roar, a flutter, a few cracks
        n = int(6.2*R); t = np.arange(n)/R
        x = hiss(n, 38, 240)*(.75 + .25*band(rng.normal(size=n), .5, 7)/band(rng.normal(size=n), .5, 7).std()) + .18*hiss(n, 400, 2200)*(1 + .4*np.sin(2*np.pi*7.3*t))
        for k in rng.uniform(.8, 4.6, 14):
            i = int(k*R); m = int(.03*R); x[i:i + m] += rng.uniform(1, 3)*hiss(m, 900, 7000)*np.exp(-np.arange(m)/R/.004)
        return x*np.interp(t, [0, 1.7, 3.6, 6.2], [0, 1, .9, 0])*.1
    if name in ("pour_pour", "pour_spoon"): return read(f"sounds/{kind}.wav")
    d = dict(bottom=2., top=1.5, left=1.3, right=1.2, all=2.2)[kind]       # a body that goes round once
    n = int((d + .5)*R); t = np.arange(n)/R; v = np.sin(np.pi*np.clip(t/d, 0, 1))**2
    f = np.abs(np.fft.rfftfreq(256, 1/R)); out = np.zeros(n + 256); x = rng.normal(size=n + 256); win = np.hanning(256)
    for i in range(0, n, 128):
        m = v[min(i, n - 1)]; c = 220 + 520*m; out[i:i + 256] += np.fft.irfft(np.fft.rfft(x[i:i + 256]*win)*np.exp(-((f - c)/(120 + 260*m))**2)) * (m + .02)
    return lay([(0, 1.)], out[:n]/out.std()*.1*np.interp(t, [0, d, d + .3], [1, 1, 0]))

HP = np.array([[1.53512485958697, -2.69169618940638, 1.19839281085285, 1, -1.69065929318241, .73248077421585], [1, -2, 1, 1, -1.99004745483398, .99007225036621]])
def loud(x):
    """Loudness of the 400 ms round each 10 ms."""
    c = np.cumsum(np.pad(2*S.sosfilt(HP, x)**2, (9601, 9600))); p = np.maximum(c[19200:] - c[:-19200], 0)[:len(x)]/19200
    return -.691 + 10*np.log10(p[::480] + 1e-9)

def save(name, x):
    with wave.open(f"sounds/mix/{name}.wav", "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(R)
        w.writeframes((np.repeat(np.clip(x, -1, 1)[:, None], 2, 1)*32767).astype("<i2").tobytes())

if __name__ == "__main__":
    os.makedirs("sounds/mix", exist_ok=True)
    if "raw" in sys.argv:
        for name in FREE: save(name, raw(name)*.3)
        sys.exit()
    for scene in sys.argv[1:] or SCENES:
        takes, noises, long = times(scene)
        n = int(long*100) + 400; on = np.zeros(n); voice = np.zeros(int((long + 4)*R)); end = -9
        for _, s, W, blob in takes:
            q = read(BLOBS + blob[:2] + "/" + blob); i = int(s*R); voice[i:i + len(q)] += q[:len(voice) - i]
            for _, a, b in W:
                a, b = s + a, s + b; a = end if a - end < .8 else a; on[int(max(a, 0)*100):int(b*100) + 5] = 1; end = b
        parts = []
        for at, name in noises:
            x = raw(name, long, takes)[:max(int((long - at)*R), 1)]; e = min(len(x), int(.5*R)); x[-e:] *= np.linspace(1, 0, e)
            m = loud(x); parts.append((name, at, x, m, FREE[name], on[np.clip(int(at*100) + np.arange(len(m)), 0, n - 1)] > 0))
        v = maximum_filter1d(loud(voice), 100); k = min(len(v), n); v, on = v[:k], on[:k]; talk = on > 0
        for under in np.arange(UNDER, -60, -.5):                  # several noises at once lie lower, each of them
            z = np.zeros_like(voice); files = {}
            for name, at, x, m, free, words in parts:
                top = free - m.max(); g = np.where(words, np.minimum(top, under - 9*name.endswith("air") - m), top); i = np.arange(len(g))
                g = np.minimum.accumulate((g + i)[::-1])[::-1] - i; g = np.minimum.accumulate(g - .2*i) + .2*i       # down just before a word, slowly up after it
                y = x*10**(np.interp(np.arange(len(x))/480, np.arange(len(m)), g)/20); files[name] = y; i = int(at*R); z[i:i + len(y)] += y[:len(z) - i]
            l = loud(z)[:k]; gap = v - l
            if np.percentile(gap[talk], 2) >= 16.5: break
        for name, y in files.items(): save(name, y)
        print(f"{scene:8} voice {np.median(v[talk]):.1f}; all noises together lie {np.percentile(gap[talk], 2):.1f} dB lower at the nearest, {np.median(gap[talk]):.1f} in the middle (each at most {under:.1f});"
              f" where nobody speaks {np.percentile(l[:int(long*100)][~talk[:int(long*100)]], 50):.1f} in the middle, {l[:int(long*100)][~talk[:int(long*100)]].max():.1f} the loudest")
