"""The acting of shot 2 as numbers: a table of controls for each frame. World: 1 unit = 1 m, the bench top is z = 0, she leans
over it from +Y towards -Y; her right hand is at -X (the picture's left).

  0-40   she has held her breath already; the tool creeps to the rim of the balance
  40     the push; the hand springs back and freezes
  44-105 nothing. eyes to the wheels, back; doubt comes into the brows; she looks away
  106    it ticks. she hears it (lids, stillness), then the eyes go, the brows, a breath, the head, the smile"""
from kit import *
from shot2_rain import fingers, frame
FLICK, TICK = 40, 106
C = A([-.085, -.515, 0.])                                  # the clock on the bench
def ease(kind, t):
    if kind == "o": return 1 - (1 - t) ** 3               # leaves at once, arrives softly
    if kind == "i": return t ** 2.4
    if kind == "l": return t
    if kind == "b": return 1 - math.exp(-5.5 * t) * math.cos(7.5 * t) * (1 - t)      # goes past and settles
    return t * t * t * (t * (6 * t - 15) + 10) if kind == "S" else t * t * (3 - 2 * t)
def K(f, *keys):
    "a track: (frame, value[, how the move that ends here goes]); between two keys of one value it holds"
    if f <= keys[0][0]: return A(keys[0][1], float) if hasattr(keys[0][1], "__len__") else float(keys[0][1])
    for a, b in zip(keys, keys[1:]):
        if f <= b[0]:
            t = ease(b[2] if len(b) > 2 else "s", (f - a[0]) / (b[0] - a[0])); x, y = A(a[1], float), A(b[1], float); r = x + (y - x) * t; return r if r.ndim else float(r)
    v = keys[-1][1]; return A(v, float) if hasattr(v, "__len__") else float(v)
def blink(f, at, close=2., hold=1., open_=4., deep=1.):
    x = f - at
    if x < 0 or x > close + hold + open_: return 0.
    return deep * (ease("s", x / close) if x < close else 1. if x < close + hold else 1 - ease("o", (x - close - hold) / open_))

# -- the clock's own motion ---------------------------------------------------------------------
PERIOD = .74
def swing(f):
    "the balance's angle in degrees"
    t = (f - FLICK) / FPS
    if f <= FLICK: return 24. * K(f, (0, 0), (30, 0), (40, 0))
    dead = 46 * math.exp(-t * 1.35) * math.sin(2 * math.pi * t / .95) * (1 if t < 3.5 else 0) if f < TICK else 0.
    u = (f - TICK) / FPS; live = 0. if u <= 0 else 205 * smooth(0, 1.5, u + .35) * math.sin(2 * math.pi * u / PERIOD)
    return dead + live
FPS = 24

# -- the hands ----------------------------------------------------------------------------------
PINCH = dict(thumb=((.207, .65, .099), (.341, 0, 0), (.64, 0, 0)), index=(.552, .683, .527, 0), middle=(.66, .78, .42, .0), ring=(.62, .72, .4, -.04), pinky=(.52, .62, .35, -.12))
PIN, AX = Vector((-.070, .083, .0235)), Vector((-.91, .38, -.16)).normalized(); REACH = .058     # in the hand's frame: where the pads meet, where the tool points, how far its tip is
def mixf(a, b, t):
    r = {}
    for k in a: r[k] = tuple(tuple(lerp(p, q, t) for p, q in zip(x, y)) if hasattr(x, "__len__") else lerp(x, y, t) for x, y in zip(a[k], b[k]))
    return r

KEYS = (0, 40, 47, 84, 114, 130, 174, 216)
def plain(R, f):
    "the same poses without an animator: everything leaves and arrives together, nothing leads, nothing lives"
    a = max(k for k in KEYS if k <= max(f, 0)); b = min([k for k in KEYS if k > a] or [a]); p, q = act(R, a, "still"), act(R, b, "still"); t = smooth(a, b, f) if b > a else 0.; r = {}
    for k in {**p, **q}:
        n_ = isinstance(k, tuple); x, y = p.get(k), q.get(k); x = (A(y) * 0 if n_ else 0.) if x is None else x; y = (A(x) * 0 if n_ else 0.) if y is None else y
        if n_ and "quat" in k[1]: x, y = A(x), A(y); y = -y if x @ y < 0 else y; z = x + (y - x) * t; r[k] = tuple(z / np.linalg.norm(z))
        elif n_ or hasattr(x, "__len__"): r[k] = tuple(A(x) + (A(y) - A(x)) * t)
        else: r[k] = lerp(x, y, t)
    return r
