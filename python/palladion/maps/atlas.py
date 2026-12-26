"""The world as data: countries put together from the pieces that `data/world.npz` holds (tools/maps/build_world.py), in the
eyes of whoever is asked, with every point's detail and the place it comes from as the outline gets finer."""

from __future__ import annotations

import difflib
import functools
import json
import re
import unicodedata
from pathlib import Path

import numpy as np

from .areas import UNIT, Areas, Border, Lines, inside, made

FILE = Path(__file__).with_name("data") / "world.npz"
FINEST, STEP = 3.7e-5, 1.09  # a point's detail is FINEST * STEP ** code, in radii of the Earth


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


class Atlas(Areas):
    """The world as `by` draws it: "" for who holds what (Natural Earth's own view), or one of its 31 viewpoints."""

    def __init__(self, by: str = ""):
        t = text()
        owner = t["owner"]
        names = t["countries"]
        view = owner if not by else [v if v in names else o for v, o in zip(t["views"][by], owner)]
        most = [v if v in names else o for v, o in zip(t["views"]["KO"], owner)]
        self.by = by
        self.owner: list[str] = [o or "" for o in view]  # of each piece
        f = _file()
        borders = []
        for k, (a, b) in enumerate(zip(f["land_left"].tolist(), f["land_right"].tolist())):
            u, v = ((self.owner[p],) if p >= 0 and self.owner[p] else () for p in (a, b))
            # Who holds a land and whose it is by most states' count don't agree: the line between is there, as a disputed one.
            split = a >= 0 and b >= 0 and (owner[a] == owner[b]) != (most[a] == most[b])
            if u != v or split:
                borders.append(Border(k, u, v, split or bool(f["land_kind"][k])))
        super().__init__(*_lines("land"), borders)
        self.codes = [c for c in names if c in self.ways]

    def find(self, name: str) -> str | None:
        return country(name)

    def group(self, name: str) -> tuple[str, ...] | None:
        return group(name)

    def near(self, name: str) -> list[str]:
        return near(name)

    def name(self, code: str) -> str:
        return text()["countries"][code]["name"]

    def called(self, code: str, language: str) -> str:
        return called(code, language)

    def label(self, code: str) -> tuple[float, float]:
        return tuple(text()["countries"][code]["label"])

    def about(self, code: str) -> dict:
        return text()["countries"][code]


@functools.cache
def mainland() -> Lines:
    """All land, without a border in it."""
    f, one = _file(), ("land",)
    sides = [(one if a >= 0 else (), one if b >= 0 else ()) for a, b in zip(f["land_left"].tolist(), f["land_right"].tolist())]
    return Areas(*_lines("land"), [Border(k, a, b) for k, (a, b) in enumerate(sides) if a != b]).rings("land")


def water(kind: str, lands: Areas | None = None, region: frozenset | None = None) -> Lines:
    """The lakes or the rivers; of a region of `lands` those that begin in it."""
    return _water(kind, None if region is None else lands, region)


@functools.cache
def _water(kind: str, lands: Areas | None, region: frozenset | None) -> Lines:
    points, starts, detail = _lines(kind)
    n = len(starts) - 1
    cut = 1 if kind == "lake" else 0
    which = range(n) if region is None else np.flatnonzero(inside(points[(starts[:-1] + starts[1:]) // 2] * UNIT, [lands.rings(c) for c in region])).tolist()
    return made([points[starts[i]:starts[i + 1] - cut] for i in which],
                [detail[starts[i]:starts[i + 1] - cut] for i in which], kind == "lake")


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
