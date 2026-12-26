"""tilelists.py IN OUT: from lists by place to lists by tile of 8 x 8 of the view: u32 count, then for each tile column | row << 16 and a mask, a bit a lamp of the scene, 512 the sky."""
import sys,os,json
import numpy as np
src,dst=sys.argv[1:3];os.makedirs(dst,exist_ok=True)
for j in sorted(f for f in os.listdir(src) if f.endswith(".json")):
    m=json.load(open(f"{src}/{j}"));n=j[:-5]
    for v,w in enumerate(m["views"]):
        a=np.fromfile(f"{src}/{n}-v{v}.list","<u4")[1:].reshape(-1,2);cols=(w["width"]+7)//8
        t=((a[:,0]>>16)//8)*cols+(a[:,0]&65535)//8;part=a[:,1]>>4&255
        mask=np.zeros(cols*((w["height"]+7)//8),np.uint32);np.bitwise_or.at(mask,t,np.where(part==255,512,np.uint32(1)<<np.minimum(part,31).astype(np.uint32)).astype(np.uint32))
        k=np.flatnonzero(mask);o=np.empty(1+2*len(k),"<u4");o[0]=len(k);o[1::2]=(k%cols)|(k//cols)<<16;o[2::2]=mask[k];o.tofile(f"{dst}/{n}-v{v}.tiles")
        w["tiles"]=int(len(k));w["of"]=int(len(mask));w["by_part"]={str(b):int((mask>>b&1).sum()) for b in range(10) if (mask>>b&1).any()};w.pop("entries",None)
    json.dump(m,open(f"{dst}/{n}.json","w"))
    print(n,[(w["tiles"],w["of"],w["by_part"]) for w in m["views"]])
