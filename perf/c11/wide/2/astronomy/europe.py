"""Europe by night, made here: a flat sheet of it (Lambert's equal-area map about 47 N 14 E) with its land, its mountains, the lights of
its towns, villages and roads, and the second at which each part of the grid fails.

The coasts and the towns' places and sizes are the library's own atlas; all else is drawn by lot from a hand-written guess of where people live.
"""

import numpy as np
from scipy import ndimage, spatial

import palladion as P
from palladion.maps import atlas

LAT0, LON0, KM = 47., 14., 6371.
INNER = (-.36, -.26, .36, .26)         # radii of the Earth: left, bottom, right, top
OUTER = (-.80, -.30, .80, .70)
FINE, COARSE = (5760, 4160), (3200, 2000)

_a, _b = np.radians(LAT0), np.radians(LON0)
C = np.array([np.cos(_a)*np.cos(_b), np.cos(_a)*np.sin(_b), np.sin(_a)])
E = np.array([-np.sin(_b), np.cos(_b), 0])
N = np.array([-np.sin(_a)*np.cos(_b), -np.sin(_a)*np.sin(_b), np.cos(_a)])


def sheet(lon, lat):
    """Degrees to the sheet."""
    lon, lat = np.radians(lon), np.radians(lat)
    n = np.stack([np.cos(lat)*np.cos(lon), np.cos(lat)*np.sin(lon), np.sin(lat)], -1)
    k = np.sqrt(2/np.maximum(1 + n@C, 1e-9))
    return np.stack([k*(n@E), k*(n@N)], -1)


def ground(q):
    """The sheet to degrees."""
    r2 = np.minimum((q**2).sum(-1), 3.9)[..., None]
    n = C*(1 - r2/2) + (E*q[..., :1] + N*q[..., 1:])*np.sqrt(1 - r2/4)
    return np.degrees(np.arctan2(n[..., 1], n[..., 0])), np.degrees(np.arcsin(np.clip(n[..., 2], -1, 1)))


def grid(box, size):
    x = box[0] + (np.arange(size[0]) + .5)/size[0]*(box[2] - box[0])
    y = box[1] + (np.arange(size[1]) + .5)/size[1]*(box[3] - box[1])
    return np.stack(np.meshgrid(x, y), -1).astype(np.float32)


@P.cached
def filled(at, starts, box, size, over=2):
    """How much of each cell lies in closed rings (points in radians, where each ring starts), by crossings counted along each row."""
    w, h = size[0]*over, size[1]*over
    q = sheet(*np.degrees(at).T)
    q = (q - box[:2])/(np.subtract(box[2:], box[:2]))*(w, h) - .5
    odd = np.zeros((h, w + 1), np.uint8)
    after = np.arange(len(q)) + 1
    after[starts[1:] - 1] = starts[:-1]
    a, b = q, q[after]
    low, high = np.minimum(a[:, 1], b[:, 1]), np.maximum(a[:, 1], b[:, 1])
    first, last = np.clip(np.ceil(low), 0, h).astype(int), np.clip(np.ceil(high), 0, h).astype(int)
    count = last - first
    which = np.repeat(np.arange(len(q)), count)
    row = first[which] + np.arange(count.sum()) - np.repeat(np.cumsum(count) - count, count)
    a, b = a[which], b[which]
    x = a[:, 0] + (row - a[:, 1])/(b[:, 1] - a[:, 1])*(b[:, 0] - a[:, 0])
    np.add.at(odd, (row, np.clip(np.ceil(x), 0, w).astype(int)), 1)
    inside = (np.cumsum(odd, 1, dtype=np.uint8)[:, :w] & 1).astype(np.float32)
    return inside.reshape(size[1], over, size[0], over).mean((1, 3))


def halved(a):
    return .25*(a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2])


