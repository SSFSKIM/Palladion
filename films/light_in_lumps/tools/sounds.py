"""Every sound of the film, made from numbers: sound/*.wav, 48 kHz stereo. D is the anvil's note, and the film's."""
import numpy as np, wave, pathlib
from scipy import signal as S
R = 48000; OUT = pathlib.Path(__file__).resolve().parents[1]/"sound"; g = np.random.default_rng(7)
D6 = 1174.66
def t(s): return np.arange(int(s*R))/R
def noise(s): return g.standard_normal(int(s*R))
def band(x, lo, hi, o=2): return S.sosfilt(S.butter(o, [lo, hi], "bandpass", fs=R, output="sos"), x)
def low(x, f, o=2): return S.sosfilt(S.butter(o, f, "lowpass", fs=R, output="sos"), x)
def high(x, f, o=2): return S.sosfilt(S.butter(o, f, "highpass", fs=R, output="sos"), x)
def edge(x, a=.01, b=.05):
    n, m = int(a*R), int(b*R); x = x.copy(); x[:n] *= np.linspace(0, 1, n); x[-m:] *= np.linspace(1, 0, m)**2; return x
def room(x, s=1.2, wet=.25, dark=5000, seed=1):
    """A room round it: left and right from two tails of noise that dies away."""
    r = np.random.default_rng(seed); n = int(s*R); d = np.exp(-6.9*np.arange(n)/n)
    y = [np.pad(x, (0, n))+wet*np.pad(S.fftconvolve(x, low(r.standard_normal(n), dark)*d), (0, 1))/np.sqrt(n)*6 for _ in range(2)]
    return np.stack(y, 1)
