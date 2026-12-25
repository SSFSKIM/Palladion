"""On a machine with cv2: the painter's 24 strokes and the way the sky's paint runs, as one file for the engine's data."""
import sys, os, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import shot5_paint as PT
sky, th = PT.plate(); np.savez_compressed(sys.argv[1], brush=(PT.brushes() * 255 + .5).astype(np.uint8), th=th.astype(np.float16), detail=PT.detail().astype(np.float16), size=np.array(sky.shape[:2])); print(PT.brushes().shape, th.shape, sky.shape)
