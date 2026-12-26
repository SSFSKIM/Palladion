export BOUNCES=1024
for n in tumbler optics specimen whisky gems; do echo "== $n"; rm -rf out/$n/calm; bash src/thrown8.sh $n; done
