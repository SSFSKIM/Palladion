import sys; from build import *; sys.path.insert(0,"/home/ubuntu/c1/c4-camera-words/python/palladion/core/tests")
from palladion.core.tests.test_world_layers import scene
s=scene(); d=tempfile.mkdtemp(); open(d+"/s.wire","wb").write(s.to_wire())
print(subprocess.run([os.environ["PALLADION_PLD_IR"],"build",d+"/s.wire","-o",d+"/s.pldn"]))
f=json.loads(subprocess.run([os.environ["PALLADION_PLD_IR"],"snapshot",d+"/s.pldn","--frame","20"],capture_output=True,text=True).stdout)
show(f); print(json.dumps(f["overlay"]["steps"])[:3000])
