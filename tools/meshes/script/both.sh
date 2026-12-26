# both.sh diver cacao: one after the other in one turn of the line; its log, and done.txt when it is over
cd ~/mc/script; for k in "$@"; do echo "== $k"; LINES_=40 ./look.sh $k; done; date > done.txt
