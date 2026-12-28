"""tools/eng.sh 'py tools/sound.py' : the film's sound out of the recordings in sounds/rec, on the build machine.
Writes sounds/fx/<use>.wav for every noise(...) of film.py, sounds/fx/bed.wav (the room's tone and the piano, as long as the film), and
back/mix.wav, the whole as the film will sound, for a listener. Run after the storyboards are new: they say when each word and noise comes.
Loudness is that of 400 ms, in LUFS. FREE: where nobody speaks. UNDER: beside words."""
import os, sys, wave, json, re
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from when import times
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
R = 48000
BLOBS = next(p for p in (os.path.expanduser("~/c10-films-work/blobs/sha256/"), os.path.expanduser("~/.local/share/palladion/blobs/sha256/")) if os.path.isdir(p))
SCENES = "hands slice stacks cone sides pour another".split()
SRC = open("film.py").read(); LAP = dict(pour=.8, another=.8)                            # the dissolves into them

def read(path, r=R):
    with wave.open(path) as w:
        q, c = w.getframerate(), w.getnchannels()
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, c)/32768.
    if c == 1: x = np.repeat(x, 2, 1)
    if q != r:
        n = int(len(x)*r/q); F = np.fft.rfft(x, axis=0); G = np.zeros((n//2 + 1, 2), complex); G[:len(F)] = F; x = np.fft.irfft(G, n, axis=0)*r/q
    return x

def save(path, x):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(R); w.writeframes((np.clip(x, -1, 1)*32767).astype("<i2").tobytes())

def shaped(x, gain):
    """x with the spectrum multiplied by gain(frequency)."""
    n = len(x) + R//4; q = np.fft.rfftfreq(n, 1/R)
    return np.fft.irfft(np.fft.rfft(x, n, axis=0)*gain(np.maximum(q, 1.))[:, None], n, axis=0)[:len(x)]

high = lambda f, k=2: (lambda q: 1/np.sqrt(1 + (f/q)**(2*k)))
low = lambda f, k=2: (lambda q: 1/np.sqrt(1 + (q/f)**(2*k)))

def weight(q):
    """The K-weighting of ITU-R BS.1770, as a gain."""
    z = np.exp(-2j*np.pi*q/R); f = lambda b, a: (b[0] + b[1]*z + b[2]*z*z)/(1 + a[0]*z + a[1]*z*z)
    return np.abs(f((1.53512485958697, -2.69169618940638, 1.19839281085285), (-1.69065929318241, .73248077421585))*f((1., -2., 1.), (-1.99004745483398, .99007225036621)))

def loud(x):
    """Loudness of the 400 ms round each 10 ms."""
    y = (shaped(x, weight)**2).sum(1); c = np.cumsum(np.pad(y, (9601, 9600)))
    return -.691 + 10*np.log10(np.maximum(c[19200:] - c[:-19200], 0)[:len(x)][::480]/19200 + 1e-10)

def edges(x, a=.02, b=.05):
    x = x.copy(); i, j = max(int(a*R), 1), max(int(b*R), 1)
    x[:i] *= np.linspace(0, 1, i)[:, None]; x[-j:] *= np.linspace(1, 0, j)[:, None]; return x

def loop(x, seconds, lap=2.):
    """x again and again, each time over the end of the one before."""
    k = int(lap*R); w = np.sin(np.linspace(0, np.pi/2, k))[:, None]; y = x.copy()
    while len(y) < seconds*R:
        z = x.copy(); z[:k] = z[:k]*w + y[-k:]*w[::-1]; y = np.concatenate((y[:-k], z))
    return y[:int(seconds*R)]

def gained(x, db):
    return x*10**(np.interp(np.arange(len(x))/480, np.arange(len(db)), db)/20)[:, None]

def slopes(g, down, up):
    """g (dB, each 10 ms) reached by no more than `down` dB a second before it is needed, and left by `up`."""
    i = np.arange(len(g)); g = np.minimum.accumulate((g + i*down/100)[::-1])[::-1] - i*down/100
    return np.minimum.accumulate(g - i*up/100) + i*up/100

exec(open("tools/uses.py").read())

if __name__ == "__main__":
    start, at = {}, 0.
    said, uses = [], []
    for s in SCENES:
        takes, noises, long = times(s); at -= LAP.get(s, 0.); start[s] = at
        said += [(at + t, W, b) for _, t, W, b in takes]; uses += [(at + t, n) for t, n in noises if f"\"{n}\"" in SRC]; at += long
        for n, t, W, _ in takes: globals().setdefault("AT", {})[n] = at - long + t
    long = at + 4.; n = int(long*100) + 1                                             # and four dark seconds
    voice = np.zeros((int(long*R), 2)); on = np.zeros(n, bool); end = -9.
    for t, W, blob in said:
        x = read(BLOBS + blob[:2] + "/" + blob); i = int(t*R); voice[i:i + len(x)] += x[:len(voice) - i]
        for _, a, b in W:
            a, b = t + a, t + b; a = end if a - end < .7 else a; on[int(max(a, 0)*100):int(b*100) + 6] = True; end = b
    LV = loud(voice); v = np.median(LV[:n][on[:len(LV)]]); print(f"the film {long:.2f} s; scenes at", {k: round(a, 2) for k, a in start.items()}, f"voice {v:.1f}")
    total = voice.copy()
    for t, name in uses:
        x, free, under = use(name, start, t); m = loud(x); k = np.clip(int(t*100) + np.arange(len(m)), 0, n - 1)
        g = slopes(np.where(on[k], min(free, under), free) - m.max(), 14, 8) if free is not None else np.full(len(m), -120.)
        y = gained(x, g); save(f"sounds/fx/{name}.wav", y); i = int(t*R); y = y[:len(total) - i]; total[i:i + len(y)] += y
        ly = loud(y); q = on[k[:len(ly)]]
        print(f"  {name:14} at {t:7.2f}  {len(x)/R:5.1f} s  free {ly[~q].max() if (~q).any() else -99:6.1f}  beside words {ly[q].max() if q.any() else -99:6.1f}")
    b = bed(start, AT, long, on); save("sounds/fx/bed.wav", b); total[:len(b)] += b[:len(total)]
    lb = loud(b)[:n]; q = on[:len(lb)]; print(f"  bed: free, median {np.median(lb[~q]):.1f}, loudest {lb[~q].max():.1f}; beside words, median {np.median(lb[q]):.1f}, loudest {lb[q].max():.1f}")
    rest = loud(total - voice)[:n]; gap = (LV[:n] - rest)[q]; print(f"  under the words everything lies {np.percentile(gap[LV[:n][q] > v - 6], 2):.1f} dB lower at the nearest, {np.median(gap):.1f} in the middle")
    save("back/mix.wav", total*10**((-15 - v)/20)*.9)
