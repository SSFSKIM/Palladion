# scratch_sign.py WHICH: a trial. The lit view shows a sign in place of its light: 1 how far near things shut a place in; 2 how much the
# measured light's places differ there, over their mean; 3 the share of a surface's light that comes other than from lamps
import sys
w=int(sys.argv[1]); p='shaders/view3d/lamps_of.slang'; s=open(p).read()
def one(a,b):
    global s
    assert s.count(a)==1,(s.count(a),a[:80]); s=s.replace(a,b)
one('#include "around_light.slang"\n','#include "around_light.slang"\nstatic float tNear = 0.0, tSpread = 0.0, tRound = 0.0;\n')
one("    float3 lacks = 0.0;\n","    float3 lacks = 0.0;\n    float squares = 0.0;\n")
i=s.index("all += w, red += w * f.red"); s=s[:i]+"squares += w * pow(lightLuminance(float3(f.red.x, f.green.x, f.blue.x)), 2.0), "+s[i:]
i=s.index("    const float3 a = float3(red.x, green.x, blue.x)"); s=s[:i]+"    { const float m = lightLuminance(float3(red.x, green.x, blue.x)) / max(all, 1e-20); tSpread = sqrt(max(squares / max(all, 1e-20) - m * m, 0.0)) / max(m, 1e-9); }\n"+s[i:]
one("    const float3 even = max(c->overhead.rgb * part.x","    tNear = 1.0 - part.w;\n    const float3 even = max(c->overhead.rgb * part.x")
one("    if (!round) light += evenLight(s, lobe, env * open).total();\n","    if (!round) light += evenLight(s, lobe, env * open).total();\n    tRound = lightLuminance(max(light - s.emitted, 0.0));\n")
a="    }\n    return light;\n}"; i=s.rindex(a); assert i>s.index("tRound = lightLuminance")
s=s[:i]+"    }\n    return float3(%s);\n}"%{1:"tNear",2:"min(tSpread, 2.0) * .5",3:"tRound / max(lightLuminance(max(light - s.emitted, 0.0)), 1e-9)"}[w]+s[i+len(a):]
open(p,'w').write(s)
