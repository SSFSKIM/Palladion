# Summarize harness JSON lines (correctness / latency) for a terminal.
import sys, json
for l in sys.stdin:
    if not l.startswith('{'): print(l.rstrip()); continue
    j = json.loads(l)
    if j['event'] != 'edit': print(l.rstrip()[:300]); continue
    c = j['check']; t = j['timing']
    ok = j['ok'] and (c is None or c['ok'])
    print(j['path'].ljust(11), j['expr'], 'OK ' if ok else 'BAD', j['err'][:120],
          ('pass %d/%d maxpos %.2g maxdir %.2g wpos %d wdir %d res %d' % (c['pass'], c['samples'], c['max_pos_err'], c['max_dir_err'], c['widened_pos'], c['widened_dir'], c['resolved_by_branch']) if c else ''),
          'total %.2f ms (emit %.2f front %.2f back %.2f pipe %.2f disp %.2f gs %.1f sess %.2f)' % (t['total'], t['emit'], t['front'], t['back'], t['pipe'], t['dispatch'], t['global_session'], t.get('session',0)),
          (c or {}).get('first_fail', '')[:200])
