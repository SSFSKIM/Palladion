# look.sh: the scenes as the engine draws them at 960x540, and some by all the light
P=""; for n in linen curtain petals tree shade card mirror front plain desk wall wallw curtain-near curtain-far petals-near petals-far tree-near tree-far shade-near shade-far; do f=0; [ $n = desk ] && f=13; eval "P=\"\$P '$n 960x540 $f has'\""; done
eval bash perf/tools/sheets/one.sh run pics $P
S=${S:-1024} bash perf/tools/sheets/one.sh run pics "linen 960x540 0 all" "curtain 960x540 0 all" "petals 960x540 0 all" "tree 960x540 0 all" "shade 960x540 0 all"
