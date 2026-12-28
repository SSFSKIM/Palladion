F="pld-sky-frames pld-sky-times pld-ir"; [ -d cpp/render/clear ] && F="pld_render_clear_gpu_test pld-clear-frames pld-clear-times pld-source-warm pld-exact-frame $F"
R=$PWD; mkdir -p cs-few; (cd cs-out/bin && tar cf - $F *.so* | zstd -T8 -9 -q > $R/cs-few/few.tzst); ls -la cs-few
S=$R/cs-packs; X=$R/cs-x; mkdir -p $S $X; SCENES="noon church_window street_lamps classroom found" P=5 bash cs-scenes/cs-packex.sh $R $X; mv $X/*.pldn $S/
if [ -d cpp/render/clear ]; then
export PLD_ROOT=$R PYTHONPATH=$R/python PALLADION_PLD_IR=$R/cs-out/bin/pld-ir
zstd -dqc cs-scenes/stage.tzst | tar xf - -C $X
b() { [ -s $X/m.wire ] && cs-out/bin/pld-ir build $X/m.wire -o $S/$1.pldn 2>&1 | cut -c1-200; : > $X/m.wire; }
(cd examples/clear_tumbler && $R/tools/env python3 -c "
import scene
open('$X/m.wire','wb').write(scene.build().to_wire(for_build=True))"); b clear_tumbler
(cd cs-scenes && $R/tools/env python3 -c "
import all_scene
open('$X/m.wire','wb').write(all_scene.build().to_wire(for_build=True))"); b all
for n in tumbler whisky gems; do z=1.55; [ $n = gems ] && z=1.6; tools/env python3 cpp/render/clear/tests/stage_scene.py $X/cs-stage/$n 6 $X/m.wire $z 4; b $n-moves; done
for n in tumbler whisky gems optics frost specimen; do tools/env python3 cpp/render/clear/tests/stage_scene.py $X/cs-stage/$n 6 $X/m.wire; b $n; done
fi
ls -la $S; (cd $S && tar cf - . | zstd -T8 -9 -q) > cs-few/packs.tzst; ls -la cs-few
