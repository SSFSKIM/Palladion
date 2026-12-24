from build import *; import c_scenes as C, sys
print(json.dumps(build(getattr(C,sys.argv[1])(),[20])[0].get("world"))[:1500])
