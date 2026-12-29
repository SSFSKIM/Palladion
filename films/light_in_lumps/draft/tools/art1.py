"""art/ for the smithy."""
from keys import *
from concurrent.futures import ProcessPoolExecutor as Pool
import json
SMITH = ("s_up s_mid s_hit s_reb s_look i_look_lay s_lay i_lay_rag s_rag i_rag_w1 s_w1 i_w1_w2 s_w2 i_w2_w3 s_w3 i_w3_w4 s_w4 i_w4_w5 s_w5 i_w5_see "
         "s_see s_see2 s_see3 i_see_sd s_sd i_sd_down s_down s_dl i_dl_laugh s_laugh s_laugh2 i_laugh_smile s_smile base0").split()
GIRL = ("g_yard g_yard2 g_w1 j_w1_b g_w1b j_b_c g_w1c j_c_2 g_w2 j_2_2b g_w2b j_2b_k g_kneel j_k_pl g_plunge j_pl_pl2 g_pl2 j_pl2_r1 j_pl2_r1b "
        "g_rel1 j_r1_r2 g_rel2 g_up g_stand2").split()
CLOSE = "c1 c_1_12 c12 c_12_2 c2 c_2_23 c23 c_23_3 c3 c_blink".split()
WET = "j_k_pl g_plunge j_pl_pl2 g_pl2 j_pl2_r1 j_pl2_r1b g_rel1 j_r1_r2 g_rel2 g_up".split()
def girl(g):
    pail = ramp(X, 722, 730)*(1-ramp(X, 1046, 1052))*ramp(Y, 612, 618)
    if g.startswith("g_yard"):          # small and far: by her colours; the second step is the first one turned over
        a = load("g_yard")
        r = a[..., 0]-a[..., 1]
        box = (X > 1298) & (X < 1395) & (Y > 368) & (Y < 578)
        m = N.binary_opening(N.binary_closing(box & (r > np.where(Y > 536, .24, .105)), iterations=2), iterations=1)
        lab, n = N.label(m); size = N.sum_labels(m, lab, range(n+1)); m = N.binary_fill_holes(lab == size[1:].argmax()+1)
        al = np.clip(N.gaussian_filter(m.astype(np.float32), .8)*1.3-.15, 0, 1)
        if g == "g_yard2":
            c = 1346; a, al = a.copy(), al.copy()
            a[:, c-60:c+61] = a[:, c-60:c+61][:, ::-1]; al[:, c-60:c+61] = al[:, c-60:c+61][:, ::-1]
        return a, al
    wet = g in WET
    reg = np.maximum(ramp(X, 800, 830), pail if wet else 0)*(1-(0 if wet else pail))
    if "pl" in g and "r1" not in g: reg = np.maximum(reg, ramp(X, 670, 700)*ramp(Y, 470, 500))
    a, al = key(g, "base0", region=reg)
    walk = g in "j_w1_b g_w1b j_b_c g_w1c j_c_2 g_w2 j_2_2b g_w2b j_2b_k".split()
    if walk or g == "g_kneel":          # and on the wall before her only skin and hair, no darker scraps
        e = 1085 if walk else 985
        bright = ramp((N.gaussian_filter(a, (.7, .7, 0))-N.gaussian_filter(load("base0"), (.7, .7, 0))).max(2), .03, .10)
        zone = (1-ramp(X, e-20, e))*(1-ramp(Y, 500, 540)); al = al*(1-zone)+al*bright*zone
    if "pl" in g:                       # left of her only what is brighter than the room: the drops, not scraps of wall
        drops = ramp((N.gaussian_filter(a, (.7, .7, 0))-N.gaussian_filter(load("base0"), (.7, .7, 0))).max(2), .10, .24)
        zone = (1-ramp(X, 762, 790))*(1-ramp(Y, 612, 620)); al = al*(1-zone)+al*drops*zone
    if wet: al = np.maximum(al, pail*((((X-887)/166)**2+((Y-660)/52)**2 < 1) | (Y > 655) & (np.abs(X-890) < 158-(Y-655)*.18)))
    return a, al
if __name__ == "__main__":
    base = load("base0")
    with Pool(24) as pool: G = list(pool.map(girl, GIRL))
    m = (1-ramp(X, 880, 1000))*(1-ramp(X, 716, 726)*ramp(Y, 606, 616))   # where his drawing counts and not the room
    atlas([np.dstack([u8(load(s)), u8(m)])[:, :1024] for s in SMITH], 8, "smith.png")
    atlas([np.dstack([u8(a), u8(al)])[:, 640:1536] for a, al in G], 8, "girl.png")
    atlas([u8(load(n)) for n in CLOSE]+[u8(load("c1"))]*2, 4, "medium.png")
    write(D/"art/room.png", base)
    (OUT/"art/names1.json").write_text(json.dumps(dict(smith=SMITH, girl=GIRL, close=CLOSE)))
    i, d = (N.gaussian_filter(lin(load(n)).max(2), 5) for n in ("plate_iron", "plate_day"))
    share = i/(i+d+1e-3)
    q = [(1172, 112), (1454, 66), (1463, 694), (1181, 670)]; door = np.ones_like(X)
    for (x0, y0), (x1, y1) in zip(q, q[1:]+q[:1]):
        door *= np.clip(((x1-x0)*(Y-y0)-(y1-y0)*(X-x0))/np.hypot(x1-x0, y1-y0)+.5, 0, 1)
    door = N.gaussian_filter(door, 1.)
    hearth = ramp(-np.hypot((X-55)/75, (Y-440)/60), -1, -.45)*ramp(base[..., 0]-base[..., 2], .25, .6)
    write(D/"art/light.png", np.dstack([share*(1-door), door, N.gaussian_filter(hearth, 1.5)]))
    wall([small(green(a, al), 4) for a, al in G], 6, "keys1")
