export BOUNCES=1024
F="s2:there=12,two=1,variant=-DDULL=1 e12:faces=12,there=12,two=1,variant=-DDULL=1"
echo "== presets"; bash src/forms.sh presets 5 exact ${F%% *}
mkdir -p log/pic; rm -f log/pic/*; $PY src/look.py out/presets 5 960x540 exact s2 > log/pic/presets.png
for n in tumbler gems specimen optics whisky frost clock; do echo "== $n"; f=2-9 i=5; unset STAGE; [ $n = clock ] && f=8-15 i=101 && export STAGE=~/film-light/stage/clock; bash src/forms.sh $n $f exact ${F##* }; bash src/seen.sh $n exact u4 s2 e12 2>&1 | grep " 8 "; $PY src/look.py out/$n $i 960x540 exact s2 > log/pic/$n.png; done
$PY src/score.py out/tumbler 960x540 exact s2; $PY src/score.py out/optics 960x540 exact s2
$PY src/strip.py out/tumbler 960x540 @360,60,220,400,1 exact s2 2>/dev/null > log/pic/m_tumbler.png; $PY src/strip.py out/gems 960x540 @190,135,210,160,1 exact s2 2>/dev/null > log/pic/m_gems.png;  $PY src/strip.py out/whisky 960x540 @300,30,360,470,1 exact s2 2>/dev/null > log/pic/m_whisky.png; $PY src/strip.py out/clock 960x540 @480,320,190,190,1 exact s2 2>/dev/null > log/pic/m_clock.png
