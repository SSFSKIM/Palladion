from px import *
def frame(s, g=None):
    r=load("base0"); a=load(s); m=((1-ramp(X,880,1000))*(1-ramp(X,716,726)*ramp(Y,606,616)))[...,None]
    f=r*(1-m)+a*m
    if g:
        k=np.asarray(Image.open(D/"keys"/f"{g}.png"),np.float32)/255; f=f*(1-k[...,3:])+k[...,:3]*k[...,3:]
    return f
if __name__=="__main__":
    f=frame("s_smile","g_rel2"); save("m0",f)
    im=Image.open(P/"m0.png")
    im.crop((240,361,940,755)).resize((1536,864),Image.LANCZOS).save(P/"L1_in.png")
    im.crop((370,524,626,668)).resize((1536,864),Image.LANCZOS).save(P/"L2_in.png")
