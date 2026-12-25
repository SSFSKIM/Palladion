from pathlib import Path

HERE = Path(__file__).parent
KINDS = dict(shapes="flat shapes", letters="letters", curves="curves by a formula", surfaces="surfaces by a formula", objects="solid objects", labels="labels over 3D",
             suns="suns", cards="cards with a drawing", films="see-through films, two deep", films_deep="films over one pixel")


def rows(head):
    """The record's table under the line that starts with `head`: {(kind, way, look): its cells}."""
    lines = (HERE/"counts/49.md").read_text().splitlines()
    at = next(k for k, line in enumerate(lines) if line.startswith(head))
    out = {}
    for line in lines[at+4:]:
        if not line.startswith("|"):
            return out
        cells = [c.strip() for c in line.strip("|").split("|")]
        out[tuple(c for c in cells[:3] if c in ("moving", "still", "sharp", "blur") or c == cells[0])] = cells
    return out


def cell(row):
    said = row[3] if row else "–"
    count = said.split(";")[0].replace(" or more", "").replace("over at ", "")
    return f"over {count}" if "or more" in said else f"**under {count}**" if said.startswith("over at") else count


def table():
    found = rows("Milliseconds a frame adds")
    out = ["| | sharp: all moving | all but one standing | blurred: all moving | all but one standing |", "|---|---:|---:|---:|---:|"]
    return out + [f"| {name} | " + " | ".join(cell(found.get((kind, way, look))) for look in ("sharp", "blur") for way in ("moving", "still")) + " |" for kind, name in KINDS.items()]


def test_the_page_has_the_records_counts():
    page = (HERE/"counts.md").read_text()
    assert "\n".join(table()) in page and f"Six of the {len(rows('Milliseconds a frame adds'))} counts" in page
    script = {k[:2]: cells for k, cells in rows("What an author waits for").items()}
    said = " ".join(page.split())
    curve, card = script["curves", "still"], script["cards", "moving"]
    assert f"A script takes a second with {curve[2]} standing curves or {card[2]} cards, and {curve[4]} or {card[4]} ms more for each further one" in said


if __name__ == "__main__":
    print(*table(), sep="\n")
