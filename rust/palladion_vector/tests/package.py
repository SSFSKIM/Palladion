"""An SVG as a scene package, from the file to pixels: package.py PLD_VECTOR PLD_IR PLD_N5_PACKAGE (a ctest).

The picture is 160 by 90 pixels, one for each of the file's units, over white."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

SVG = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 160 90">
  <defs>
    <linearGradient id="fade"><stop stop-color="#f00"/><stop offset="1" stop-color="#00f"/></linearGradient>
    <filter id="shade" x="-1" y="-1" width="3" height="5" color-interpolation-filters="sRGB">
      <feDropShadow dx="0" dy="20" stdDeviation="1" flood-color="#080" flood-opacity="0.5"/></filter>
    <clipPath id="half"><rect x="100" y="0" width="10" height="40"/></clipPath>
    <mask id="dim"><rect x="0" y="60" width="160" height="30" fill="#fff" opacity="0.5"/></mask>
  </defs>
  <g id="fox" transform="translate(10 5)" filter="url(#shade)">
    <rect id="body" width="20" height="10" fill="#f80"/>
    <circle id="eye" cx="15" cy="5" r="2" fill="#fff"/>
  </g>
  <g id="den" filter="url(#shade)"><g id="cub" transform="translate(30 50) rotate(90) scale(2)">
    <rect width="2" height="10" fill="#840"/><rect x="2" width="3" height="10" fill="#f80"/></g></g>
  <path id="ring" d="M50 10h20v20h-20z" fill="#0ff" stroke="#000" stroke-width="4"/>
  <g id="cut" clip-path="url(#half)"><rect x="90" y="10" width="40" height="20" fill="#c0c"/></g>
  <rect id="lean" x="0" y="0" width="20" height="20" transform="translate(120 5) skewX(45)" fill="url(#fade)"/>
  <g id="ghost" opacity="0.5"><rect x="50" y="60" width="20" height="20" fill="#f00"/>
    <rect x="60" y="60" width="20" height="20" fill="#00f"/></g>
  <rect id="masked" x="100" y="60" width="20" height="20" fill="#000" mask="url(#dim)"/>
  <rect id="times" x="130" y="50" width="20" height="30" fill="#ff0"/>
  <rect x="135" y="60" width="10" height="10" fill="#0ff" style="mix-blend-mode:multiply"/>
  <rect id="land" x="84" y="40" width="14" height="14" fill="#808080"/>
  <g style="mix-blend-mode:color"><rect x="84" y="40" width="7" height="20" fill="#0080ff"/>
    <rect x="91" y="40" width="7" height="14" fill="#fa7"/></g>
  <rect x="104" y="42" width="8" height="12" fill="#204060"/>
  <rect x="108" y="42" width="8" height="12" fill="#804020" fill-opacity="0.5" style="mix-blend-mode:plus-lighter"/>
</svg>"""

# Where, and what colour.
SEEN = {
    (12, 7): (255, 136, 0),  # the fox
    (25, 10): (255, 255, 255),  # its eye
    (20, 32): (127, 195, 127),  # its shadow, half of a green
    (20, 57): (255, 136, 0),  # its cub, on its side
    (20, 75): (127, 195, 127),  # and that one's shadow
    (50, 20): (0, 0, 0),  # the ring's stroke, two units to each side of its edge
    (47, 20): (255, 255, 255),
    (60, 20): (0, 255, 255),
    (95, 20): (255, 255, 255),  # clipped away
    (105, 20): (204, 0, 204),
    (131, 14): (229, 0, 25),  # the gradient leans with its shape: a tenth of the way, halfway down
    (149, 24): (128, 0, 128),
    (55, 70): (255, 127, 127),
    (65, 70): (127, 127, 255),  # faded as one: no red under the blue
    (110, 70): (127, 127, 127),
    (140, 55): (255, 255, 0),
    (140, 65): (0, 255, 0),
    (87, 50): (41, 148, 255),  # the hue above in the light of the grey below: held to a blue of 1
    (87, 57): (0, 128, 255),  # and over nothing its own: the file's picture lies on no ground of its own
    (94, 50): (193, 108, 57),
    (110, 48): (96, 96, 112),  # half of a brown added to the blue below
    (114, 48): (191, 159, 143),  # and over nothing a veil, which dims the white page
}


def main(vector, ir, draw):
    with tempfile.TemporaryDirectory() as at:
        file = Path(at, "scene.svg")
        file.write_text(SVG)
        said = subprocess.run([vector, "package", "--fit", at, file], check=True, capture_output=True, text=True).stdout
        assert "refused" not in said and "altered" not in said, said
        wire = file.with_suffix(".wire")
        nodes = json.loads(subprocess.run([ir, "dump", wire], check=True, capture_output=True).stdout)["composition"]["nodes"]
        keys = {n["key"]: n for n in nodes if "key" in n}
        assert {"fox", "body", "eye", "ring", "cut", "lean", "ghost", "masked", "times", "cub", "fade"} <= keys.keys(), keys.keys()
        # A fill below a stroke is one path; the shadow is of what the group shows, not of a copy.
        assert sum(n["type_name"] == "rect" for n in nodes) == 16, [n["type_name"] for n in nodes]
        # The source of each shadow holds what casts it.
        sources = [n["kind"]["value"]["source"] for n in nodes if n["kind"]["type"] == "SoftPicture"]
        assert len(sources) == 2, sources
        for name in ("body", "cub"):
            up, above = nodes.index(keys[name]), []
            while up >= 0:
                above.append(up)
                up = nodes[up]["parent"]
            assert any(s in above for s in sources), name
        subprocess.run([ir, "build", wire, "-o", Path(at, "scene.pldn")], check=True, capture_output=True)
        subprocess.run([draw, "160", wire], check=True)
        head, pixels = wire.with_suffix(".pam").read_bytes().split(b"ENDHDR\n", 1)
        assert b"WIDTH 160\nHEIGHT 90\n" in head, head
    wrong = []
    for (x, y), want in SEEN.items():
        got = tuple(pixels[4 * (160 * y + x):][:3])
        if any(abs(a - b) > 4 for a, b in zip(got, want)):
            wrong.append(f"({x}, {y}) is {got}, not {want}")
    assert not wrong, "\n".join(wrong)


if __name__ == "__main__":
    main(*sys.argv[1:])
