"""A sheet of crops: `python crops.py OUT.png PREFIX X Y W H SCALE COLUMNS ARM...`. Standard library only."""
import struct
import sys
import zlib


def read(path):
    data = open(path, "rb").read()
    head, rest = data.split(b"\n", 1)
    _, w, h, _ = head.split()
    return int(w), int(h), rest


def crop(path, x, y, w, h, scale):
    width, _, data = read(path)
    rows = []
    for j in range(y, y + h):
        line = data[(j * width + x) * 3:(j * width + x + w) * 3]
        line = b"".join(line[i:i + 3] * scale for i in range(0, len(line), 3))
        rows += [line] * scale
    return rows


def png(path, rows):
    raw = b"".join(b"\0" + r for r in rows)
    chunk = lambda kind, body: struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))  # noqa: E731
    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]) // 3, len(rows), 8, 2, 0, 0, 0))
                  + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    out, prefix, *box, columns = sys.argv[1:9]
    arms, (x, y, w, h, scale), columns = sys.argv[9:], map(int, box), int(columns)
    sheet = []
    for i in range(0, len(arms), columns):
        cells = [crop(f"{prefix}{arm}.ppm", x, y, w, h, scale) for arm in arms[i:i + columns]]
        cells += [[b"\x30" * len(cells[0][0])] * len(cells[0])] * (columns - len(cells))
        sheet += [b"\xff\x00\x00".join([b""] + [c[j] for c in cells]) for j in range(len(cells[0]))]
        sheet += [b"\xff\x00\x00" * (len(sheet[0]) // 3)] * 2
    png(out, sheet)
