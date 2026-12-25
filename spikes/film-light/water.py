"""water.py OUT: a stage (stage.md) of clear solids: a tumbler of water with a metal rod in it, three drops, on a checked cloth before coloured boxes; a window to the left and a small warm lamp. Centimetres.
Where two clear things touch, the face between them is one surface with their indices' ratio (water in glass: 1.333 / 1.5), its normals out of the inner one."""
import sys
import numpy as np
from staged import arc, bodies, body, box, lamp, lathe, line, pi, write
# the cloth
g = np.linspace(-30, 30, 901); x, y = np.meshgrid(g, g, indexing="ij"); far = np.clip((np.hypot(x, y)-7)/8, 0, 1); z = far*(.25*np.sin(x*.55+.8*np.sin(y*.21))*np.sin(y*.33+1.1)+.08*np.sin(1.7*x+y))
z -= .02; dx, dy = np.gradient(z, g, g); j = np.arange(x.size).reshape(x.shape)
band = lambda u: np.where(np.floor(u/1.2).astype(int) % 2 == 0, 1., 0.); w = (band(x)+band(y))[..., None]/2; thread = .93+.07*np.sin(x*2*pi/.2)[..., None]*np.sin(y*2*pi/.2)[..., None]
colour = ((1-w)*np.array([.86, .84, .78])+w*np.array([.05, .13, .36]))*thread
body("cloth", np.stack([x, y, z], -1).reshape(-1, 3), np.stack([-dx, -dy, np.ones_like(z)], -1).reshape(-1, 3), np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1), colour.reshape(-1, 3), rough=.9)
body("table", *box((-90, -60, -4), (90, 60, -.6)), base=(.24, .13, .07), rough=.45)
body("wall", *box((-120, 60, -10), (120, 62, 90)), base=(.52, .47, .4), rough=1)
for k, (c, h) in enumerate(zip([(.55, .06, .05), (.7, .42, .08), (.08, .25, .16), (.75, .7, .6), (.07, .1, .3)], [17, 14.5, 18.5, 15.5, 16.5])): body(f"book{k}", *box((-9+3.7*k, 17, -.02), (-9+3.7*k+3.4, 28, h)), base=c, rough=.55)
# the tumbler: outside, over the rim, down to the water; then the face between glass and water; then the water's top
R = lambda h: 3.0+.6*h/11; wall, level, floor = .25, 7.6, 1.1; inner = lambda h: R(h)-wall
rim = arc((R(11)-wall/2, 11), wall/2, 0, pi)
glass = dict(clear=1, ior=1.5, rough=.02)
body("glass", *lathe([line((0, .02), (R(0)-.3, .02)), arc((R(0)-.3, .32), .3, -pi/2, 0), line((R(.32), .32), (R(11), 11)), rim, line((inner(11), 11), (inner(level), level))]), **glass)
body("glass-water", *lathe([line((0, floor), (inner(floor)-.4, floor)), arc((inner(floor)-.4, floor+.4), .4, -pi/2, 0), line((inner(floor+.4), floor+.4), (inner(level), level))]), clear=1, ior=1.333/1.5, rough=.02, absorbs=(.012, .004, .002))
body("water", *lathe([[(inner(level), level), (inner(level)-.02, level-.05), (inner(level)-.08, level-.1), (inner(level)-.2, level-.13), (inner(level)-.5, level-.14), (1.5, level-.14), (0, level-.14)]]), clear=1, ior=1.333, rough=.02, absorbs=(.012, .004, .002))
# a rod that leans in it
a, b = np.array([-2.0, .4, 1.5]), np.array([3.0, .4, 11.]); d = (b-a)/np.linalg.norm(b-a); L = 15.
u = np.cross(d, [0, 1, 0]); u /= np.linalg.norm(u); v = np.cross(d, u)
p, n, i = lathe([line((0, 0), (.18, 0), 4), line((.18, 0), (.18, L), 40), line((.18, L), (0, L), 4)], 64); turn = np.stack([u, v, d], 1); body("rod", p@turn.T+a, n@turn.T, i, base=(.95, .72, .5), metal=1, rough=.22)
for k, (cx, cy, r, h) in enumerate([(-5.6, -4.2, 1.1, .42), (-4.0, -6.2, .55, .3), (5.9, -3.4, .8, .36)]):
    S = (r*r+h*h)/(2*h); t = np.arcsin(r/S); p, n, i = lathe([np.stack([S*np.sin(np.linspace(t, 0, 40)), S*np.cos(np.linspace(t, 0, 40))-S+h+.02], 1), line((0, .02), (r, .02), 8)], 128); body(f"drop{k}", p+[cx, cy, 0], n, i, clear=1, ior=1.333, rough=.02)

write(sys.argv[1], [lamp((-52, -12, 34), (0, 0, 6), 44, 52, (4.2, 4.6, 5.2)), lamp((34, 6, 46), (0, 0, 4), 5, 5, (120, 82, 46))], [.16, .19, .24, 0, .16, .17, .19, 0, .05, .045, .04, 0, .1, .1, .1, 1]+[0]*8,
      lambda t: ((33*np.sin(-.12+.011*t), -33*np.cos(-.12+.011*t), 15.5+.05*t), (0, 0, 5.2), .5, .7, 31.5, 1.))
