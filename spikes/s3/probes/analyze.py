#!/usr/bin/env python3
"""What Slang emitted for each capability probe: SPIR-V capabilities, extensions and execution modes (and whether
spirv-val accepts the module for Vulkan 1.3), and the MSL constructs of the metal output.

  analyze.py <probe out dir>     (the directory build_shaders.py wrote: report.json, spirv/, metal/)
Tools from PATH: spirv-val, spirv-dis (LunarG SDK).
"""
import json, os, re, subprocess, sys

out = sys.argv[1]
rep = json.load(open(os.path.join(out, 'report.json')))
MSL = [r'simd_\w+', r'quad_\w+', r'atomic_\w+', r'raster_order_group\(\d\)', r'early_fragment_tests', r'\bhalf\d?\b', r'\bushort\b', r'\bulong\b',
       r'as_type<\w+>', r'\[\[buffer\(\d+\)\]\]', r'threads_per_simdgroup', r'thread_index_in_simdgroup', r'constant \w+\*? *\w+ \[\[buffer']
for entry, rec in sorted(rep['entries'].items(), key=lambda kv: (kv[1]['file'], kv[0])):
    print(f"== {entry} ({rec['file']}, {rec['stage']})")
    spv = os.path.join(out, 'spirv', entry + '.spv')
    if os.path.exists(spv):
        v = subprocess.run(['spirv-val', '--target-env', 'vulkan1.3', spv], capture_output=True, text=True)
        dis = subprocess.run(['spirv-dis', '--raw-id', spv], capture_output=True, text=True).stdout
        caps = re.findall(r'OpCapability (\w+)', dis)
        exts = re.findall(r'OpExtension "(\w+)"', dis)
        modes = [m for m in re.findall(r'OpExecutionMode %\S+ (\w+)', dis) if m not in ('OriginUpperLeft',)]
        ops = sorted(set(re.findall(r'(OpGroupNonUniform\w+|OpAtomic\w+|OpBeginInvocationInterlockEXT|OpEndInvocationInterlockEXT)', dis)))
        pc = 'PushConstant' in dis
        print(f"  spirv: spirv-val={'ok' if v.returncode == 0 else 'FAIL ' + (v.stdout + v.stderr).strip()[:300]}")
        print(f"         capabilities: {' '.join(caps)}")
        print(f"         extensions: {' '.join(exts) or '-'} | execution modes: {' '.join(modes) or '-'} | push-constant storage: {pc}")
        print(f"         ops: {' '.join(ops) or '-'}")
    else:
        print(f"  spirv: FAIL {rec['paths'].get('spirv', {}).get('msg', '')[:400]}")
    msl = os.path.join(out, 'metal', entry + '.metal')
    if os.path.exists(msl):
        text = open(msl).read()
        found = []
        for pat in MSL:
            for m in re.findall(pat, text):
                if m not in found: found.append(m)
        sig = re.search(r'\[\[(kernel|fragment|vertex)\]\][^{]*\{', text, re.S) or re.search(r'(kernel|fragment|vertex) [^{]*\{', text, re.S)
        print(f"  metal: constructs: {' '.join(found)}")
        if sig: print(f"         entry: {' '.join(sig.group(0).split())[:400]}")
    else:
        print(f"  metal: FAIL {' '.join(rec['paths'].get('metal', {}).get('msg', '').split())[:400]}")
