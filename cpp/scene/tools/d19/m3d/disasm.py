# disasm.py name=<binary>... (M3c's, with M3d's functions added: the advance, adopt, the list hash): per head, the N1 walk's functions (demangled substring match): size, call targets, stack
# traffic (rsp/rbp-relative memory operands, loads and stores), and backward jumps (loops). Compact JSON lines.
import json, re, subprocess, sys
PATS = ["Writer::overlay_step", "Writer::still_holds", "Writer::emit", "keeps_plain", "Writer::draws", "Writer::resident_run",
        "Writer::resident_run_form", "run_part", "run_span", "plain_part", "plan_of", "Varies::query", "Varies::step_varies",
        "Varies::steps", "Varies::any", "Varies::clear", "Writer::at(", "Writer::header_of", "holds", "overlay_step_exact", "still_holds_exact",
        "Worker::State::advance", "Worker::State::run", "Worker::State::geometry", "Writer::adopt", "leaf_group_hash", "Leaf4Hasher", "Worker::describe"]
def sh(*a): return subprocess.run(a, capture_output=True, text=True).stdout
for arg in sys.argv[1:]:
    name, b = arg.split("=", 1)
    syms = []
    for l in sh("llvm-nm-20", "-S", "--defined-only", b).splitlines():
        p = l.split(maxsplit=3)
        if len(p) == 4 and p[2] in "tTwW": syms.append((int(p[0], 16), int(p[1], 16), p[3]))
    dem = sh("llvm-cxxfilt-20", *[s[2] for s in syms]).splitlines() if syms else []
    for (a, n, m), d in zip(syms, dem):
        # A local lambda's name ($_3, the walk with its per-node emit inline) is not demangled: matched on its mangled
        # form, by the function it is local to.
        if d == m and "9palladion5scene" in m and "overlay_step" in m: d = m
        elif "palladion::scene" not in d or not any(p in d for p in PATS): continue
        dis = sh("llvm-objdump-20", "-d", "--no-show-raw-insn", f"--start-address={a}", f"--stop-address={a+n}", b)
        ins = [l for l in dis.splitlines() if re.match(r"^\s+[0-9a-f]+:\s", l)]
        calls = []; st = ld = back = 0
        for l in ins:
            m2 = re.match(r"^\s+([0-9a-f]+):\s+(\S+)\s*(.*)$", l); addr, op, rest = int(m2.group(1), 16), m2.group(2), m2.group(3)
            if op.startswith("call"):
                t = re.search(r"<([^>]+)>", rest); calls.append(t.group(1) if t else rest.strip())
            if re.match(r"j\w+$", op):
                t = re.match(r"(?:0x)?([0-9a-f]+)", rest)
                if t and a <= int(t.group(1), 16) < addr: back += 1
            if "(%rsp)" in rest or "(%rbp)" in rest:
                if op.startswith(("mov", "vmov")) and rest.rstrip().endswith(("(%rsp)", "(%rbp)")): st += 1
                else: ld += 1
        cd = sh("llvm-cxxfilt-20", *calls).splitlines() if calls else []
        short = lambda s: re.sub(r"\(.*", "", re.sub(r"<[^<>]*>", "", re.sub(r"<[^<>]*>", "", s)))[-70:]
        cc = {}
        for c in cd: k = short(c); cc[k] = cc.get(k, 0) + 1
        print(json.dumps({"head": name, "fn": short(d)[-90:], "full": d[:200], "size": n, "insns": len(ins), "calls": cc, "stack_stores": st, "stack_loads": ld, "back_jumps": back}))
