"""What of a place's light rough metal needs, by direction: puts study.inc into cpp/eval/src/sent_light.cpp (from the repository's root; not to be landed).
Then: STUDY=1 TRUTH=1024 build/release/cpp/ir/pld-ir light PACKAGE prints codes of 255 by form and roughness."""
p='cpp/eval/src/sent_light.cpp'; s=open(p).read()
g0=s.index("      // What a lamp gives a place, by which one that sends all"); g1=s.index("      const double at_u = double(r()), at_v = double(r());")
given=s[g0:g1]
p0=s.index("        for (int bounce = 0; bounce < 16; ++bounce) {",g1); p1=s.index("      for (std::size_t l = 0; l < lights; ++l) e[l] = e[l] * (1.f / float(rays));")
path=s[p0:p1]; path=path[:path.rindex("      }")]
a='          mirrored = share > 0 && r() < share;\n'; assert path.count(a)==1; path=path.replace(a,'          if (here) {\n            extra = extra + left * evenly * (*here)(o, n) + left * m.mirror * (share > 0 ? 1.f : 0.f) * (*here)(o, n);\n            break;\n          }\n'+a)
study=open('spikes/light_by_direction/study.inc').read().replace("@GIVEN@",given).replace("@PATH@",path)
s=s.replace("/// Whether something comes or goes at once from one instant to the next.",study+"\n/// Whether something comes or goes at once from one instant to the next.",1)
s=s.replace("  std::vector<Moment> kept;\n",'''  if (std::getenv("STUDY")) {
    std::vector<Eye> eyes{looks[0].in.eye};
    study(looks[0].in, all, tones, eyes, places, one, threads);
  }
  std::vector<Moment> kept;
''',1)
s=s.replace("#include <cstdlib>","#include <cstdio>\n#include <cstdlib>\n#include <functional>",1)
open(p,'w').write(s)
