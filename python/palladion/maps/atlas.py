"""The world as data: countries put together from the pieces that `data/world.npz` holds (tools/maps/build_world.py), in the
eyes of whoever is asked, with every point's detail and the place it comes from as the outline gets finer."""

from __future__ import annotations

import difflib
import functools
import json
import re
import unicodedata
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

FILE = Path(__file__).with_name("data") / "world.npz"
UNIT = 1e-4  # degrees: what the file counts in
FINEST, STEP = 3.7e-5, 1.09  # a point's detail is FINEST * STEP ** code, in radii of the Earth
TURN = 3_600_000
_HALF = TURN // 2


@functools.cache
def _file() -> dict:
    with np.load(FILE) as z:
        return {k: z[k] for k in z.files}


@functools.cache
def text() -> dict:
    return json.loads(bytes(_file()["text"]))


@functools.cache
def _lines(kind: str) -> tuple[list[np.ndarray], np.ndarray, np.ndarray]:
    """The lines of `kind` ("land", "lake", "river") in units, all points in one array: (points, starts, detail)."""
    f = _file()
    first, count = f[f"{kind}_first"].astype(np.int64), f[f"{kind}_count"].astype(np.int64)
    starts = np.r_[0, np.cumsum(count)]
    step = np.zeros((starts[-1], 2), np.int64)
    inner = np.ones(starts[-1], bool)
    inner[starts[:-1]] = False
    step[inner, 0], step[inner, 1] = f[f"{kind}_x"], f[f"{kind}_y"]
    total = np.cumsum(step, axis=0)
    points = total - np.repeat(total[starts[:-1]] - first, count, axis=0)
    codes = f[f"{kind}_detail"]
    detail = FINEST * STEP ** codes.astype(np.float64)
    detail[codes == 255] = np.inf
    return points, starts, detail


@dataclass
class Lines:
    """Rings, or lines, one after another: for each point where it is, in radians (`at`: longitude, latitude), how large an
    error leaving it out makes in radii of the Earth (`detail`), and the place on the coarser line that it comes from
    (`whence`); for each line its first point's number (`starts`, one more at the end)."""

    at: np.ndarray
    detail: np.ndarray
    whence: np.ndarray
    starts: np.ndarray
    closed: bool = True
    turns: np.ndarray = field(default=None)  # which rings go round the pole

    def __len__(self) -> int:
        return len(self.starts) - 1

    @property
    def count(self) -> np.ndarray:
        return np.diff(self.starts)

    @functools.cached_property
    def spans(self) -> np.ndarray:
        """For each line its longitudes' middle and half their width."""
        lo, hi = np.minimum.reduceat(self.at[:, 0], self.starts[:-1]), np.maximum.reduceat(self.at[:, 0], self.starts[:-1])
        return np.stack([(lo + hi) / 2, (hi - lo) / 2], axis=1)

    @functools.cached_property
    def caps(self) -> np.ndarray:
        """For each line a cap that holds it: the middle's direction and the angle to the farthest point."""
        n = ball(self.at)
        c = np.add.reduceat(n, self.starts[:-1], axis=0)
        size = np.linalg.norm(c, axis=1, keepdims=True)
        c = np.where(size > 1e-9, c / np.maximum(size, 1e-9), n[self.starts[:-1]])
        near = np.minimum.reduceat((n * np.repeat(c, self.count, axis=0)).sum(1), self.starts[:-1])
        return np.c_[c, np.arccos(np.clip(near, -1, 1)) + 1e-6]

    def finer_than(self, error) -> Lines:
        """What of it is still there where an error of `error` radii, one number or one for each point, can't be seen."""
        keep = self.detail > error
        n = np.add.reduceat(keep, self.starts[:-1])
        whole = np.repeat(n >= (3 if self.closed else 2), self.count)
        keep &= whole
        n = np.add.reduceat(keep, self.starts[:-1])
        turns = None if self.turns is None else self.turns[n > 0]
        return Lines(self.at[keep], self.detail[keep], self.whence[keep], np.r_[0, np.cumsum(n[n > 0])], self.closed, turns)


    def dashed(self, on: float, off: float) -> Lines:
        """Open lines as dashes, `on` radians of the Earth long and `off` apart: cut on the ground, so that they stay where they are while
        the view travels."""
        ats, details, whences, counts = [], [], [], []
        for a, b in zip(self.starts, self.starts[1:]):
            at = self.at[a:b]
            step = np.hypot(np.diff(at[:, 0]) * np.cos((at[1:, 1] + at[:-1, 1]) / 2), np.diff(at[:, 1]))
            along = np.r_[0, np.cumsum(step)]
            n = max(round((along[-1] + off) / (on + off)), 1)  # a dash at both ends
            pitch = (along[-1] + off) / n
            for i in range(n):
                lo, hi = i * pitch, min(i * pitch + pitch - off, along[-1])
                k = np.flatnonzero((along > lo) & (along < hi))
                ends = np.array([[np.interp(t, along, at[:, c]) for c in (0, 1)] for t in (lo, hi)])
                ats.append(np.r_[ends[:1], at[k], ends[1:]])
                whences.append(np.r_[ends[:1], self.whence[a:b][k], ends[1:]])
                details.append(np.r_[np.inf, self.detail[a:b][k], np.inf])
                counts.append(len(k) + 2)
        if not counts:
            return self
        return Lines(np.concatenate(ats), np.concatenate(details), np.concatenate(whences), np.r_[0, np.cumsum(counts)], False)


