# last.sh LOG FRAME...: one view with right edges, with and without rays where nothing shows, beside today's two views and two with right edges
log=$1; shift; cd ~/3d-rays
export ARMS="look:wa4,2,4,4,0,line look:wN4,1,4,0,0,three+ look:wN64,1,64,0,0,three+ look:wR64,1,64,0,4,three+ look:wa64,2,64,64,0,line look:wE64,2,64,64,0,exact+" ONLY=8,8v,1v,wa4,wN4,wN64,wR64,wa64,wE64
bash views-cpu.sh "$@" > $log 2>&1
