import json, sys, urllib.parse, urllib.request
UA = 'palladion-spike/0.1 (research script)'
def api(params):
    params = dict(params, format='json')
    req = urllib.request.Request('https://commons.wikimedia.org/w/api.php?' + urllib.parse.urlencode(params), headers={'User-Agent': UA})
    return json.load(urllib.request.urlopen(req, timeout=60))
q = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 50
d = api({'action': 'query', 'generator': 'search', 'gsrsearch': q, 'gsrnamespace': 6, 'gsrlimit': n,
         'prop': 'imageinfo', 'iiprop': 'url|size|extmetadata|sha1', 'iiextmetadatafilter': 'LicenseShortName|Artist|LicenseUrl'})
for p in sorted(d.get('query', {}).get('pages', {}).values(), key=lambda p: p['title']):
    ii = p['imageinfo'][0]; md = ii.get('extmetadata', {})
    print(json.dumps({'title': p['title'], 'size': ii['size'], 'url': ii['url'], 'page': ii['descriptionurl'], 'sha1': ii['sha1'],
                      'license': md.get('LicenseShortName', {}).get('value'), 'license_url': md.get('LicenseUrl', {}).get('value')}))
