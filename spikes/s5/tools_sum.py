import sys,json
for l in sys.stdin:
  if '{' not in l: print(l.rstrip()); continue
  j=json.loads(l[l.index('{'):]); print(l[:34], 'ok' if j['ok'] else 'FAIL', 'pass',j['pass'],'/',j['samples'],'dirchk',j['dir_checked'],'degen',j['excl_degenerate_dir'],'wpos',j['widened_pos'],'wdir',j['widened_dir'],'near',j['near_samples'],'res',j['resolved_by_branch'],'maxpos %.2g maxdir %.2g'%(j['max_pos_err'],j['max_dir_err']), j.get('first_fail','')[:200])
