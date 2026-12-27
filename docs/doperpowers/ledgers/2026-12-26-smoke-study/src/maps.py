"""python maps.py SCENE CELL SECONDS NAME [key=value ...]
Leapfrog flow-map study. Outputs beside this file under out/ (or MAPS_OUT).
Set MAPS_POISON=1 for a DEADBEEF initial fill, P3_EACH=1 for per-dispatch timing.
"""
import hashlib
import os
import sys
import time
from collections import defaultdict
import numpy as np

from card import Card, EACH, held, push
from smoke import G, Look, SCENES
from view import film, sheet


class Meter(Card):
    def __init__(self):
        super().__init__()
        self.memory = 0
        self.times = defaultdict(float)
        self.calls = defaultdict(int)

    def buffer(self, *args, **kw):
        b = super().buffer(*args, **kw)
        self.memory += b.size
        if os.environ.get('MAPS_POISON'):
            self.fill(b, 0xdeadbeef)
            self.go()
        return b

    def go(self):
        if not EACH or not self.list:
            return super().go()
        commands, self.list = self.list, []
        t = 0.
        for cmd in commands:
            self.list.append(cmd)
            d = super().go()
            k = int(cmd['pipe'][0])
            self.times[k] += d
            self.calls[k] += 1
            t += d
        return t


