# What tools/sound.py makes of each recording: `use` gives a noise its sound, its loudness where nobody speaks and beside words; `bed` lays the room and the piano.
REC = {}
def rec(name, a=0., b=None):
    """The recording from a to b, in seconds."""
    if name not in REC: REC[name] = read(f"sounds/rec/{name}.wav")
    return REC[name][int(a*R):None if b is None else int(b*R)].copy()

def slower(x, k):
    """x played k times as long, and as much lower."""
    t = np.arange(int(len(x)*k))/k
    return np.stack([np.interp(t, np.arange(len(x)), c) for c in x.T], 1)

def use(name, start, t):
    if name == "slice_lay":                                # clay touches wood .35 s after the noise's start
        return edges(shaped(rec("thud", .15, 1.2), high(45)), .05, .3), -33, -40
    if name == "pour_pour":                                # it lands with the noise's start, and its last water lands 15.35 s later. Without its lower half it is a thin stream
        x = slower(rec("pour3", .42, 14.42), 15.35/14.); q = np.arange(len(x))/R
        x *= (np.interp(q, [0, .9, 14.0, 15.35], [.1, 1, 1, .05]))[:, None]; x = shaped(np.tanh(x*25)/25, lambda q: high(620)(q)*low(4500, 1)(q))   # its loudest bubbles a little rounder
        return x, -38, -43
    raise KeyError(name)

def bed(start, at, long, on):
    n = int(long*R); F = lambda s, t: start[s] + t
    room = loop(shaped(rec("room", 66.3, 91.8), high(90)), long, 3.)[:n]
    room = edges(room*10**((-49 - np.median(loud(room[:20*R])))/20), 1.5, 2.5)
    # (piece, from, to, where its `to the point` second lies in the film, that second)
    CUES = [("cue1", 0., 55.4, .5, 0.),                    # the opening
            ("cue2", 7.75, 39.6, F("stacks", 80.6), 35.78),# the gap closes: from the first thinner cut, home behind the integral's last word
            ("cue1", 31.0, 55.4, F("sides", 123.3), 46.83),# the fourth body's last line, all four, and their one sentence
            ("music_b", 14.55, 45.6, F("another", 21.92), 40.18)]  # its last notes behind the last word, ringing out in the dark
    y = np.zeros((n, 2))
    for piece, a, b, film, mark in CUES:
        x = shaped(rec(piece, a, b), high(50))
        if piece == "cue1" and a == 0:                     # a pedal's knock between two phrases
            i, j = int(13.7*R), int(14.9*R); k = int(.25*R); w = np.ones(len(x)); w[i:i + k] = np.linspace(1, 0, k); w[i + k:j - k] = 0; w[j - k:j] = np.linspace(0, 1, k); x *= w[:, None]
        x = edges(x, .08, 2.2); m = loud(x)
        t = film - (mark - a); i = int(t*R); print(f"  piano: {piece} from {t:.1f} to {t + b - a:.1f}")
        x = x*10**((-28 - np.percentile(m, 95))/20); y[max(i, 0):i + len(x)] += x[max(-i, 0):n - i]
    near = np.convolve(on.astype(float), np.ones(60)/60, "same") > .02
    return gained(y, slopes(np.where(near, -8.5, 0.), 9, 4)) + room
