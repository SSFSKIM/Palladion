# Downloads a deterministic Wikimedia Commons sample into svg-sets/commons with a license manifest.
import json, os, urllib.error, subprocess, sys, time, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.expanduser('~/.local/share/palladion-spikes/s2/svg-sets/commons')
os.makedirs(OUT, exist_ok=True)
UA = 'palladion-spike/0.1 (research script)'
def search(q, n=50):
    out = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'commons_search.py'), q, str(n)], capture_output=True, text=True, check=True).stdout
    return [json.loads(l) for l in out.splitlines()]
featured = search('filemime:image/svg+xml incategory:Featured_pictures_on_Wikimedia_Commons filesize:>80')
featured = [d for i, d in enumerate(featured) if i % 10 < 7]
ai_pick = ['Animal cell structure en', 'Bodily effects of cannabis bn', 'Climate change numbered', 'Complete neuron cell diagram en',
           'Culex mosquito life cycle en', 'Dragonfly', 'Greenhouse-effect-t445', 'Human tooth diagram-en', 'Mercury (planet)',
           'Nervous system diagram numbered', 'Prokaryote cell-fa', 'Saltwater Limpet Diagram-en', 'Scaphopoda',
           'Structure volcano numbered', 'Sucrose molecule', 'PR old 133']
ai = [d for d in search('filemime:image/svg+xml incategory:Valid_SVG_created_with_Adobe_Illustrator filesize:>150')
      if d['title'][5:-4] in ai_pick]
seen = set(); man = []
for src, lst in (('featured', featured), ('illustrator-category', ai)):
    for d in lst:
        if d['title'] in seen: continue
        seen.add(d['title'])
        fn = ''.join(c if c.isalnum() or c in '-_.' else '_' for c in d['title'][5:])
        p = os.path.join(OUT, fn)
        if not os.path.exists(p):
            for attempt in range(8):
                try:
                    req = urllib.request.Request(d['url'], headers={'User-Agent': UA})
                    data = urllib.request.urlopen(req, timeout=120).read(); break
                except urllib.error.HTTPError as e:
                    if e.code != 429: raise
                    time.sleep(int(e.headers.get('Retry-After') or 0) or 10 * (attempt + 1))
            else:
                raise SystemExit('rate limited: ' + d['url'])
            open(p, 'wb').write(data); time.sleep(3)
        man.append(dict(d, file=fn, selected_from=src))
with open(os.path.join(os.path.dirname(OUT), 'commons-manifest.jsonl'), 'w') as f:
    for m in man: f.write(json.dumps(m) + '\n')
print(len(man), 'files')