def ball(at: np.ndarray) -> np.ndarray:
    """The direction of each (longitude, latitude): x towards 0 degrees, y towards 90 degrees east, z north."""
    c = np.cos(at[..., 1])
    return np.stack([c * np.cos(at[..., 0]), c * np.sin(at[..., 0]), np.sin(at[..., 1])], axis=-1)


def _made(lines: list[np.ndarray], details: list[np.ndarray], closed: bool, turns=None) -> Lines:
    """`lines` in units, each brought to where its middle lies between -180 and 180 degrees, and each point's `whence`:
    on the straight way between the nearest points on both sides that matter more."""
    count = np.array([len(p) for p in lines], np.int64)
    starts = np.r_[0, np.cumsum(count)]
    if not lines:
        return Lines(np.zeros((0, 2)), np.zeros(0), np.zeros((0, 2)), starts, closed, np.zeros(0, bool))
    at, d = np.concatenate(lines).astype(np.float64), np.concatenate(details)
    first, last = starts[:-1], starts[1:] - 1
    lo, hi = np.minimum.reduceat(at, first, axis=0), np.maximum.reduceat(at, first, axis=0)
    mid = (lo + hi) / 2
    at[:, 0] -= np.repeat(np.floor((mid[:, 0] + _HALF) / TURN) * TURN, count)
    mid[:, 0] -= np.floor((mid[:, 0] + _HALF) / TURN) * TURN
    # A line is worth no more than its size: a small island goes, and comes from its middle.
    wide = np.stack([(hi - lo)[:, 0] * np.cos(np.radians(mid[:, 1] * UNIT)), (hi - lo)[:, 1]], axis=1)
    size = np.repeat(np.hypot(*wide.T) / 2 * np.radians(UNIT), count)
    if turns is not None:
        size[np.repeat(turns, count)] = np.inf
    top = d >= size
    d = np.minimum(d, size)
    n = len(d)
    where = np.arange(n)
    at_first, at_last = np.zeros(n, bool), np.zeros(n, bool)
    at_first[first], at_last[last] = True, True
    big = np.where(top | at_first | at_last, np.inf, d)
    before, after = np.maximum(where - 1, 0), np.minimum(where + 1, n - 1)
    before[at_first], after[at_last] = where[at_first], where[at_last]
    for to in (before, after):
        while True:
            low = big[to] <= big
            low &= np.isfinite(big)
            if not low.any():
                break
            to[low] = to[to[low]]
    a, b = at[before], at[after]
    s = np.radians(UNIT) * np.stack([np.cos(np.radians(at[:, 1] * UNIT)), np.ones(n)], axis=1)
    way, off = (b - a) * s, (at - a) * s
    long = (way * way).sum(1)
    share = np.clip(np.divide((way * off).sum(1), long, out=np.zeros(n), where=long > 0), 0, 1)
    whence = a + (b - a) * share[:, None]
    whence[top] = np.repeat(mid, count, axis=0)[top]
    if turns is not None:
        still = np.repeat(turns, count) & top
        whence[still] = at[still]
    ends = (at_first | at_last) & ~top  # of an open line, or where a ring was begun
    whence[ends] = at[ends]
    r = np.radians(UNIT)
    return Lines(at * r, d, whence * r, starts, closed, np.zeros(len(count), bool) if turns is None else turns)


