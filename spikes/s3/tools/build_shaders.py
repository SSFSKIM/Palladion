#!/usr/bin/env python3
"""Compile the spike's single-source Slang shaders for every target path under test.

  out/spirv/<entry>.spv        slangc -target spirv -O2        (Vulkan)
  out/spirv-full/<entry>.spv   slangc -target spirv -O0 -preserve-params   (input of the two fallback paths: only this
                               combination keeps every ParameterBlock member in the module, which SPIRV-Cross needs
                               to emit an argument-buffer struct with one slot per binding)
  out/metal/<entry>.metal      slangc -target metal            (Slang direct, experimental upstream)
  out/wgsl/<entry>.wgsl        slangc -target wgsl             (Slang direct, experimental upstream)
  out/msl-cross/<entry>.metal  spirv-cross --msl               (fallback)
  out/wgsl-naga/<entry>.wgsl   naga <spirv/..spv> <wgsl>       (fallback)
  out/wgsl-tint/<entry>.wgsl   tint --format wgsl <spv>        (fallback; needs a tint built with its SPIR-V reader)
  out/refl/<entry>.json        slangc -reflection-json
  out/report.json              per-entry, per-path status and tool messages

  --samples N (N != 4): the same paths compiled with -DS3_SAMPLES=N into out/<path>N (out/spirv8, out/metal8, ...),
  report in out/reportN.json; a file whose text holds the marker "s3-samples: 4" is built for the default count only.

Usage: build_shaders.py <shader_dir> <out_dir> [--only path,path] [--samples N]
Tools are taken from PATH; override with SLANGC, SPIRV_CROSS, NAGA, TINT.
"""
import json, os, re, shutil, subprocess, sys, time

ENTRY_RE = re.compile(r'\[shader\("(\w+)"\)\]\s*(?:\[[^\]]*\]\s*)*[\w<>\s]+?\b(\w+)\s*\(', re.S)

def tool(env, default):
    return os.environ.get(env) or shutil.which(default)

def run(cmd):
    t = time.time()
    p = subprocess.run(cmd, capture_output=True, text=True)
    return p.returncode, (p.stdout + p.stderr).strip(), time.time() - t

def main():
    src_dir, out_dir = sys.argv[1], sys.argv[2]
    only = None
    if '--only' in sys.argv:
        only = set(sys.argv[sys.argv.index('--only') + 1].split(','))
    samples = int(sys.argv[sys.argv.index('--samples') + 1]) if '--samples' in sys.argv else 4
    sfx = '' if samples == 4 else str(samples)
    slangc, cross, naga, tint = tool('SLANGC', 'slangc'), tool('SPIRV_CROSS', 'spirv-cross'), tool('NAGA', 'naga'), tool('TINT', 'tint')
    paths = ['spirv', 'spirv-full', 'metal', 'wgsl', 'msl-cross', 'wgsl-naga', 'wgsl-tint']
    for p in paths + ['refl']:
        os.makedirs(os.path.join(out_dir, p + sfx), exist_ok=True)
    report = {'tools': {'slangc': slangc, 'spirv-cross': cross, 'naga': naga, 'tint': tint}, 'entries': {}}
    if slangc:
        report['tools']['slangc_version'] = run([slangc, '-version'])[1]
    common = ['-matrix-layout-column-major', '-I', src_dir] + ([f'-DS3_SAMPLES={samples}'] if sfx else [])
    for fn in sorted(os.listdir(src_dir)):
        if not fn.endswith('.slang') or fn == 'common.slang':
            continue
        text = open(os.path.join(src_dir, fn)).read()
        if sfx and 's3-samples: 4' in text:
            continue
        for stage, entry in ENTRY_RE.findall(text):
            src = os.path.join(src_dir, fn)
            rec = report['entries'].setdefault(entry, {'file': fn, 'stage': stage, 'paths': {}})
            def do(path, cmd, out):
                if only and path not in only:
                    return None
                if cmd is None:
                    rec['paths'][path] = {'ok': False, 'msg': 'tool not available'}
                    return False
                rc, msg, dt = run(cmd)
                ok = rc == 0 and os.path.exists(out)
                rec['paths'][path] = {'ok': ok, 'msg': msg[-2000:], 'seconds': round(dt, 3)}
                if not ok:
                    if os.path.exists(out): os.remove(out)
                    print(f'FAIL {path:10s} {entry}: {msg[:600]}')
                return ok
            base = [slangc, src, '-entry', entry, '-stage', stage] + common
            D = lambda p: os.path.join(out_dir, p + sfx)
            spv = os.path.join(D('spirv'), entry + '.spv')
            do('spirv', base + ['-O2', '-target', 'spirv', '-fvk-use-entrypoint-name', '-o', spv, '-reflection-json', os.path.join(D('refl'), entry + '.json')], spv)
            do('metal', base + ['-O2', '-target', 'metal', '-o', os.path.join(D('metal'), entry + '.metal')], os.path.join(D('metal'), entry + '.metal'))
            do('wgsl', base + ['-O2', '-target', 'wgsl', '-o', os.path.join(D('wgsl'), entry + '.wgsl')], os.path.join(D('wgsl'), entry + '.wgsl'))
            spv = os.path.join(D('spirv-full'), entry + '.spv')
            do('spirv-full', base + ['-O0', '-preserve-params', '-target', 'spirv', '-fvk-use-entrypoint-name', '-o', spv], spv)
            if os.path.exists(spv):
                o = os.path.join(D('msl-cross'), entry + '.metal')
                do('msl-cross', cross and [cross, '--msl', '--msl-version', '30200', '--msl-argument-buffers', '--msl-argument-buffer-tier', '1',
                                          '--msl-force-active-argument-buffer-resources', '--msl-decoration-binding',
                                          '--rename-entry-point', entry, entry, stage[:4] if stage != 'fragment' else 'frag', spv, '--output', o], o)
            spv = os.path.join(D('spirv'), entry + '.spv')   # naga's SPIR-V front end rejects Slang's -O0 output
            if os.path.exists(spv):
                o = os.path.join(D('wgsl-naga'), entry + '.wgsl')
                # --keep-coordinate-space: the SPIR-V is already in the interface's y-up clip space (the Vulkan backend flips the viewport)
                do('wgsl-naga', naga and [naga, '--keep-coordinate-space', spv, o], o)
                o = os.path.join(D('wgsl-tint'), entry + '.wgsl')
                do('wgsl-tint', tint and [tint, '--format', 'wgsl', '-o', o, spv], o)
    json.dump(report, open(os.path.join(out_dir, 'report' + sfx + '.json'), 'w'), indent=1)
    total = {}
    for e, rec in report['entries'].items():
        for p, r in rec['paths'].items():
            t = total.setdefault(p, [0, 0]); t[0] += r['ok']; t[1] += 1
    print('summary:', ', '.join(f'{p} {a}/{b}' for p, (a, b) in total.items()))

if __name__ == '__main__':
    main()