def save(name, x, peak=.8):
    if x.ndim == 1: x = np.stack([x, x], 1)
    x = x/np.abs(x).max()*peak
    with wave.open(str(OUT/f"{name}.wav"), "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(R); w.writeframes((x*32767).astype("<i2").tobytes())
def ring(f, s, parts, decay):
    x = 0
    for k, (m, a) in enumerate(parts): x = x+a*np.sin(2*np.pi*f*m*t(s)+k)*np.exp(-t(s)/(decay/(1+.55*k)))
    return x
ANVIL = [(1, 1), (1.004, .5), (2.757, .55), (2.77, .3), (5.40, .28), (8.93, .13), (.5, .12)]
def anvil(s=3.6, force=1.):
    x = ring(D6, s, ANVIL, 1.15); n = noise(s)
    hit = band(n, 1800, 9000)*np.exp(-t(s)/.006)*2.2+low(n, 220)*np.exp(-t(s)/.045)*9
    return x*.5+hit*force
save("anvil1", room(edge(anvil(1.8), .001, .5)*np.minimum(1, np.exp(-(t(1.8)-.25)/.25)), 1.0, .3))
save("anvil2", room(edge(anvil(1.8, 1.1), .001, .5)*np.minimum(1, np.exp(-(t(1.8)-.3)/.3)), 1.0, .3, seed=2))
save("anvil3", room(edge(anvil(4.5, 1.2), .001, 1.2), 1.6, .3, seed=3))
save("anvil_far", room(low(edge(anvil(4.0, .5), .001, 1.0), 3400), 2.6, 1.0, 3000, 4), .5)
# fire: a breath and dry cracks
def fire(s, cracks=5, roar=1.):
    a = low(noise(s), 420)*(1+.5*low(noise(s), 1.2)*90*.01)
    x = roar*a/np.abs(a).max()*.35
    for _ in range(int(s*cracks)):
        i = g.integers(0, len(x)-3000); n = g.integers(60, 900); q = high(g.standard_normal(n), 1500)*np.exp(-np.arange(n)/(n/5))
        x[i:i+n] += q*g.uniform(.03, .35)**1.6
    return edge(x, .8, 1.5)
save("fire", np.stack([fire(48), fire(48)], 1)*.7+0, .5)
save("embers", np.stack([fire(16, 9, .3), fire(16, 9, .3)], 1), .5)
# swallows
def swallow(s=11):
    x = np.zeros(int(s*R)); y = x.copy()
    for at in g.uniform(.2, s-1.2, 13):
        for k in range(g.integers(2, 7)):
            d = g.uniform(.035, .09); n = t(d); f0, f1 = g.uniform(3200, 5200), g.uniform(4200, 7000)
            c = np.sin(2*np.pi*(f0*n+(f1-f0)*n*n/(2*d)))*np.hanning(len(n))*g.uniform(.2, 1); i = int((at+k*g.uniform(.07, .12))*R)
            if i+len(c) < len(x): p = g.uniform(.3, .7); x[i:i+len(c)] += c*p; y[i:i+len(c)] += c*(1-p)
    return np.stack([low(x, 6000), low(y, 6000)], 1)
save("swallows", edge(swallow()[:, 0], .1, .3), .18)
# water
def splash(s=1.4):
    x = band(noise(s), 300, 6000)*np.exp(-t(s)/.16)*np.minimum(1, t(s)/.012)
    for _ in range(26):
        i = int(g.uniform(.03, .9)**1.3*R); d = t(g.uniform(.03, .09)); f = g.uniform(500, 1900)
        b = np.sin(2*np.pi*(f*d+f*4*d*d))*np.exp(-d/.02)*g.uniform(.1, .7)
        if i+len(b) < len(x): x[i:i+len(b)] += b
    return x
save("splash", room(splash(), .6, .2), .6)
save("breath", room(edge(band(noise(1.3), 500, 2600)*np.sin(np.pi*np.minimum(t(1.3)/1.3, 1))**1.5*(1-.5*t(1.3)/1.3), .1, .3), .5, .2), .22)
def step(): return low(noise(.16), 500)*np.exp(-t(.16)/.02)
x = np.zeros(int(1.1*R))
for k in range(4): i = int((.05+.25*k)*R); q = step(); x[i:i+len(q)] += q*g.uniform(.7, 1)
save("feet", room(x, .4, .2), .3)
save("rag", edge(sum(np.roll(band(noise(1.6), 1500, 6000)*np.exp(-((t(1.6)-a)/.1)**2), 0) for a in (.2, .55, .95, 1.3)), .02, .1), .10)
# one bowed string and struck metal
def bowed(f, s, a=1.2, b=2., bright=6):
    v = 1+.0025*np.sin(2*np.pi*4.6*t(s))*np.minimum(1, t(s)/1.5); ph = 2*np.pi*f*np.cumsum(v)/R
    x = sum(np.sin(k*ph+k*k)/k**1.25*np.exp(-k/bright) for k in range(1, 22))
    x = x*(1+.12*low(noise(s), 8)*30*.05)+.02*band(noise(s), 300, 2500)
    return edge(x, a, b)
def music(name, notes, s, peak=.45, **kw):
    x = np.zeros(int(s*R))
    for at, f, d, v in notes: q = bowed(f, d, **kw)*v; i = int(at*R); x[i:i+len(q)] += q[:len(x)-i]
    save(name, room(x, 2.8, .7, 2600, 9), peak)
D = D6/16                                    # 73.4 Hz
music("title", [(0, D, 8.5, 1.), (.02, D*2, 8.3, .4), (2.6, D*3, 5.6, .16)], 9)
music("seasons", [(0, D, 6, 1), (0, D*1.5, 6, .5), (4.6, D*8/9, 6.5, 1), (4.6, D*4/3, 6.5, .55)], 11.2)
music("same", [(0, D, 9, 1), (.8, D*1.5, 8, .5), (2.4, D*2, 6.4, .5), (3.6, D*3, 5, .2)], 9.5)
music("last", [(0, D, 7.5, 1), (0, D*1.5, 7.5, .4), (6, D*.75, 7, .9), (6.2, D*1.5, 6.6, .5), (11.6, D*2/3, 6.4, .8), (11.8, D*4/3, 6, .4), (16.6, D, 8.2, 1), (16.8, D*2, 7.8, .45), (16.9, D*1.5, 7.4, .3)], 25)
# the tones of the diagrams
def glide(freqs, s, parts=((1, 1), (2, .18), (3, .06))):
    f = np.exp(np.interp(t(s), np.linspace(0, s, len(freqs)), np.log(freqs))); ph = 2*np.pi*np.cumsum(f)/R
    return sum(a*np.sin(k*ph)*(f*k < 15000) for k, a in parts)*(400/np.maximum(f, 400))**.35
save("pure", room(edge(glide([D6/2, D6/2], 7), 1.2, 3), 1.5, .4), .12)
save("hotter", room(edge(glide([D6/2, D6/2*1.3, D6/2*1.3, D6/2*1.3, D6*2.4, D6*2.4], 13), 1., 3), 1.5, .4), .10)
save("climb", room(edge(glide([D6/2, D6*1.2, D6*4, D6*14], 8)*np.linspace(.5, 1, 8*R), .5, .2), .8, .3), .16)
save("bend", room(edge(np.concatenate([glide([D6*14, D6*6, D6*2.4, D6*1.25, D6], 6.4), np.zeros(int(.5*R))]), .4, .5), 1.5, .4), .16)
save("meet", room(edge(ring(D6, 4.5, [(1, 1), (1.003, .6), (2.757, .25), (.5, .6), (5.4, .08)], 2.2), .004, 1.5), 2.4, .8), .4)
z = noise(5.6); q = S.square(2*np.pi*98*t(5.6)+2*low(noise(5.6), 20)*20)*.3+band(z, 1200, 9000)*(.6+.4*S.square(2*np.pi*100*t(5.6), .2))
save("roar", np.stack([edge(np.tanh(1.5*q), .02, .03), edge(np.tanh(1.5*np.roll(q, 90)), .02, .03)], 1), .5)
# rain, a lamp
def rain(s):
    x = high(noise(s), 900)*.12+low(noise(s), 300)*.4
    for i in g.integers(0, len(x)-900, int(s*42)): n = g.integers(80, 500); x[i:i+n] += band(g.standard_normal(n), 900, 5000)*np.exp(-np.arange(n)/(n/5))*g.uniform(.05, .8)**2
    return edge(low(x, 6500), .8, 2)
save("rain", np.stack([rain(14), rain(14)], 1), .22)
save("pen", edge(sum(band(noise(2.2), 2500, 7000)*np.exp(-((t(2.2)-a)/w)**2) for a, w in ((.2, .05), (.38, .07), (.62, .04), (1., .08), (1.25, .05), (1.5, .09), (1.9, .06))), .02, .1), .10)
# sparks
for k in range(6):
    s = .22; x = high(noise(s), 900)*np.exp(-t(s)/.007)*3+band(noise(s), 2000, 12000)*np.exp(-t(s)/.03)*(g.random(int(s*R)) > .4)
    save(f"crack{k}", room(edge(x, .0005, .05), .5, .25, 7000, 20+k), g.uniform(.55, .75))
    s = .05; save(f"tiny{k}", room(edge(high(noise(s), 3500)*np.exp(-t(s)/.0025), .0003, .01), .25, .2, 9000, 30+k), .16)
save("pop", room(edge(band(noise(.12), 200, 2500)*np.exp(-t(.12)/.012), .001, .03), .4, .2), .3)
# the zinc: a loud useless hum, and the glassy tick of an electron
h = sum(np.sin(2*np.pi*110*k*t(12)+k)/k**1.1 for k in range(1, 9))*(1+.08*np.sin(2*np.pi*3.1*t(12)))
save("redhum", np.stack([edge(h, 1.0, 1.2), edge(np.roll(h, 150), 1.0, 1.2)], 1), .32)
def tick(f): return room(edge(ring(f, .5, [(1, 1), (2.76, .5), (5.4, .2)], .10)+high(noise(.5), 5000)*np.exp(-t(.5)/.0015)*.6, .0004, .1), .9, .22, 9000, 40)
save("tick", tick(D6*2), .34); save("tick_up", tick(D6*2*1.2247), .34)
save("absorb", room(edge(low(noise(.3), 260)*np.exp(-t(.3)/.05), .002, .1), .4, .2), .22)
save("tap", room(edge(ring(D6/2, 1.6, [(1, 1), (2.757, .5), (5.4, .2)], .5)+high(noise(1.6), 3000)*np.exp(-t(1.6)/.002), .0005, .5), 1.4, .4), .42)
# night, water, steam
def crickets(s):
    x = np.zeros(int(s*R))
    for f, per, ph in ((4300, .62, 0), (4650, .71, .3), (3980, .83, .1)):
        e = (np.mod(t(s)+ph, per) < .22)*(.5+.5*np.sin(2*np.pi*38*t(s))); x += np.sin(2*np.pi*f*t(s))*low(e, 120)*g.uniform(.4, 1)
    return edge(x, 1.5, 2.5)
save("crickets", np.stack([crickets(24), crickets(24)], 1), .09)
s = 6.5; e = np.minimum(1, t(s)/.03)*(np.exp(-t(s)/.55)+.45*np.exp(-t(s)/2.0)); x = high(noise(s), 1400)*e
for i in (np.abs(g.normal(0, 1.4, 90))*R).astype(int): n = 1800; x[i:i+n] += .5*np.sin(2*np.pi*g.uniform(120, 420)*np.arange(n)/R)*np.exp(-np.arange(n)/350) if i+n < len(x) else 0
save("hiss", room(edge(x, .005, 1.2), 1., .25, 8000), .6)
print(len(list(OUT.glob("*.wav"))), "sounds")
# the strong spark, stroke by stroke as painted.slang's stroke() has it
tt = np.arange(0, 60, 1/2000); n = np.floor(6.6*tt+.55*np.sin(2.1*tt)+.35*np.sin(5.3*tt+1)); at = tt[1:][np.diff(n) > 0]
def strokes(name, s, f, peak):
    x = np.zeros((int((s+1)*R), 2)); r = np.random.default_rng(3)
    for a in at[at < s]:
        q = f(r); i = int(a*R); q = q[:len(x)-i]; x[i:i+len(q)] += q*r.uniform(.55, 1)
    save(name, x, peak)
def crack(r):
    s = .20; m = int(s*R); y = high(r.standard_normal(m), 900)*np.exp(-t(s)/.006)*3+band(r.standard_normal(m), 2000, 11000)*np.exp(-t(s)/.028)*(r.random(m) > .4)
    return np.pad(room(edge(y, .0005, .05), .45, .25, 7000, int(r.integers(1, 99))), ((0, 0), (0, 0)))
def tiny(r): y = high(r.standard_normal(int(.04*R)), 3800)*np.exp(-t(.04)/.0022); return room(edge(y, .0003, .01), .2, .2, 9000, int(r.integers(1, 99)))
[strokes(f"cracks{k}", k-.15, crack, .5) for k in (2, 3, 4, 5, 7, 9, 12)]; strokes("ticks", 1.7, tiny, .2)
# Millikan's machine shop: a pump that turns, a magnet drawn along its rails, a knife that goes round on soft metal
s = 11.; beat = 2.3; x = 0
for k in range(int(s*beat)): i = int(k/beat*R); q = np.zeros(int(s*R)); n = low(g.standard_normal(int(.16*R)), 260)*np.hanning(int(.16*R)); m = min(len(n), len(q)-i); q[i:i+m] = n[:m]*(1 if k % 2 else .7); x = x+q
save("pump", room(edge(x/np.abs(x).max()+.10*low(noise(s), 180)/.06*.2+.05*np.sin(2*np.pi*73.42*t(s)), .6, 1.5), .8, .3, 1500, 12), .5)
s = .8; x = band(noise(s), 240, 1500)*(.55+.45*np.sin(2*np.pi*19*t(s)))*np.hanning(int(s*R))**.5; c = band(noise(.05), 600, 3000)*np.exp(-t(.05)/.008)*5; x[-len(c)-900:-900] += c
save("slide", room(edge(x, .02, .05), .7, .25, 3000, 13), .5)
s = 1.0; x = band(noise(s), 2600, 9000)*(.35+.65*np.abs(np.sin(2*np.pi*3.1*t(s))))*np.hanning(int(s*R))**.6+.16*np.sin(2*np.pi*(2350+60*np.sin(2*np.pi*3.1*t(s)))*t(s))*np.hanning(int(s*R))
y = np.zeros(int(1.9*R)); y[:len(x)] = x; r = ring(D6*2, .7, [(1, 1), (2.76, .4), (5.4, .15)], .16)*.55; i = int(1.02*R); y[i:i+len(r)] += r      # and the shaving that falls on the glass
save("shave", room(edge(y, .02, .1), .8, .25, 7000, 14), .5)
