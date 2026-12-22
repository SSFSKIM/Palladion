import sys; sys.path.insert(0,'tool'); import build
build.build("svt-min1","svt",[(500,1),(501,2),(502,1)],None)
build.build("svt-min3","svt",[(500,1),(501,1),(502,4),(503,1),(504,1)],None)
ra=list(build.ENC["svt"][1]); ra[-1]="lp=4"; build.ENC["svtra"]=("av1",ra)
build.encode("svtra",list(range(0,60)),"tmp/ra.ivf"); build.mux("av1","tmp/ra.ivf","files/svtra-real.ctl.mp4")