def rough(rng, shape, scales, weights):
    """Noise about 0, one part for each scale (in cells), each with a spread of its weight."""
    out = np.zeros(shape, np.float32)
    for s, w in zip(scales, weights):
        k = max(int(s/2), 1)
        small = ndimage.gaussian_filter(rng.normal(size=(shape[0]//k + 8, shape[1]//k + 8)).astype(np.float32), s/k)
        if k > 1:
            small = ndimage.zoom(small, k, order=1)
        small = small[:shape[0], :shape[1]]
        out += w*small/small.std()
    return out


RIDGES = {                                                    # crests by longitude and latitude, half widths in km, how high (1: the Alps)
    "Alps": ([(6.6, 44.2), (6.9, 45.4), (8, 46.2), (10, 46.6), (12, 47), (14, 47.2), (15.4, 47.5)], 75, 1.),
    "Pyrenees": ([(-1.4, 43), (.6, 42.7), (2.4, 42.5)], 45, .85),
    "Carpathians": ([(18.5, 49.3), (20, 49.2), (22.5, 49), (24.5, 47.9), (25.6, 46.6), (25.4, 45.5), (23, 45.4)], 50, .6),
    "Dinarides": ([(14.6, 45.5), (16.4, 44.2), (18.5, 43.1), (20, 42.3), (20.9, 41), (21.5, 39.4)], 60, .6),
    "Apennines": ([(8.6, 44.5), (11, 44.1), (13.2, 42.7), (14.2, 41.8), (15.7, 40.3), (16.3, 39)], 32, .45),
    "Balkan": ([(22.8, 43.3), (25, 42.7), (27, 42.8)], 35, .5), "Rhodope": ([(23.4, 41.9), (25, 41.6)], 40, .55),
    "Scandes": ([(7, 60), (8.4, 61.8), (13, 64.5), (16, 67), (19, 69)], 90, .7), "Atlas": ([(-8, 31.2), (-4.5, 33), (0, 35), (7, 35.5)], 70, .5),
    "Cantabria": ([(-7, 43), (-4, 43.1)], 35, .5), "Nevada": ([(-3.8, 37), (-2.4, 37.3)], 35, .6), "Massif": ([(2.8, 45.2), (3.5, 44.4)], 60, .35),
    "Caucasus": ([(38, 44.2), (42, 43.3), (47, 41.6)], 60, 1.), "Taurus": ([(30, 37), (34, 37.4), (38, 38.3), (42, 38.6)], 90, .6),
    "Highlands": ([(-5.2, 57.6), (-3.8, 57)], 60, .3),
}


def near_line(q, line):
    """The distance to a line of points on the sheet, km."""
    p = sheet(*np.transpose(line))
    best = np.full(q.shape[:-1], 1e9, np.float32)
    for a, b in zip(p[:-1], p[1:]):
        u = np.clip(((q - a)@(b - a))/((b - a)@(b - a)), 0, 1)[..., None]
        best = np.minimum(best, np.linalg.norm(q - a - u*(b - a), axis=-1))
    return best*KM


@P.cached
def heights():
    """A guess of the mountains on the outer sheet, a quarter as fine: 0 low land, 1 the Alps."""
    size = (COARSE[0]//2, COARSE[1]//2)
    q, rng = grid(OUTER, size), np.random.default_rng(3)
    n = rough(rng, q.shape[:2], (2, 5, 12), (.25, .35, .3))
    out = np.zeros(q.shape[:2], np.float32)
    for line, wide, high in RIDGES.values():
        out = np.maximum(out, high*np.exp(-(near_line(q, line)/wide)**2)*np.clip(1 + .8*n, .15, 2))
    return out


def lands():
    """Land on the outer sheet: 1, and 0 water."""
    land, lakes = ((x.at, x.starts) for x in (atlas.mainland(), atlas.water("lake")))
    return np.clip(filled(*land, OUTER, COARSE) - filled(*lakes, OUTER, COARSE), 0, 1)


# Where people live beside the towns named below: longitude, latitude, how far it reaches (km), how many, and how brightly they light it.
PEOPLE = [(4.8, 51.3, 110, 9, 1.2), (6.9, 51.3, 80, 8, 1.), (8.6, 50, 110, 5, .7), (9, 48.7, 110, 5, .7), (11.5, 48.6, 130, 4, .6), (10, 53.2, 150, 3, .6),
          (12.5, 51.6, 160, 4, .6), (-1.6, 53, 130, 8, 1.), (-.4, 51.4, 110, 8, 1.), (-3, 51.5, 90, 3, .9), (-4, 55.8, 70, 3, 1.), (-6.6, 53.3, 130, 2, .8),
          (9.6, 45.4, 100, 9, 1.3), (11.6, 45.2, 90, 6, 1.2), (8, 45, 60, 3, 1.2), (11, 43.8, 60, 3, 1.), (12.6, 42, 80, 4, 1.1), (14.4, 40.9, 60, 6, 1.3),
          (17, 40.9, 90, 4, 1.2), (14.8, 37.4, 90, 4, 1.2), (13, 37.9, 70, 2, 1.1), (16.3, 39, 70, 2, 1.), (13.6, 43, 90, 3, 1.), (9, 40, 110, 1, .9),
          (2.4, 48.7, 100, 5, .9), (3, 50.4, 70, 5, 1.), (4.8, 45.6, 80, 3, .9), (5.4, 43.5, 90, 4, 1.1), (0, 47.5, 260, 4, .55), (1, 44.3, 200, 3, .55),
          (-3, 48.2, 130, 3, .6), (6.8, 48.5, 110, 3, .7), (-8.5, 40.6, 100, 5, 1.2), (-8.2, 42.7, 90, 3, 1.), (-3.8, 40.4, 60, 3, 1.2), (-.6, 39, 90, 5, 1.2),
          (1.6, 41.6, 80, 4, 1.2), (-5, 37.2, 130, 4, 1.1), (-3, 42.5, 150, 2, .8), (-4, 39.5, 220, 2, .8), (8.2, 47.2, 80, 4, .8), (15.5, 48.2, 110, 4, .6),
          (14.8, 50, 130, 6, .7), (17.5, 49.4, 110, 4, .7), (19, 50.2, 80, 6, .9), (19.5, 52, 220, 7, .6), (17, 52.5, 150, 3, .6), (21, 50.3, 120, 4, .6),
          (19, 47.3, 130, 5, .7), (15.8, 46, 90, 3, .8), (20.5, 44.7, 130, 4, .7), (17.5, 44.7, 110, 2, .6), (20.6, 42.4, 90, 3, .7), (25, 44.4, 160, 4, .6),
          (27, 46.8, 140, 4, .5), (23.8, 46.5, 120, 2, .5), (25, 42.5, 160, 3, .6), (22.7, 40.7, 70, 2, 1.), (23.6, 38.1, 60, 3, 1.2), (22, 38, 130, 2, .9),
          (25, 35.2, 80, 1, 1.), (28.8, 41, 90, 5, 1.1), (30.5, 39.8, 200, 4, .8), (35, 37.2, 160, 4, .9), (36, 40.5, 200, 3, .7), (30.5, 50.3, 120, 3, .6),
          (24.5, 49.6, 130, 4, .45), (30, 48.8, 300, 4, .35), (37.5, 48.3, 110, 4, .6), (28, 53.5, 220, 3, .5), (24.5, 55.5, 180, 3, .5), (37.6, 55.7, 130, 7, 1.),
          (38, 52, 350, 5, .5), (31, 59.7, 90, 3, .9), (25.5, 58.8, 100, 1, .6), (24.8, 60.7, 110, 3, .9), (24, 62.5, 200, 2, .7), (18, 59.6, 90, 3, .9),
          (13.4, 57, 170, 4, .8), (10.4, 56, 110, 4, .7), (12.4, 55.7, 60, 3, .8), (10.8, 59.9, 90, 3, 1.), (6.5, 60, 130, 1, .8), (10.4, 63.4, 90, 1, .8),
          (3.2, 36.5, 120, 5, .9), (7, 36.4, 130, 4, .8), (10.4, 36, 110, 5, 1.), (13.3, 32.7, 80, 3, 1.1), (-6, 34, 170, 5, .8), (0, 35.4, 110, 3, .8),
          (31.2, 30.6, 90, 14, 1.4), (35.1, 32.2, 80, 6, 1.4), (36, 34.2, 100, 4, .8), (44.5, 41.5, 150, 2, .6), (45, 48, 400, 3, .4), (50, 54, 350, 4, .5)]

TOWNS = """London Birmingham,United Kingdom|Manchester,United Kingdom|Leeds|Glasgow|Edinburgh|Liverpool,United Kingdom|Newcastle,United Kingdom|Bristol,United Kingdom|Cardiff|Sheffield|Nottingham|Southampton,United Kingdom|Plymouth,United Kingdom|Norwich,United Kingdom|Aberdeen,United Kingdom|Inverness|Belfast|Dublin,Ireland|Cork|Galway|Limerick
Paris|Lyon|Marseille|Lille|Toulouse|Bordeaux|Nantes|Nice|Strasbourg|Rennes|Montpellier|Grenoble|Toulon|Dijon|Reims|Le Havre|Rouen|Brest,France|Clermont-Ferrand|Limoges|Tours|Orleans|Le Mans|Angers|Caen|Metz|Nancy|Mulhouse|Besancon|Perpignan|Pau|Bayonne|Poitiers|La Rochelle|Amiens|Troyes|Avignon|Ajaccio|Bastia
Brussels|Antwerp|Gent|Liege|Amsterdam|Rotterdam|The Hague|Utrecht|Eindhoven|Groningen|Arnhem|Luxembourg|Charleroi
Berlin|Hamburg|Munich|Cologne|Frankfurt|Stuttgart|Dusseldorf|Dortmund|Essen|Leipzig|Dresden|Hannover|Nuremberg|Bremen|Duisburg|Bonn|Mannheim|Karlsruhe|Augsburg|Wiesbaden|Freiburg|Kiel|Lubeck|Rostock|Erfurt|Magdeburg|Kassel|Saarbrucken|Regensburg|Ulm|Wurzburg|Chemnitz|Bielefeld|Munster|Osnabruck|Cottbus|Schwerin|Braunschweig
Zurich|Geneva|Basel|Bern|Lausanne|Vienna|Graz|Linz|Salzburg|Innsbruck|Klagenfurt
Rome|Milan|Naples|Turin|Palermo|Genoa|Bologna|Florence|Bari|Catania|Venice|Verona|Messina|Padova|Trieste|Taranto|Brescia|Parma|Modena|Livorno|Cagliari|Perugia|Ancona|Pescara|Foggia|Salerno|Reggio di Calabria|Reggio Calabria|Cosenza|Catanzaro|Siracusa|Sassari|Rimini|Ravenna|Bergamo|Trento|Bolzano|Udine|La Spezia|Pisa|Siena|Lecce|Brindisi|Potenza|Campobasso|L'Aquila|Trapani|Agrigento|Ragusa,Italy|Marsala|Gela|Piacenza|Ferrara|Latina|Terni|Olbia|Crotone|Valletta|San Marino|Monaco
Madrid|Barcelona,Spain|Valencia,Spain|Seville|Zaragoza|Malaga|Bilbao|Murcia|Palma|Granada,Spain|Alicante|Cordoba,Spain|Valladolid|Vigo|Gijon|Oviedo|La Coruna|Santander,Spain|San Sebastian|Pamplona,Spain|Almeria|Cadiz|Cartagena,Spain|Burgos|Salamanca,Spain|Badajoz|Albacete|Toledo,Spain|Leon,Spain|Castello|Tarragona|Lisbon|Porto|Coimbra|Braga|Faro|Setubal|Gibraltar
Warsaw|Krakow|Lodz|Wroclaw|Poznan|Gdansk|Szczecin|Katowice|Lublin|Bialystok|Bydgoszcz|Rzeszow|Kielce|Olsztyn|Torun|Radom|Gdynia
Prague|Brno|Ostrava|Plzen|Liberec|Bratislava|Kosice|Budapest|Debrecen|Szeged|Pecs|Miskolc|Gyor
Bucharest|Cluj-Napoca|Timisoara|Iasi|Constanta|Craiova|Brasov|Galati|Ploiesti|Oradea|Bacau|Arad|Sibiu|Pitesti|Chisinau|Sofia|Plovdiv|Varna|Burgas|Ruse|Stara Zagora|Pleven
Belgrade|Novi Sad|Nis|Zagreb|Split|Rijeka|Osijek|Zadar|Dubrovnik|Sarajevo|Banja Luka|Mostar|Tuzla|Ljubljana|Maribor|Skopje|Pristina|Podgorica|Tirana|Durres|Vlore
Athens|Thessaloniki|Patra|Larissa|Iraklio|Volos|Ioannina|Kavala|Rhodes|Chania|Kalamata
Istanbul|Ankara|Izmir|Bursa|Antalya|Adana|Konya|Eskisehir|Samsun|Kayseri|Gaziantep|Trabzon|Mersin|Denizli|Edirne|Izmit|Nicosia
Kiev|Kharkiv|Odessa,Ukraine|Dnipropetrovsk|Lviv|Donetsk|Zaporizhzhya|Kryvyy Rih|Mykolayiv|Vinnytsya|Poltava|Chernihiv|Zhytomyr|Cherkasy|Rivne|Chernivtsi|Uzhgorod|Simferopol|Sevastopol|Kherson
Minsk|Homyel|Mahilyow|Vitsyebsk|Hrodna|Brest,Belarus|Vilnius|Kaunas|Klaipeda|Riga|Daugavpils|Tallinn|Tartu|Kaliningrad
Moscow,Russia|St. Petersburg,Russia|Voronezh|Smolensk|Bryansk|Kursk|Tula|Rostov|Krasnodar|Tver|Yaroslavl|Orel|Belgorod|Pskov|Murmansk|Petrozavodsk|Volgograd|Saratov|Samara,Russia|Kazan|Nizhny Novgorod|Sochi
Stockholm|Goteborg|Malmo|Uppsala|Linkoping|Orebro|Norrkoping|Vasteras|Jonkoping|Umea|Sundsvall|Lulea|Oslo|Bergen|Trondheim|Stavanger|Kristiansand|Tromso|Bodo|Copenhagen|Arhus|Odense|Aalborg|Esbjerg|Helsinki|Tampere|Turku|Oulu|Jyvaskyla|Kuopio|Lahti|Vaasa|Reykjavik
Algiers|Oran|Constantine|Annaba|Setif|Batna|Bejaia|Biskra|Tunis|Sfax|Sousse|Gabes|Bizerte|Kairouan|Tripoli,Libya|Misratah|Banghazi|Casablanca|Rabat|Fez|Tangier|Tetouan|Oujda|Marrakesh|Meknes|Melilla
Cairo,Egypt|Alexandria,Egypt|Port Said|Tel Aviv|Jerusalem|Haifa|Beirut|Damascus|Aleppo|Amman|Tbilisi|Yerevan"""


def towns():
    """Longitude, latitude and people of the towns above that the atlas knows, and how many of the names it doesn't."""
    out, unknown = [], []
    for name in TOWNS.replace("\n", "|").replace("London ", "London|").split("|"):
        row = atlas.town(name.replace(",", ", "))
        unknown.append(name) if row is None else out.append((row[2], row[3], max(row[4], 4e4)))
    return np.array(sorted(set(out), key=lambda r: -r[2])), unknown


def lights():
    """The lights on the inner sheet as fine as it is, and on the outer: 1 is the middle of a large town."""
    return lit(towns()[0], lands(), heights())


@P.cached
def lit(known, coarse_land, high):
    rng = np.random.default_rng(11)
    cell = (INNER[2] - INNER[0])/FINE[0]*KM                       # km
    w, h = (int(round((OUTER[k + 2] - OUTER[k])*KM/cell)) for k in (0, 1))      # the whole sheet at the fine scale
    lon, lat, people = known.T
    at = (sheet(lon, lat) - OUTER[:2])*KM/cell
    land = ndimage.zoom(coarse_land, 4, order=1)

    def look(a, p):                                               # of a table over the outer sheet, at cells of the fine one
        return a[np.clip((p[:, 1]/h*a.shape[0]).astype(int), 0, a.shape[0] - 1), np.clip((p[:, 0]/w*a.shape[1]).astype(int), 0, a.shape[1] - 1)]

    def put(out, p, v):
        ok = (p[:, 0] >= 0) & (p[:, 0] < w - 1) & (p[:, 1] >= 0) & (p[:, 1] < h - 1)
        p, v = p[ok], v[ok]
        i, f = p.astype(int), p - p.astype(int)
        for dy in (0, 1):
            for dx in (0, 1):
                np.add.at(out, (i[:, 1] + dy, i[:, 0] + dx), v*np.abs(1 - dx - f[:, 0])*np.abs(1 - dy - f[:, 1]))

    points, wide = np.zeros((h, w), np.float32), np.zeros((h, w), np.float32)
    patchy = rough(rng, high.shape, (2, 5, 14), (.6, .6, .5))      # land that is empty and land that is full

    # Where people live beside the towns that have a name here: places, and how brightly they are lit.
    spots, shine = [], []
    for x, y, reach, many, bright in PEOPLE:
        middle, reach = (sheet(x, y) - OUTER[:2])*KM/cell, 1.3*reach/cell
        n = int(1000*many)
        spots.append(middle + reach*rng.normal(size=(n, 2)))
        shine.append(np.full(n, bright))
    for n, bright in ((52000, .5),):                               # and thinly everywhere
        p = np.c_[rng.uniform(0, w, n), rng.uniform(0, h, n)]
        lo, la = ground(p/(KM/cell) + OUTER[:2])
        keep = rng.uniform(size=n) < np.exp(-np.maximum(la - 60, 0)/2.5)*np.exp(-np.maximum(34 - la, 0)/.5)*np.exp(-np.maximum(lo - 40, 0)/12)
        spots.append(p[keep])
        shine.append(np.full(keep.sum(), bright))
    shore = np.argwhere((coarse_land > .15) & (coarse_land < .85))[:, ::-1]*4 + 2.     # and along the coasts of the south
    lo, la = ground(shore/(KM/cell) + OUTER[:2])
    south = np.exp(-np.maximum(la - 45, 0)/3)*(lo < 37)
    keep = rng.uniform(size=len(shore)) < .30*south*np.exp(.9*look(patchy, shore))
    spots.append(shore[keep] + rng.normal(0, 2/cell, (keep.sum(), 2)))
    shine.append(np.full(keep.sum(), 1.))
    p, v = np.concatenate(spots), np.concatenate(shine)
    keep = rng.uniform(size=len(p)) < .42*np.exp(.95*look(patchy, p))*look(land, p)*np.exp(-4*look(high, p))
    p, v = p[keep], v[keep]

    small = rng.uniform(size=len(p)) < .075                        # some are towns of ten to two hundred thousand
    their = np.minimum(9e3*rng.uniform(size=small.sum())**-.8, 2.2e5)
    all_at, all_people = np.concatenate([at, p[small]]), np.concatenate([people, their])
    shines = np.concatenate([np.ones(len(at)), v[small]])
    put(points, p[~small], v[~small]*np.exp(rng.normal(-2.75, 1.05, (~small).sum())))

    # Towns: blocks and arms about a middle, and smaller places round them.
    blocks = rough(rng, (1024, 1024), (.8, 1.8, 4.5), (.7, .6, .5))
    for i in np.argsort(-all_people):
        (x, y), much = all_at[i], all_people[i]/1e5
        r = 1.75*much**.42/cell
        if not (-50 < x < w + 50 and -50 < y < h + 50):
            continue
        k = int(5.5*r) + 3
        x0, x1, y0, y1 = max(int(x) - k, 0), min(int(x) + k, w), max(int(y) - k, 0), min(int(y) + k, h)
        if x1 <= x0 or y1 <= y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1) - x, np.arange(y0, y1) - y)
        d, a = np.hypot(gx, gy)/r, np.arctan2(gy, gx)
        d = d*(1 + .28*np.cos(2*(a - rng.uniform(0, 3.2))) + .16*np.cos(3*(a - rng.uniform(0, 3.2))))      # no town is round
        o = rng.integers(0, 400, 2)
        b = blocks[np.ix_((np.arange(y0, y1) + o[0]) % 1024, (np.arange(x0, x1) + o[1]) % 1024)]
        arms = sum(np.maximum(np.cos(a - t + .25*b), 0)**(60*np.maximum(d, .4)) for t in rng.uniform(0, 2*np.pi) + np.arange(5)*np.pi/2.5 + rng.normal(0, .4, 5))
        body = 1.1*np.exp(-(d/.75)**1.6)*np.exp(.3*b) + .75*np.exp(-d/.85)*np.exp(.85*b - .35) + .3*arms*np.exp(-d/1.5)*np.exp(.7*b)
        wide[y0:y1, x0:x1] += body*np.clip(1.4 - d/5.5, 0, 1)*shines[i]*np.clip(.55 + .25*np.log10(much), .22, .95)*np.exp(rng.normal(0, .15))
        n = int(24*much**.6)
        near = all_at[i] + rng.normal(size=(n, 2))*(1.2 + rng.exponential(1.8, (n, 1)))*r + rng.normal(size=(n, 2))*4/cell
        put(points, near, shines[i]*look(land, near)*np.exp(rng.normal(-1.7, .9, n)))

    # Roads between towns that have no other between them: a faint line between the large ones, places strung along it, and between the small ones those alone.
    def roads(at, people, longest, line, share):
        tri, tree = spatial.Delaunay(at), spatial.cKDTree(at)
        edges = np.unique(np.sort(np.concatenate([tri.simplices[:, [0, 1]], tri.simplices[:, [1, 2]], tri.simplices[:, [2, 0]]]), 1), axis=0)
        a, b = at[edges[:, 0]], at[edges[:, 1]]
        long = np.hypot(*(b - a).T)
        ok = (long*cell < longest) & (long > 2) & (tree.query(.5*(a + b))[0] > .49*long)
        for i, j in edges[ok]:
            a, b = at[i], at[j]
            long = np.hypot(*(b - a))
            n = max(int(long*1.4), 8)
            s = np.linspace(0, 1, n)
            bend = sum(rng.normal()*long*.05/k**1.1*np.sin(np.pi*k*s) for k in range(1, 9))
            q = a + s[:, None]*(b - a) + bend[:, None]*np.array([a[1] - b[1], b[0] - a[0]])/long
            size = np.clip(np.sqrt(min(people[i], people[j])/3e5), .35, 1.8)
            close = np.minimum(s, 1 - s)*long*cell
            v = line*size*(1 + 3*np.exp(-close/14))*np.exp(rng.normal(0, .9, n))*look(land, q)*np.exp(-2*look(high, q))
            put(points, q, v)
            beads = rng.uniform(size=n) < share*(1 + 2*np.exp(-close/14))
            put(points, q[beads] + rng.normal(0, 1.3/cell, (beads.sum(), 2)), look(land, q[beads])*np.exp(rng.normal(-2.3, .8, beads.sum())))

    roads(at, people, 420, .011, .07)
    large = all_people > 2.2e4
    roads(all_at[large], all_people[large], 130, .0035, .045)

    all_ = ndimage.gaussian_filter(points, .55)*2.6 + ndimage.gaussian_filter(points, 1.7)*1.3 + wide
    all_ *= np.clip(1.3*ndimage.uniform_filter(land, 3) - .15, 0, 1)
    x0, y0 = int(round((INNER[0] - OUTER[0])*KM/cell)), int(round((INNER[1] - OUTER[1])*KM/cell))
    inner = all_[y0:y0 + FINE[1], x0:x0 + FINE[0]]
    outer = all_.reshape(h//4, 4, w//4, 4).mean((1, 3))
    return inner.astype(np.float16), outer.astype(np.float16)


@P.cached
def grid_fails(front, last, spread=.34):
    """The second at which each place of the outer sheet goes dark: by districts, from the north, as `front` says ((latitude, second), ...),
    with `last` = (longitude, latitude, km, second) the places that hold out."""
    size = (COARSE[0]//2, COARSE[1]//2)
    rng = np.random.default_rng(23)
    q = grid(OUTER, size)
    seeds = grid(OUTER, (64, 40)).reshape(-1, 2) + rng.uniform(-.4, .4, (64*40, 2))*(1.6/64)
    lon, lat = ground(seeds)
    late = np.interp(-(lat + .10*(lon - 14) + rng.normal(0, .5, len(lat))), [-a for a, _ in front], [b for _, b in front]) + spread*rng.uniform(-1, 1, len(lat))
    bend = np.stack([rough(rng, q.shape[:2], (3, 9, 22), (.0012, .0025, .004)) for _ in range(2)], -1)
    out = late[spatial.cKDTree(seeds).query((q + bend).reshape(-1, 2))[1]].reshape(q.shape[:2])
    single = rough(rng, out.shape, (.7,), (1,))                   # no two streets at once
    out += .13*single
    for x, y, km, second in last:                                 # from its outskirts in
        d = np.maximum(np.linalg.norm(q + bend - sheet(x, y), axis=-1)*KM - .35*km, 0)
        out = np.maximum(out, second - 1.1*(d/km)**1.15*np.clip(1 + .55*single, .1, 3))
    return out.astype(np.float16)


if __name__ == "__main__":                                        # the sheets as pictures, to look at
    import os, subprocess, time
    os.makedirs("out", exist_ok=True)

    def png(name, a):
        a = (np.clip(a[::-1], 0, 1)*255).astype(np.uint8)
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "gray", "-s", f"{a.shape[1]}x{a.shape[0]}", "-i", "-", f"out/{name}.png"],
                       input=a.tobytes(), check=True)

    t = time.time()
    print("unknown:", towns()[1], len(towns()[0]))
    png("land", halved(lands())*.5 + .5*heights()); print("land", time.time() - t)
    inner, outer = lights(); print("lights", time.time() - t, inner.shape, outer.shape, inner.max(), np.quantile(inner, [.5, .9, .99, .999]))
    png("outer", (outer/1.)**(1/2.2)); png("inner", (halved(halved(inner.astype(np.float32))))**(1/2.2)); png("crop", inner[600:1700, 1900:3800].astype(np.float32)**(1/2.2))