@dataclass(frozen=True)
class Border:
    """A line between two countries or, `right` empty, between one and the sea."""

    line: int
    left: str
    right: str
    disputed: bool


class Atlas:
    """The world as `by` draws it: "" for who holds what (Natural Earth's own view), or one of its 31 viewpoints."""

    def __init__(self, by: str = ""):
        t = text()
        owner = t["owner"]
        names = t["countries"]
        view = owner if not by else [v if v in names else o for v, o in zip(t["views"][by], owner)]
        most = [v if v in names else o for v, o in zip(t["views"]["KO"], owner)]
        self.by = by
        self.owner: list[str] = [o or "" for o in view]  # of each piece
        self.claimed = [bool(p) and p in t["about"] and t["about"][p]["type"] != "Geo subunit" for p in t["pieces"]]
        f = _file()
        left, right = f["land_left"], f["land_right"]
        mine: dict[str, list[tuple[int, bool]]] = {}
        self.borders: list[Border] = []
        for k, (a, b) in enumerate(zip(left.tolist(), right.tolist())):
            u = self.owner[a] if a >= 0 else ""
            v = self.owner[b] if b >= 0 else ""
            # Who holds a land and whose it is by most states' count don't agree: the line between is there, as a disputed one.
            split = a >= 0 and b >= 0 and (owner[a] == owner[b]) != (most[a] == most[b])
            if u == v and a >= 0 and b >= 0:
                if split:
                    self.borders.append(Border(k, u, v, True))
                continue
            if a >= 0:
                mine.setdefault(u, []).append((k, False))
            if b >= 0:
                mine.setdefault(v, []).append((k, True))
            self.borders.append(Border(k, u, v, split or bool(f["land_kind"][k])))
        self._mine = mine
        self.codes = [c for c in names if c in mine]

    @functools.cache
    def reach(self, code: str) -> float:
        """How far a country's largest piece of land reaches about its middle, in radians: the radius of a disc as large."""
        r = self.rings(code)
        if len(r.turns) and r.turns.any():
            return .6  # Antarctica
        x, y = r.at.T
        after = np.arange(1, len(x) + 1)
        after[r.starts[1:] - 1] = r.starts[:-1]
        size = np.abs(np.add.reduceat((x[after] - x) * (np.sin(y) + np.sin(y[after])) / 2, r.starts[:-1]))
        return float(np.sqrt(size.max() / np.pi))

    @functools.cache
    def rings(self, code: str) -> Lines:
        """A country's outline."""
        points, starts, detail = _lines("land")
        out, worth, turns = [], [], []
        open_, begins = [], {}
        for k, back in self._mine[code]:
            p, d = points[starts[k]:starts[k + 1]], detail[starts[k]:starts[k + 1]]
            if back:
                p, d = p[::-1], d[::-1]
            if p[0, 1] == p[-1, 1] and p[0, 0] == p[-1, 0]:
                out.append(p[:-1]), worth.append(np.r_[d[1:-1].max(initial=0), d[1:-1]]), turns.append(False)
                continue
            begins.setdefault((int(p[0, 0]) % TURN, int(p[0, 1])), []).append(len(open_))
            open_.append((p, d))
        used = [False] * len(open_)
        for s in range(len(open_)):
            if used[s]:
                continue
            parts, vals, at, k = [], [], None, s
            while k is not None:
                used[k] = True
                p, d = open_[k]
                if at is not None:
                    p = p + [round((at[0] - p[0, 0]) / TURN) * TURN, 0]
                at = p[-1]
                parts.append(p[:-1]), vals.append(d[:-1])
                k = next((j for j in begins.get((int(at[0]) % TURN, int(at[1])), ()) if not used[j]), None)
            p, d = np.concatenate(parts), np.concatenate(vals)
            round_ = round((at[0] - p[0, 0]) / TURN)
            if round_:  # round the pole: twice, so that wherever a map is cut one whole turn lies in it
                p = np.concatenate([p, p + [round_ * TURN, 0], [[p[0, 0] + 2 * round_ * TURN, p[0, 1]]]])
                d = np.r_[d, d, np.inf]
                south = -900_000
                p = np.concatenate([p, [[p[-1, 0], south], [p[0, 0], south]]])
                d = np.r_[d, np.inf, np.inf]
            out.append(p), worth.append(d), turns.append(bool(round_))
        return _made(out, worth, True, np.array(turns, bool))

    @functools.cache
    def lines(self, which: str, region: frozenset | None = None) -> Lines:
        """"coast", "borders" or "disputed": each line once; of a region those that lie in it."""
        points, starts, detail = _lines("land")
        want = {"coast": lambda b: not b.right or not b.left, "borders": lambda b: b.left and b.right and not b.disputed,
                "disputed": lambda b: b.left and b.right and b.disputed}[which]
        k = [b.line for b in self.borders if want(b) and (region is None or {b.left, b.right} - {""} <= region)]
        return _made([points[starts[i]:starts[i + 1]] for i in k], [detail[starts[i]:starts[i + 1]] for i in k], False)


