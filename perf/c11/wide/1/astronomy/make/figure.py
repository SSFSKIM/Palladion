"""On the build host: compiles figure.cpp and writes each part as art/<part>.npz's content into out/."""
import subprocess, sys, numpy as np
from pathlib import Path
here=Path(__file__).parent; tmp=Path('/tmp/astronomy-make'); tmp.mkdir(exist_ok=True); out=here.parent/'out'; out.mkdir(exist_ok=True)
subprocess.run(['c++','-O3','-march=native','-ffast-math','-std=c++20',str(here/'figure.cpp'),'-o',str(tmp/'figure'),'-lpthread'],check=True)
subprocess.run(['nice',str(tmp/'figure'),str(tmp),*(sys.argv[1:2] or ['1'])],check=True)
for part in ('face','hair','body','hands','cuffs','upper','camera'):
    b=(tmp/f'{part}.bin').read_bytes(); n,m=np.frombuffer(b[:8],np.uint32); f=np.frombuffer(b[8:8+36*n],np.float32).reshape(n,9); t=np.frombuffer(b[8+36*n:],np.uint32).reshape(m,3)
    np.savez_compressed(out/f'{part}.npz',v=np.round(f[:,:3],4).astype(np.float32),n=np.round(f[:,3:6]*127).astype(np.int8),c=np.round(np.clip(f[:,6:],0,1)*255).astype(np.uint8),f=t)
