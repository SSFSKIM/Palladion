# near_table.py: what is left of the gain with a41's rays. Error against all the light on the tiles that whole paths (256 ways) moved by over 8 codes; and over the whole picture
import os,numpy as np
from PIL import Image
S=16; R='/tmp/kl_count/'
L=lambda p: np.asarray(Image.open(p)).astype(float)
t=lambda a: a[:a.shape[0]//S*S,:a.shape[1]//S*S].reshape(a.shape[0]//S,S,a.shape[1]//S,S,3).mean((1,3))
for x in ('classroom.293','classroom.60','diorama.100','music.130','drawn_and_strange.20'):
    d=f'{R}near/{x}'; pA,pT,pF=(L(f'{R}count/{x}/{a}.ppm') for a in ('all','today','fresh')); A,T,F=map(t,(pA,pT,pF))
    e=lambda q: np.sqrt(((q-A)**2).mean(2)); big=abs(T-F).max(2)>8; t0,f0=e(T)[big].mean(),e(F)[big].mean()
    print(f'{x}: {100*big.mean():.1f} % of the tiles')
    arms=[('today',pT),('whole paths 256',pF)]+[(a,L(f'{d}/{a}.ppm')) for a in ('16.o16','64.o16','256.o16','1024.alone.o256','read.16','read.64','read.256','read.1024.alone','wide.16','wide.64','wide.256','near2.16','near2.64','near2.256','near3b.64','near3b.256','near4.64','near4n.64','near4.256','near5.16','near5.64','near5f.64','near5.256','near7.16','near7.64','near7.256','near8f.16','near8f.64','near8f.256','near9.16','near9.64','near9.256') if os.path.exists(f'{d}/{a}.ppm')]
    for n,p in arms:
        q=t(p); m=e(q); worse=(m>e(T)+3).mean()
        print('   %-18s there %5.1f, %4.0f %% of the gain left | whole picture %5.2f tiles, %5.2f pixels | tiles made worse by over 3: %4.1f %%'%(n,m[big].mean(),100*(t0-m[big].mean())/(t0-f0),np.sqrt(((q-A)**2).mean()),np.sqrt(((p-pA)**2).mean()),100*worse))
