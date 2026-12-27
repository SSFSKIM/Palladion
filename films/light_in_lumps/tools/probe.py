import importlib,sys,os
for m in "numpy scipy cv2 PIL skimage torch onnxruntime imageio".split():
    try: M=importlib.import_module(m); print(m,getattr(M,"__version__","ok"))
    except Exception as e: print(m,"no",e)
print(sys.version, os.cpu_count()); os.system("free -g | head -2; which ffmpeg convert; python3 -m pip --version")
