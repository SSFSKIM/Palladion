from glow import *
s = scenes.SCENES["stream"]()
w = World(s).at(1.55)
w.cells_make(0, 2, -1)
for y, x in ((60, 150), (40, 350), (255, 250), (100, 60)):
    q = np.ascontiguousarray(w.s[y:y+1, x:x+1])
    print(q["at"], q["n"])
    L.cells_tell(w.w, P(q), ctypes.byref(w.set(open=.1, corners=.35)))
