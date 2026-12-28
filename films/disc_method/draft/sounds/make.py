"""The film's sounds, made from noise and sines. Run it with ../run; copy what it makes from out/ to sounds/."""
import sys, wave
import numpy as np
RATE = 48000
OUT = sys.argv[sys.argv.index("--out") + 1]
rng = np.random.default_rng(5)

def save(name, x, peak=.5):
    x = np.asarray(x)/np.abs(x).max()*peak
    with wave.open(f"{OUT}/{name}.wav", "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes((x*32767).astype("<i2").tobytes())

def band(x, low, high):
    F = np.fft.rfft(x); q = np.fft.rfftfreq(len(x), 1/RATE)
    F *= 1/(1 + (low/np.maximum(q, 1))**4)/(1 + (q/high)**4)
    return np.fft.irfft(F, len(x))

def ends(x, a, b):
    n, m = int(a*RATE), int(b*RATE)
    x = x.copy(); x[:n] *= np.linspace(0, 1, n)**2; x[-m:] *= np.linspace(1, 0, m)**2
    return x

# the wheel: a low motor, a bearing that comes round
t = np.arange(int(26*RATE))/RATE
hum = .5*band(rng.normal(size=len(t)), 45, 160) + .02*np.sin(2*np.pi*49*t) + .25*band(rng.normal(size=len(t)), 300, 900)*(.6 + .4*np.sin(2*np.pi*t*.65/6.28*3))
save("wheel", ends(hum, 1.5, 9), .4)

# water into the pot: the air over it sings, higher as it gets shorter
z = np.linspace(0, 12, 4801); v = np.pi/9*(z**4/4 - 22*z**3/3 + 60*z**2 + 144*z)
T = 15.4; t = np.arange(int(T*RATE))/RATE
level = np.interp(np.clip(t/15, 0, 1)*1000, v, z)
tone = 34300/(4*(12 - level + 2.4))
noise = rng.normal(size=len(t))
splash = band(noise, 500, 6000)*(.7 + .3*np.interp(t, np.arange(0, T, .07), rng.uniform(0, 1, len(np.arange(0, T, .07)))))
phase = 2*np.pi*np.cumsum(tone)/RATE
wander = band(rng.normal(size=len(t)), 1, 60); wander /= wander.std()
sing = np.cos(phase + 1.2*band(rng.normal(size=len(t)), 1, 25)*30)*wander + .4*np.cos(3*phase)*np.roll(wander, 999)
save("pour", ends(.16*splash/splash.std() + .12*sing, .08, .35), .5)

# the spoon: a short trickle, and drops
t = np.arange(int(2.2*RATE))/RATE
x = .25*ends(band(rng.normal(size=len(t)), 1800, 7000), .05, 1.4)*(t < 1.5)
for at in (1.35, 1.6, 1.95):
    q = np.clip(t - at, 0, None); f = 1500 + 2600*q/.05
    x += .9*(t > at)*np.exp(-q/.018)*np.sin(2*np.pi*f*q)
save("spoon", x, .4)

# a plate set on another: a small glass tick
t = np.arange(int(.16*RATE))/RATE
save("tick", sum(a*np.exp(-t/d)*np.sin(2*np.pi*f*t) for a, d, f in ((1, .022, 2350), (.6, .014, 3910), (.35, .008, 6200))), .4)
# rings nesting: the same, softer and lower
t = np.arange(int(.3*RATE))/RATE
save("clack", sum(a*np.exp(-t/d)*np.sin(2*np.pi*f*t) for a, d, f in ((1, .045, 920), (.6, .03, 1540), (.3, .012, 3100))), .4)
