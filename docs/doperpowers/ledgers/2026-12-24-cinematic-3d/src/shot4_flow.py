import numpy as np, shot4_plan as P
d=P.unit(np.random.default_rng(1).normal(size=(6000,3)))
for f in range(0,170,6):
    t=f/24; q=[P.project(d,x) for x in (t,t+1/24)]; e,R,fo=P.axes(t); R2=P.axes(t+1/24)[1]; v=(d@e>1)&(np.abs(q[0][0][:,0]-960)<960)&(np.abs(q[0][0][:,1]-540)<540); g=np.median(np.linalg.norm(q[1][0]-q[0][0],axis=1)[v]); k=P.project(P.track(P.sailed(t)),t)[0]; print("%3d flow %5.1f D %.2f roll %.2f f %.0f ship %.0f,%.0f"%(f,g,np.linalg.norm(e),np.degrees(np.arctan2(R2[:,0]@R[:,1],R2[:,0]@R[:,0])),fo,*k),"#"*int(g))