class Maps:
    """Constant step lengths inside a cycle. Keep each projected midpoint;
    use those fields in reverse order for the backward map."""
    def __init__(self, card, q, cell, noise=.25, nu=1.5e-5, sponge=10,
                 cfl=1.45, steps=0, cycle=4, cg=5, last=0, gain=1, linear=0):
        self.c, self.q, self.cell = card, q, cell
        self.n = tuple(int(np.ceil(a/cell/16))*16 for a in q['size'])
        if q.get('ring'):
            self.n = (80,80,100)
        self.N = int(np.prod(self.n))
        self.ng = int(np.prod(self.groups(self.n)))
        assert self.ng <= 65536
        self.cycle = int(cycle)
        assert 1 <= self.cycle <= 6
        self.steps = int(steps) or self.cycle * int(np.ceil(q['fast'] / (24*cell*cfl*self.cycle)))
        assert self.steps > 0 and self.steps % self.cycle == 0
        self.dt = 1/(24*self.steps)
        self.noise, self.nu, self.sponge = q.get('noise', noise), nu, sponge
        self.cg, self.last, self.gain = int(cg), int(last or cg), gain
        assert self.cg > 0 and self.last > 0
        self.linear = bool(linear)
        self.t = self.sent = 0.
        self.b = 0
        self.k = {key: card.kernel('maps', key) for key in
                  'rhs down base up matvec reduceDot direction axpy project seed kick predictor centres trace faces covector dyePass residual restrict3 prolong3 postSmooth'.split()}
        buf = lambda n, dtype='f4': card.buffer(None, int(n), dtype)
        self.rec, self.count, self.sums, self.dots = buf(512, 'u1'), buf(8, 'u4'), buf(self.ng), buf(4)
        vel = lambda: buf(4*self.N)
        self.s = [buf(2*self.N) for _ in range(2)]
        self.tmpDye, self.errDye = buf(2*self.N), buf(2*self.N)
        self.start, self.impulse, self.back, self.forth, self.tmp = [vel() for _ in range(5)]
        self.mid = [vel() for _ in range(self.cycle)]
        self.adv, self.f1, self.f2 = vel(), vel(), vel()
        self.press, self.search, self.ap = (buf(self.N) for _ in range(3))
        self.levels = []
        n = self.n
        for l in range(5):
            size = int(np.prod(n))
            self.levels.append((n, buf(size), buf(size)))
            if min(n) <= 6 or l == 4 or any(a%2 for a in n):
                self.base_tmp = buf(size)
                break
            n = tuple(x//2 for x in n)
        self.write()
        self.run('seed')
        self.c.go()
        self.clipped = 0

    def write(self):
        q, h, dt = self.q, self.cell, self.dt
        lat = lambda v: np.asarray(v, float) * dt/h
        at = lambda v: (np.array(v[:3])-q['low'])/h-.5
        ball = q.get('ball')
        ptrs = [self.count, self.sums, self.dots, self.s[self.b], self.s[1-self.b],
                self.start, self.impulse, self.back, self.forth, self.tmp, self.tmpDye, self.errDye]
        rec = push('12Q28f', *(p.at for p in ptrs),
                   *lat(q['wind']), self.t*10*.55/q['r']*(1 if q['r'] > .1 else .05),
                   *at(q['src']), q['r']/h, *lat(q['v']), float(self.t < q['until']-1e-7),
                   1., q['heat'], float(bool(q['disc'])), q['disc']/h,
                   *((*at(ball), ball[3]/h) if ball else (0,)*4),
                   q.get('cool', .8)**(dt*self.cycle), G/300*dt*dt/h, self.noise, self.nu*dt/h**2,
                   self.sponge, q['ground'], self.cycle, max(4., 2.5*q['fast']*dt/h))
        self.rec.put(np.frombuffer(rec, np.uint8))

    @staticmethod
    def groups(n):
        return tuple((a+b-1)//b for a,b in zip(n, (8,8,4)))

    def run(self, key, *arrays, n=None, v=None, w=None, m=None, out=None,
            mode=0, it=0, dt=0., spare=0):
        n = n or self.n
        g = self.groups(n)
        if key in ('down','restrict3'):
            g = self.groups(tuple(a//2 for a in n))
        if key == 'reduceDot':
            g = (1,1,1)
        ptrs = (*arrays, *((None,)*(4-len(arrays))), v, w, m, out)
        # Split the high-bandwidth transports into short dispatches.
        stripe = g[2]
        if key in ('trace', 'faces', 'covector', 'predictor', 'dyePass', 'centres', 'kick'):
            stripe = max(1, min(stripe, 1400000//(n[0]*n[1]*4)))
        for j in range(0, g[2], stripe):
            const = push('9Q8i2f', self.rec.at, *(p.at if p else 0 for p in ptrs),
                         *n, 4*j, mode, it, self.ng, spare, dt, self.gain)
            self.c.run(self.k[key], (*g[:2], min(stripe, g[2]-j)), const)

    def solve(self, dest, final=False, warm=False):
        p, d, ap = self.press, self.search, self.ap
        _, r, z = self.levels[0]
        self.run('rhs', r, p, v=self.adv, mode=int(warm))
        rounds = self.last if final else self.cg
        for k in range(rounds):
            for (n, a, _), (_, b, _) in zip(self.levels, self.levels[1:]):
                if self.linear:
                    self.run('residual', a, ap, n=n)
                    self.run('restrict3', ap, b, n=n)
                else:
                    self.run('down', a, b, n=n)
            n, a, b = self.levels[-1]
            s = self.base_tmp
            for j in range(25 if self.q.get("ring") else 7):
                self.run('base', a, s, b, n=n, mode=int(j>0))
                b, s = s, b
            for l in reversed(range(len(self.levels)-1)):
                n, a, b = self.levels[l]
                if self.linear:
                    self.run('prolong3', self.levels[l+1][2], ap, a, n=n)
                    self.run('postSmooth', a, ap, b, n=n, mode=int(l==0))
                else:
                    self.run('up', a, self.levels[l+1][2], b, n=n, mode=int(l==0))
            self.run('reduceDot', it=k)
            self.run('direction', z, d, it=k)
            self.run('matvec', d, ap)
            self.run('reduceDot', mode=1)
            self.run('axpy', p, d, r, ap, mode=int(warm or k>0), spare=int(k+1==rounds))
        self.run('project', p, v=self.adv, out=dest, mode=int(final))

    def advance(self):
        mid = self.mid
        self.run('kick')
        for j, dest in enumerate(mid):
            self.run('predictor', v=mid[max(0,j-2)] if j else self.start,
                     w=mid[j-1] if j else self.start, out=self.adv,
                     dt=.5 if not j else 1. if j==1 else 2.)
            self.solve(dest, warm=j>1)
        for j, vel in enumerate(mid):
            self.run('centres', v=mid[-1-j], out=self.f1)
            self.run('centres', v=vel, out=self.f2)
            self.run('trace', v=self.f1, w=self.f2, it=j)
        for mode in range(3):
            self.run('dyePass', mode=mode)
        for mode, (src, flow, dst) in enumerate(((self.impulse,self.back,self.f1),
                                                 (self.f1,self.forth,self.f2),
                                                 (self.f2,self.back,self.adv))):
            self.run('faces', v=src, m=flow)
            self.run('covector', w=mid[-1], m=flow, out=dst, mode=mode)
        self.solve(self.start, final=True)

    def frame(self):
        t = 0.
        self.c.fill(self.count)
        for _ in range(self.steps//self.cycle):
            self.write()
            self.advance()
            t += self.c.go()
            self.t += self.dt*self.cycle
            self.b ^= 1
        c = self.count.get()
        self.sent += int(c[1])*self.cell**3/32768
        self.clipped += int(c[4])
        return t, int(c[0])*1e-6*self.cell/self.dt, int(c[3])

    def total(self):
        return float(self.s[self.b].get()[::2].sum(dtype=np.float64))*self.cell**3

    def check(self):
        """RMS reduction of divergence on the last solved interior, and
        peak fractional volume defect per step. Diagnostics only."""
        def div(a):
            v = a.get().reshape(*self.n[::-1],4)
            return sum(np.diff(v[...,k], axis=2-k)[:self.n[2]-1,:self.n[1]-1,:self.n[0]-1]
                       for k in range(3))
        d = div(self.start)
        before = div(self.adv)
        rms = lambda a: np.sqrt(np.mean(a*a, dtype=np.float64))
        print(f'div RMS relative {rms(d)/max(1e-20,rms(before)):.3g}, max absolute {np.max(np.abs(d)):.4g}')

    def fingerprint(self):
        h = hashlib.sha256()
        for b in (self.start, self.s[self.b]):
            h.update(b.get())
        return h.hexdigest()[:20]


# Regularized Biot-Savart for a unit circular filament. Integrate the 256
# tangents as in ring.py on each MAC component. Reflection in x=y
# supplies the second component.
def init_ring(sim):
    h, (nx,ny,nz) = sim.cell, sim.n
    assert nx==ny
    x = (np.arange(nx)+.5)*h-2
    z = (np.arange(nz)+.5)*h-1
    y = x[None,:,None]
    xx = x[None,None,:]
    zz = z[:,None,None]
    u = np.zeros((nz,ny,nx,4),np.float32)
    d = np.zeros((nz,ny,nx,2),np.float32)
    d[:,:,:,0] = (np.hypot(xx,y)-1)**2+zz**2 < .3**2
    phi = np.arange(256)*np.pi/128
    ax, ay = np.cos(phi), np.sin(phi)
    ux = np.zeros_like(u[:,:,:,0],dtype=np.float64)
    uz = np.zeros_like(ux)
    for i in range(256):
        dx, dy = -ay[i]*np.pi/128, ax[i]*np.pi/128
        rx, ry = xx-ax[i], y-ay[i]
        ux += dy*zz*((rx-h/2)**2+ry**2+zz**2+.15**2)**-1.5
        uz += (dx*ry-dy*rx)*(rx**2+ry**2+(zz-h/2)**2+.15**2)**-1.5
    scale = 5/(4*np.pi)*sim.dt/h
    u[:,:,:,0] = ux*scale
    u[:,:,:,1] = u[:,:,:,0].transpose(0,2,1)
    u[:,:,:,2] = uz*scale
    sim.start.put(u.ravel())
    sim.s[0].put(d.ravel())


def ring_stats(sim):
    nx,ny,nz = sim.n
    h = sim.cell
    v = sim.start.get().reshape(nz,ny,nx,4).astype(np.float64)*(h/sim.dt)
    u = np.stack([.5*(v[...,k]+np.take(v[...,k],np.minimum(np.arange(n)+1,n-1),axis=2-k))
                  for k,n in enumerate(sim.n)],axis=0)
    from ring import numbers
    d = sim.s[sim.b].get().reshape(nz,ny,nx,2)[:,:,:,0]
    stats = numbers(u.transpose(1,2,3,0), d, h, sim.q['low'])
    print(f'{sim.t:.3f}s ring: '+', '.join(f'{k} {v:.7g}' for k,v in stats.items()),flush=True)


if __name__ == '__main__':
    name, cell, seconds, output = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
    o = {k: float(v) for k,v in (a.split('=') for a in sys.argv[5:])}
    folder = os.environ.get('MAPS_OUT', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out'))
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, output)
    if name=='ring':
        assert cell == .05
        q = dict(SCENES['heap'], size=(4,4,5), low=(-2,-2,-1), wind=(0,0,0),
                 until=0, heat=0, fast=5, ground=0, eye=(0,-8,1.5), at=(0,0,1.5), ring=True)
        o['nu'] = 0.
        o.setdefault('sponge', 4)
    else:
        q = dict(SCENES[name])
    q.update({k:o.pop(k) for k in list(o) if k in q})
    width = int(o.pop('width', 640))
    card = Meter()
    sim = Maps(card, q, cell, **o)
    if name=='ring':
        init_ring(sim)
        ring_stats(sim)
    mem = card.memory
    view = Look(card, q, cell, sim.n, size=(width, width*9//16)) if width else None
    print(f'{name}: {sim.n}, {sim.N/1e6:.2f}M, dt={sim.dt:.5g}, {sim.steps} steps/frame, cg={sim.cg}/{sim.last}, {mem/1e6:.1f} MB ({card.memory/1e6:.1f} with look), {card.name}', flush=True)
    shots, spent, began, bad = [], 0., time.time(), 0
    for f in range(int(seconds*24)):
        t, fast, bad = sim.frame()
        spent += t
        if name=='ring' and (f+1) in (12,24,48):
            ring_stats(sim)
        if view:
            shots.append(view.frame(sim.s[sim.b]))
        if f%12 == 11 or f==0:
            print(f'{sim.t:5.2f}s fastest {fast:.4f}m/s, {spent/(f+1)*1e3:.2f}ms/frame, bad {bad}, clipped {sim.clipped}', flush=True)
        if bad or time.time()-began > float(os.environ.get('P3_MOST', 86)):
            break
    print(f'{sim.t:.4f}s: stuff {sim.total():.8g} m3 of {sim.sent:.8g} sent, {spent/sim.t:.3f}s card/s, bad {bad}, clipped {sim.clipped}, {sim.fingerprint()}', flush=True)
    sim.check()
    if EACH:
        print(held(card))
        for (_,key,*_), k in card.kernels.items():
            print(key, card.calls[k], f'{card.times[k]*1e3/(f+1):.3f} ms/frame')
    if view:
        film(path+'.mp4', shots, 24)
        sheet(path+'.jpg', [shots[int(i)] for i in np.linspace(len(shots)/12,len(shots)-1,9)], 3)
        sheet(path+'-seq.jpg', shots[-9:], 3)
