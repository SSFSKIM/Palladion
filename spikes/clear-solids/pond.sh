rm -rf out/pond/t*; $CARD $CS stage/pond 960x540 out/pond thrown:tnone,5-6,kind=none thrown:tstraight,5-6,kind=straight thrown:t128,5-6,kind=cells,cells=128,parts=1 thrown:t256,5-6,kind=cells,cells=256,parts=1 thrown:t512,5-6,kind=cells,cells=512,parts=1 thrown:ttruth,5-6,kind=truth 2>&1 | grep "thrown\|fail\|longest"
$PY -c "import numpy as np,glob; [np.ones(960*540,np.float32).tofile(x[:-3]+'share') for x in glob.glob('out/pond/ttruth/*.f32')]"
$PY src/score.py out/pond 960x540 ttruth tnone tstraight t128 t256 t512
