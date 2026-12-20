"""Read only the staged NovaZeeke Japanese Classroom (CC BY 3.0).
The adjacent LICENSE.txt contains the original credit and modification notice.
"""
import gzip
import hashlib
import json
from pathlib import Path
import sys

root = Path(sys.argv[1])
notice = (root / "LICENSE.txt").read_text(encoding="utf-8")
if "NovaZeeke" not in notice or "CC-BY" not in notice:
    raise SystemExit("Missing classroom notice")
payload = gzip.decompress((root / "geometry.json.gz").read_bytes())
if hashlib.sha256(payload).hexdigest() != "33c3a2f7d247c7a2417b6c2dc58faa171c57590f49bf4a4a188dedbaf19b4829":
    raise SystemExit("Unexpected 01fd2283d fixture")
meshes = json.loads(payload)
print(len(meshes))
for mesh in meshes:
    points, faces = mesh["positions"], mesh["indices"]
    print(json.dumps(mesh["name"]), json.dumps(mesh["material"]), *mesh["color"], len(points), len(faces))
    for p in points:
        print(*p)
    for f in faces:
        print(*f)
