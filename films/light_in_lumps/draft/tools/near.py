from px import *
from scipy import ndimage as N
A=D/"art"
u8=lambda a:(np.clip(a,0,1)*255+.5).astype(np.uint8)
a=load("m0"); al=np.asarray(Image.open(D/"keys/g_rel2.png"),np.float32)[...,3]/255
Image.fromarray(np.dstack([u8(a),u8(al)])).save(A/"near0.png")
R=(330,440,1030,833.75)
big=np.asarray(Image.fromarray(u8(al)).resize((1536,864),Image.BICUBIC,box=R),np.float32)/255
big=ramp(N.gaussian_filter(big,1.5),.4,.75)
Image.fromarray(np.dstack([u8(load("L1a")),u8(big)])).save(A/"near1.png")
for n,o in (("m1","far0"),("L1b","far1"),("L2a","far2")): Image.open(P/f"{n}.png").convert("RGB").save(A/f"{o}.png")
