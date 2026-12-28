"""tools/captions.py <in.vtt> <out.vtt>: the captions as one reads them. The voice is given 'd x' and 'f of x, squared' so that it says them right; written they are dx and f(x) squared."""
import re, sys
t = open(sys.argv[1]).read()
sp = r"(\s+)"                                              # a caption's line may break anywhere
for a, b in ((rf"\bd{sp}x\b", r"\1dx"), (rf"\bd{sp}y\b", r"\1dy"), (rf"\bf{sp}of{sp}x,{sp}squared", r"f(x)\3squared"), (rf"\bx{sp}over{sp}two,{sp}squared", r"x\1over\2two\3squared")):
    t = re.sub(a, b, t)
t = re.sub(r"(?<=\S) +\n", "\n", re.sub(r"  +", " ", t))
open(sys.argv[2], "w").write(t)
