"""Generate the 100 deliberately malformed strings of S2's robustness check.

Classes: unbalanced groups, broken environments, broken \\left/\\right, missing arguments,
script abuse, recursive/exponential macros, pathological nesting depth, size, alignment
abuse, odd bytes. Deterministic; writes ../corpus/malformed.jsonl.
"""
import json, os

S = []
def add(cls, tex):
    S.append({"id": "m%03d" % len(S), "class": cls, "tex": tex})

# 1. unbalanced groups (12)
for t in ["{", "}", "{{x}", "{x}}", "x^{2", "\\frac{a}{b", "\\frac{a}b}", "}{", "{" * 7, "}" * 7,
          "\\sqrt{x", "\\text{abc"]:
    add("unbalanced", t)
# 2. broken environments (12)
for t in ["\\begin{pmatrix} a & b", "\\end{pmatrix}", "\\begin{pmatrix} a \\end{bmatrix}",
          "\\begin{cases} x", "\\begin{array}{cc} 1 & 2 \\end{array", "\\begin{array}{",
          "\\begin{}x\\end{}", "\\begin{nosuchenv}x\\end{nosuchenv}", "\\begin{aligned}a&=b\\\\",
          "\\begin{matrix}\\begin{matrix}x\\end{matrix}", "\\begin{array}{q}x\\end{array}",
          "\\begin{pmatrix}" * 5]:
    add("environment", t)
# 3. broken \left / \right (10)
for t in ["\\left( x", "x \\right)", "\\left x \\right)", "\\left( x \\right", "\\left\\{ x \\right",
          "\\left. \\right.", "\\left( \\left( x \\right)", "\\right) \\left(", "\\left", "\\right"]:
    add("left-right", t)
# 4. missing arguments (12)
for t in ["\\frac", "\\frac{a}", "\\sqrt", "\\sqrt[3]", "\\sqrt[", "\\binom{n}", "\\overset{a}",
          "\\mathbb", "\\text", "\\operatorname", "\\hat", "\\xrightarrow"]:
    add("missing-arg", t)
# 5. script abuse (10)
for t in ["x^", "x_", "^", "_", "x^^2", "x__2", "x^2^3", "x_1_2", "^{}_{}^{}_{}", "x" + "^2" * 200]:
    add("scripts", t)
# 6. macros: recursive, exponential, malformed (10)
for t in ["\\newcommand{\\a}{\\a}\\a", "\\def\\a{\\a}\\a", "\\def\\x{\\x\\x}\\x",
          "\\newcommand{\\b}[1]{#1#1}\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{\\b{x}}}}}}}}}}}}}}}}",
          "\\newcommand{\\c}[2]{#1}\\c{x}", "\\newcommand{\\d}[1]{#2}\\d{x}", "\\newcommand", "\\def",
          "\\newcommand{\\e}{\\f}\\newcommand{\\f}{\\e}\\e", "\\renewcommand{\\frac}{x}\\frac{a}{b}"]:
    add("macro", t)
# 7. nesting depth (14)
for d in [100, 1000, 10000, 100000]:
    add("depth-braces", "{" * d + "x" + "}" * d)
for d in [100, 1000, 10000]:
    add("depth-frac", "\\frac{" * d + "x" + "}{y}" * d)
for d in [100, 1000, 10000]:
    add("depth-sup", "x^{" * d + "y" + "}" * d)
for d in [100, 1000]:
    add("depth-sqrt", "\\sqrt{" * d + "x" + "}" * d)
for d in [100, 1000]:
    add("depth-left", "\\left(" * d + "x" + "\\right)" * d)
# 8. size (6)
add("size", "x+" * 50000 + "x")
add("size", "\\alpha " * 20000)
add("size", "\\begin{pmatrix}" + "\\\\".join(["&".join(["1"] * 200)] * 200) + "\\end{pmatrix}")
add("size", "\\underbrace{" * 300 + "x" + "}_{a}" * 300)
add("size", "\\sum_{" + "i" * 100000 + "}")
add("size", "\\text{" + "word " * 20000 + "}")
# 9. alignment abuse (6)
for t in ["&" * 1000, "\\\\" * 1000, "a & b & c \\\\ & & & & & \\\\", "\\\\&\\\\&",
          "\\begin{cases}" + "&" * 500 + "\\end{cases}", "\\begin{aligned}" + "\\\\" * 2000 + "\\end{aligned}"]:
    add("alignment", t)
# 10. odd bytes and tokens (8)
for t in ["\x00", "x\x00y", "‮ x", "﻿\\frac12", "%", "x % comment \\frac{", "$x$", "\\\\\\\\\\"]:
    add("bytes", t)
assert len(S) == 100, len(S)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../corpus/malformed.jsonl")
with open(out, "w") as f:
    for s in S:
        f.write(json.dumps(s) + "\n")
print(len(S))