@functools.cache
def water(kind: str, by: str = "", region: frozenset | None = None) -> Lines:
    """The lakes or the rivers; of a region those that begin in it."""
    points, starts, detail = _lines(kind)
    n = len(starts) - 1
    cut = 1 if kind == "lake" else 0
    which = range(n) if region is None else np.flatnonzero(_inside(points[(starts[:-1] + starts[1:]) // 2], [atlas(by).rings(c) for c in region])).tolist()
    return _made([points[starts[i]:starts[i + 1] - cut] for i in which],
                 [detail[starts[i]:starts[i + 1] - cut] for i in which], kind == "lake")


def _inside(points: np.ndarray, lands: list[Lines]) -> np.ndarray:
    """Which points, in units, lie in one of the lands: a way north from it crosses the outline an odd number of times."""
    x, y = np.radians((points * UNIT).astype(float)).T
    odd = np.zeros(len(x), bool)
    for land in lands:
        a = land.at
        b = np.roll(a, -1, axis=0)
        b[land.starts[1:] - 1] = a[land.starts[:-1]]
        for turn in (-1, 0, 1):
            u = x + turn * 2 * np.pi
            for i in range(len(x)):
                k = (a[:, 0] > u[i]) != (b[:, 0] > u[i])
                p, q = a[k], b[k]
                odd[i] ^= bool(np.count_nonzero(p[:, 1] + (u[i] - p[:, 0]) / (q[:, 0] - p[:, 0]) * (q[:, 1] - p[:, 1]) > y[i]) % 2)
    return odd


@functools.cache
def net(step: int = 15) -> Lines:
    """Meridians and parallels every `step` degrees, the meridians to 5 degrees from the poles. A point's detail is that of a parallel's
    chord: finer ones halve it."""
    at, detail, starts = [], [], [0]
    for lines, ends in (([(np.full(171, x), np.arange(-85, 86)) for x in range(-180, 180, step)], 85),
                        ([(np.arange(-180, 181), np.full(361, y)) for y in range(-90 + step, 90, step)], 180)):
        for x, y in lines:
            k = np.arange(-ends, ends + 1)
            fine = np.where(k % 8 == 0, np.inf, np.where(k % 4 == 0, 8.0, np.where(k % 2 == 0, 4.0, 2.0)))
            d = np.radians(fine) ** 2 / 8
            d[[0, -1]] = np.inf
            at.append(np.stack([x, y], axis=1)), detail.append(d), starts.append(starts[-1] + len(k))
    at = np.radians(np.concatenate(at).astype(float))
    return Lines(at, np.concatenate(detail), at, np.array(starts), False, np.zeros(len(starts) - 1, bool))


@functools.cache
def atlas(by: str = "") -> Atlas:
    return Atlas(by)


# -- names ---------------------------------------------------------------------------------------------------------------

#: What people call countries that Natural Earth has under another name.
ALSO = {
    "KOR": ("Korea", "South Korea", "한국", "남한", "대한민국", "Republic of Korea"), "PRK": ("North Korea", "북한", "조선", "DPRK"),
    "USA": ("America", "USA", "U.S.", "United States", "미국", "the States"), "GBR": ("Britain", "Great Britain", "UK", "영국"),
    "NLD": ("Holland",), "CZE": ("Czechia", "Czech Republic"), "MMR": ("Burma", "Myanmar", "버마"), "CIV": ("Ivory Coast", "Cote d'Ivoire"),
    "COD": ("DR Congo", "DRC", "Democratic Republic of the Congo", "Congo-Kinshasa", "Zaire"), "COG": ("Congo-Brazzaville", "Republic of the Congo"),
    "SWZ": ("Swaziland", "Eswatini"), "MKD": ("Macedonia", "North Macedonia"), "TUR": ("Turkey", "Türkiye", "터키", "튀르키예"),
    "RUS": ("Russia", "러시아"), "ARE": ("UAE", "Emirates"), "VAT": ("Vatican",), "TLS": ("East Timor", "Timor-Leste"),
    "CPV": ("Cape Verde",), "PSX": ("Palestine",), "TWN": ("Taiwan", "대만", "타이완"), "CHN": ("China", "PRC", "중국"), "HKG": ("Hong Kong", "홍콩"),
    "MAC": ("Macau", "Macao", "마카오"), "DEU": ("Germany", "독일"), "JPN": ("Japan", "일본"), "FRA": ("France", "프랑스"),
    "SAH": ("Western Sahara",), "BIH": ("Bosnia",), "TTO": ("Trinidad",), "KNA": ("St Kitts",), "VCT": ("St Vincent",), "FLK": ("Falklands", "Malvinas"),
}
#: What a film calls a land where the source has its full name in state papers, or another land's (`PGA`).
CALLED = {
    "CHN": {"en": "China", "ko": "중국", "de": "China", "fr": "Chine", "ja": "中国", "zh": "中国", "zht": "中國", "ru": "Китай", "uk": "Китай",
            "it": "Cina", "nl": "China", "pl": "Chiny", "tr": "Çin", "el": "Κίνα", "fa": "چین", "he": "סין", "hi": "चीन", "id": "Tiongkok",
            "bn": "চীন", "ur": "چین"},
    "PRK": {"ko": "북한", "ja": "北朝鮮"}, "KOR": {"ja": "韓国", "zh": "韩国", "zht": "韓國"}, "TWN": {"ko": "대만", "ja": "台湾", "zh": "台湾", "zht": "臺灣"},
    "TUR": {"ko": "튀르키예"}, "USA": {"en": "United States"}, "GMB": {"en": "Gambia"}, "BHS": {"en": "Bahamas"}, "CYN": {"en": "Northern Cyprus"},
    "COD": {"en": "DR Congo", "ko": "콩고민주공화국"}, "COG": {"en": "Congo", "ko": "콩고공화국"}, "FSM": {"en": "Micronesia", "ko": "미크로네시아"},
    "CZE": {"en": "Czechia"}, "PGA": {"en": "Spratly Islands", "ko": "난사 군도", "ja": "南沙諸島", "zh": "南沙群岛", "zht": "南沙群島"},
}
CONTINENTS = {
    "Africa": ("아프리카",), "Antarctica": ("남극", "남극 대륙"), "Asia": ("아시아",), "Europe": ("유럽",), "North America": ("북아메리카", "북미"),
    "Oceania": ("오세아니아",), "South America": ("남아메리카", "남미"),
}
REGIONS = {
    "Eastern Asia": ("East Asia", "동아시아"), "South-Eastern Asia": ("Southeast Asia", "South-East Asia", "동남아시아", "동남아"),
    "Southern Asia": ("South Asia", "남아시아"), "Central Asia": ("중앙아시아",), "Western Asia": ("West Asia", "서아시아"),
    "Northern Europe": ("북유럽",), "Southern Europe": ("남유럽",), "Eastern Europe": ("동유럽",), "Western Europe": ("서유럽",),
    "Northern Africa": ("North Africa", "북아프리카"), "Western Africa": ("West Africa", "서아프리카"), "Eastern Africa": ("East Africa", "동아프리카"),
    "Middle Africa": ("Central Africa", "중앙아프리카"), "Southern Africa": ("남부 아프리카",), "Central America": ("중앙아메리카", "중미"),
    "Caribbean": ("카리브해",), "Melanesia": (), "Micronesia": (), "Polynesia": (), "Australia and New Zealand": (),
}
#: Groups that are no field of Natural Earth's, by code.
GROUPS = {
    "Middle East": ("BHR CYP EGY IRN IRQ ISR JOR KWT LBN OMN PSX QAT SAU SYR TUR ARE YEM", ("중동",)),
    "European Union": ("AUT BEL BGR HRV CYP CZE DNK EST FIN FRA DEU GRC HUN IRL ITA LVA LTU LUX MLT NLD POL PRT ROU SVK SVN ESP SWE",
                       ("EU", "유럽 연합", "유럽연합")),
    "Scandinavia": ("DNK NOR SWE", ("스칸디나비아",)), "Balkans": ("ALB BIH BGR HRV GRC KOS MNE MKD SRB SVN", ("발칸",)),
    "Baltic states": ("EST LVA LTU", ("Baltics", "발트 3국")), "ASEAN": ("BRN KHM IDN LAO MYS MMR PHL SGP THA VNM", ("아세안",)),
}


def key(name: str) -> str:
    """A name without what people write differently: capitals, accents, points, spaces."""
    n = unicodedata.normalize("NFKD", name.casefold().replace("ı", "i").replace("ø", "o").replace("ł", "l").replace("&", "and"))
    n = "".join(c for c in n if not unicodedata.combining(c))
    return re.sub(r"^the(?=.)|[\W_]+", "", unicodedata.normalize("NFC", re.sub(r"^the\s+", "", n)))


@functools.cache
def _named() -> tuple[dict[str, str], dict[str, tuple[str, ...]], dict[str, str]]:
    """Countries by every name, groups by every name, and how each name is written."""
    t = text()["countries"]
    one: dict[str, str] = {}
    many: dict[str, tuple[str, ...]] = {}
    said: dict[str, str] = {}

    def put(to, name, what):
        k = key(name)
        if k and k not in to:
            to[k] = what
            said.setdefault(k, name)

    for code, names in ALSO.items():
        for n in names:
            put(one, n, code)
    order = sorted(t, key=lambda c: -t[c]["people"])
    for pick in (lambda c: [c["name"], c["short"], c["long"]], lambda c: c["iso"], lambda c: c["names"]):
        for code in order:
            for n in pick(t[code]):
                put(one, n, code)
    for code in order:
        put(one, code, code)
    for names, of in ((CONTINENTS, "continent"), (REGIONS, "region")):
        for name, also in names.items():
            codes = tuple(c for c in t if t[c][of] == name)
            for n in (name, *also):
                put(many, n, codes)
    for name, (codes, also) in GROUPS.items():
        for n in (name, *also):
            put(many, n, tuple(codes.split()))
    return one, many, said


def country(name: str) -> str | None:
    """The code of a country by any of its names."""
    return _named()[0].get(key(name))


def called(code: str, language: str) -> str:
    """What a country is called in a language."""
    about = text()["countries"][code]
    k = tongue(language)
    said = CALLED.get(code, {}).get(text()["tongues"][k].lower())
    return said or about["names"][k] or about["name"]


def town_called(row, language: str) -> str:
    """What a town is called in a language: in Korean without the word for a city, as it is said and as maps of Korea, Japan and China have it."""
    k = tongue(language)
    said = row[0] if language == "en" else row[7][k] or row[0]
    if text()["tongues"][k] == "KO" and row[1] in ("KOR", "PRK", "JPN", "CHN", "TWN"):
        said = re.sub(r"(?<=\S\S) ?시$", "", re.sub(r"(특별자치|특별|광역)시$", "시", said))
    return said


def group(name: str) -> tuple[str, ...] | None:
    return _named()[1].get(key(name))


def near(name: str, among=None) -> list[str]:
    """Names like one that is unknown."""
    one, many, said = _named()
    known = [*one, *many] if among is None else [key(a) for a in among]
    write = said if among is None else {key(a): a for a in among}
    out = []
    for k in difflib.get_close_matches(key(name), known, n=8, cutoff=.6):
        if write[k] not in out:
            out.append(write[k])
    return out[:4]


def tongue(language: str) -> int:
    """Which of the names of a country or town is in `language`: "ko", "en", "zh-TW"."""
    code = {"KR": "KO", "JP": "JA", "UA": "UK", "ZHTW": "ZHT", "ZHHK": "ZHT", "GR": "EL", "CN": "ZH"}.get(
        language.upper().replace("-", "").replace("_", ""), language.upper()[:2] if language.upper() != "ZHT" else "ZHT")
    known = text()["tongues"]
    if code not in known:
        raise ValueError(f"language={language!r}: names are known in {', '.join(k.lower() for k in known)}")
    return known.index(code)


@functools.cache
def _towns() -> tuple[dict[str, int], list]:
    rows = text()["places"]
    order = sorted(range(len(rows)), key=lambda i: (-rows[i][4], rows[i][5]))
    out: dict[str, int] = {}
    for i in order:
        out.setdefault(key(rows[i][0]), i)
    for i in order:
        for n in rows[i][7]:
            if n:
                out.setdefault(key(n), i)
                if (short := re.sub(r"(특별시|광역시|특별자치시|시)$", "", n)) != n and len(short) > 1:
                    out.setdefault(key(short), i)
    out.pop("", None)
    return out, rows


def town(name: str) -> tuple | None:
    """A town by any of its names, "Paris" the largest of that name, "Birmingham, United States" the one there: its row in the
    file (name, country, longitude, latitude, people, rank, capital, names)."""
    known, rows = _towns()
    if (i := known.get(key(name))) is not None:
        return tuple(rows[i])
    head, _, land = name.rpartition(",")
    if head and (code := country(land)):
        k = key(head)
        found = [r for r in rows if r[1] == code and (key(r[0]) == k or any(key(n) == k for n in r[7] if n))]
        if found:
            return tuple(max(found, key=lambda r: r[4]))
    return None


def towns_like(name: str) -> list[str]:
    known, rows = _towns()
    return [rows[known[k]][0] for k in difflib.get_close_matches(key(name), list(known), n=3, cutoff=.7)]