def act(R, f, v=None):
    if v is not None and v != "still" and not v.on("acting"): return plain(R, f)
    living = v != "still"; n = (lambda s, sp, a: a * noise1(f / 24 * sp + s * 17.3, s)) if living else (lambda s, sp, a: 0.)
    d = {}
    def add(k, x):
        if isinstance(k, tuple): d[k] = tuple(A(d.get(k, np.zeros(len(x)))) + A(x, float))
        else: d[k] = d.get(k, 0.) + x
    # breath: 1 is full. held high, let out by a third in the doubt, a quick sip at the tick, a long letting go
    br = K(f, (0, .92), (52, .95), (62, .95), (84, .45), (106, .42), (118, .42), (127, 1.12, "o"), (140, 1.1), (182, .05), (196, .42), (216, .1)) + n(1, .7, .02)
    add(("MSTR-Pelvis_Parent", "location"), (.055, -.10, -.29)); add(("MSTR-Pelvis_Parent", "rotation_euler"), (.98 + n(2, .25, .004), 0, .0))
    lean = K(f, (0, .0), (38, .035), (46, .02, "o"), (70, .02), (98, -.05), (116, -.05), (140, .05), (160, .03), (216, .02))
    add(("MSTR-Chest_Parent", "rotation_euler"), (.30 + lean - .03 * br, K(f, (0, .05), (216, .06)), .06 + n(3, .3, .005))); add(("MSTR-Chest_Parent", "location"), (0, .012 * br, .006 * br))
    for s, w in (("L", 1), ("R", -1)): add(("MSTR-Clavicle." + s, "rotation_euler"), (0, 0, w * .10 * (br - .3) + (0 if s == "L" else -.05)))
    # head: x nods (+ down), y turns, z tilts
    nod = K(f, (0, -.40), (38, -.37), (45, -.40, "o"), (66, -.40), (74, -.39), (98, -.46), (112, -.46), (116, -.475), (131, -.38), (150, -.36), (178, -.40), (216, -.39))
    nod += .009 * smooth(158, 176, f) * math.sin(2 * math.pi * (f - TICK) / FPS / PERIOD * .5 - .9) if living else 0.      # she goes with the beat, hardly
    turn = K(f, (0, -.30), (62, -.30), (72, -.25), (84, -.27), (99, -.08), (115, -.09), (130, -.30), (152, -.22), (216, -.20))
    tilt = K(f, (0, .10), (40, .12), (62, .12), (96, .03), (117, .03), (131, .10), (150, .30), (200, .27), (216, .28))
    add(("FK-Neck", "rotation_euler"), (-.36 + nod * .15, turn * .3, tilt * .35)); add(("FK-Head", "rotation_euler"), (nod - .10 + n(4, .5, .006), turn * .8 + n(5, .4, .006), tilt * .7 + n(6, .35, .005)))
    # eyes
    B, WH, OFF = C + A([.0, .0, .115]), C + A([-.035, -.02, .10]), C + A([.20, -.08, .07])
    g = K(f, (0, B), (62, B), (64, WH, "o"), (75, WH), (78, B, "o"), (91, B), (94, OFF, "o"), (112, OFF), (115, B, "o"), (163, B), (165.5, B + A([-.02, 0, -.01]), "o"), (181, B + A([-.02, 0, -.01])), (183, B, "o"), (216, B))
    for i, (a, x, z) in enumerate(((14, .006, 0), (27, -.004, .003), (53, .007, -.002), (69, .006, .0), (86, -.006, .002), (101, .005, .003), (122, -.006, .002), (131, .004, -.002), (146, -.003, .003), (172, .005, 0), (195, -.005, .002))):
        w = (smooth(a, a + 1.5, f) - smooth(a + 9, a + 10.5, f)) if living else 0; g = g + A([x, 0, z]) * w
    t = R.rig.matrix_world.inverted() @ Vector(g) - Vector((0, -.767, 1.47)); add(("TGT-Eyes", "location"), (t.y, t.z, t.x)); conv = .30
    for s, w in (("L", -1), ("R", 1)): add(("TGT-Eye." + s, "location"), (0, 0, w * .047 * conv))
    # lids: they follow the gaze down; wide at the tick; the lower ones rise with the smile
    look_down = .13 + K(f, (0, 0), (91, 0), (94, .07), (112, .07), (115, 0), (216, 0)); wide = K(f, (0, .05), (34, .05), (41, .12, "o"), (60, .08), (90, .0), (106, .0), (109, .035, "o"), (115, .04), (124, .125, "o"), (140, .11), (166, .08), (216, .08))
    bl = blink(f, 61.5) + blink(f, 91.5, 2, 1, 4) + blink(f, 154, 3, 1.5, 6) + blink(f, 197, 2.5, 1, 5) if living else 0.
    add("lid_up", (look_down - wide) * (1 - bl) + .60 * bl); jl = K(f, (0, .14), (41, .16), (60, .10), (95, .10), (112, .02), (134, .03), (166, .26), (216, .24)); add("lid_low", jl * (1 - .4 * bl) + .05 * bl)
    # brows: drawn together at work; the inner ends lift in doubt; both up at the tick; soft after
    work = K(f, (0, .8), (44, .9), (66, .8), (86, .35), (114, .25), (124, 0., "o"), (216, 0.)); doubt = K(f, (0, 0), (64, 0), (88, 1.), (114, .95), (127, .3), (150, .25), (216, .3)); up = K(f, (0, 0), (115, 0), (118, .06), (128, 1., "o"), (142, .92), (174, .34), (216, .36))
    add("brow_up", -.13 * work + .10 * doubt + .36 * up); add("brow_out.L", -.42 * work - .20 * doubt); add("brow_out.R", -.50 * work - .22 * doubt); add("brow_turn", -.10 * work + .30 * doubt + .04 * up); add("brow_up.L", .06 * doubt + .05 * up)
    add("ring_up", .10 * up); add("ring_low", .5 * jl)
    # mouth: pressed and pulled aside at work, slack in doubt, a parted breath, one corner, then the other
    press = K(f, (0, 1.), (44, 1.1), (68, .75), (88, .2), (106, .1), (112, 0), (216, 0)); part = K(f, (0, 0), (74, 0), (92, .22), (106, .16), (118, .18), (127, .95, "o"), (139, .85), (162, .32), (186, .16), (216, .18)); down = K(f, (0, .1), (66, .1), (92, .55), (110, .5), (124, 0), (216, 0))
    sl = K(f, (0, 0), (130, 0), (152, .62), (174, 1.0), (216, .92)); sr = K(f, (0, 0), (139, 0), (162, .46), (182, .80), (216, .74))
    add("roll_top", -.32 * press); add("roll_low", -.34 * press); add("mouth_side", .35 * press); add("jaw", .26 * part * (1 - .6 * sl) + .02 * (sl + sr)); add("corner_in", .10 * press + .20 * part * (1 - sl)); add("lip_top", -.10 * part); add("lip_low", .12 * part)
    add("corner_up.L", .50 * sl - .20 * down); add("corner_up.R", .50 * sr - .24 * down); add("corner_wide.L", .30 * sl + .05 * press); add("corner_wide.R", .30 * sr); add("cheek_out.L", .55 * sl); add("cheek_out.R", .5 * sr); add("cheek_in.L", .5 * sl); add("cheek_in.R", .45 * sr); add("nose", .2 * (br - .5) * .5)
    # right hand with the tool: its tip is what is keyed
    rim = C + A([.034, .012, .117]); hover = rim + A([.012, .004, .030])
    tip = K(f, (0, rim + A([.008, .006, .012])), (30, rim + A([.0045, .002, .0015])), (36, rim + A([.004, .002, .0008])), (FLICK, rim + A([-.005, -.004, .0008]), "i"), (47, hover, "o"), (100, hover + A([0, 0, -.004])), (117, hover + A([0, 0, -.004])), (127, hover + A([-.004, .004, .005])), (130, hover + A([-.005, .004, .005])), (148, hover + A([-.050, .020, .0])), (178, hover + A([-.056, .022, -.010])), (216, hover + A([-.056, .022, -.011])))
    tip = tip + A([n(7, 5.5, .0006), n(8, 4.7, .0005), n(9, 6.1, .0005)]) * K(f, (0, 1.), (40, 1.), (44, .4), (216, .4)) + A([n(10, .6, .002), n(11, .5, .002), n(12, .55, .002)]) * K(f, (0, 0), (40, 0), (60, 1), (216, 1))
    dr = Vector(K(f, (0, (.66, -.30, -.60)), (40, (.68, -.30, -.58)), (48, (.60, -.28, -.66)), (118, (.60, -.28, -.66)), (142, (.80, -.32, -.46)), (216, (.80, -.32, -.45)))).normalized()
    Rw = frame(dr, (1., -.42, .10)) @ frame(AX, (0, 1, 0)).transposed(); tl = PIN + AX * REACH; wrist = Vector(tip) - Rw @ tl
    d |= R.hand("R", tuple(wrist), tuple(Rw @ Vector((0, 1, 0))), tuple(Rw @ Vector((-1, 0, 0))))
    loose = K(f, (0, 0), (41, 0), (47, .30, "o"), (108, .22), (150, .25), (184, .5), (216, .5)); q = mixf(PINCH, dict(PINCH, middle=(.40, .60, .34, 0), ring=(.34, .52, .30, -.06), pinky=(.24, .42, .24, -.16)), loose * 1.6); d |= fingers("R", **q)
    # left hand lies on the bench by the clock: weight in the fingertips, then they let go, the little finger first
    lp = K(f, (0, 0), (216, 0)); lw = Vector((.215, -.355, .040)); rel = [K(f, (0, 0), (a, 0), (a + 16, 1.), (216, 1.)) for a in (168, 162, 157, 152)]; tense = K(f, (0, 1), (60, 1.), (96, .8), (112, .8), (118, 1.25, "o"), (145, 1.2), (175, .7), (216, .7))
    d |= R.hand("L", tuple(lw + Vector((0, 0, .003 * tense))), (-.62, -.75, -.16), (.10, -.1, -1)); fl = lambda i: (.30 + .16 * tense - .17 * rel[i], .42 + .16 * tense - .22 * rel[i], .18 + .1 * tense - .1 * rel[i], (-.10, 0, .05, .12)[i])
    d |= fingers("L", thumb=((.10, 0, .12), (.18, 0, 0), (.15, 0, 0)), index=fl(0), middle=fl(1), ring=fl(2), pinky=fl(3))
    return d
