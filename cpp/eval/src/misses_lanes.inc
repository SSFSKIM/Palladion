// Included once per build of the kernels (misses_lanes.cpp), inside a namespace and under that build's target attribute.
typedef float F __attribute__((ext_vector_type(kTiles)));
typedef double D __attribute__((ext_vector_type(kTiles)));
typedef double Kept __attribute__((ext_vector_type(kTiles), aligned(64)));  // D as Row and Block hold it: they lie at 64 bytes, not at a D's 128
typedef long I __attribute__((ext_vector_type(kTiles)));  // what comparing D gives
#define PLD_IN static inline __attribute__((always_inline))
PLD_IN F load(const float* p) { return *reinterpret_cast<const F*>(p); }
PLD_IN void store(float* p, F v) { *reinterpret_cast<F*>(p) = v; }
PLD_IN D load(const double* p) { return *reinterpret_cast<const Kept*>(p); }
PLD_IN void store(double* p, D v) { *reinterpret_cast<Kept*>(p) = v; }
PLD_IN F least(F a, F b) { return __builtin_elementwise_min(a, b); }
PLD_IN F most(F a, F b) { return __builtin_elementwise_max(a, b); }
PLD_IN D least(D a, D b) { return __builtin_elementwise_min(a, b); }
PLD_IN D most(D a, D b) { return __builtin_elementwise_max(a, b); }
PLD_IN D size(D a) { return __builtin_elementwise_abs(a); }
PLD_IN D pick(I mask, D a, D b) { return (D)((mask & (I)a) | (~mask & (I)b)); }
PLD_IN F up(D x) { return __builtin_convertvector(least(x, (D)__builtin_inf()), F) * 1.0000002f; }  // no less than x, as a float; what is no number is infinite

PLD_IN void range(Row& o, int r, D lo, D hi) {
  store(o.lo[r], lo), store(o.hi[r], hi);
  store(o.w[r], up(hi - lo));
}
// The lesser of two is the one that is a number: infinity times nought counts as the width of the range.
PLD_IN void put(Row& o, int way, int k, F d, F e) {
  const F w = load(o.w[range_of(k)]);
  store(o.d[way][k], least(d, w)), store(o.e[way][k], least(e, w));
}
#define PLD_EDGES for (int way = 0; way < kWays; ++way) for (int k = 0; k < kWidths; ++k)
#define PLD_RANGES for (int r = 0; r < kRanges; ++r)

PLD_IN double middle(Both b) { return .5 * (b.lo + b.hi); }
PLD_IN double half(Both b) { return .5 * (b.hi - b.lo); }
PLD_IN double greatest(Both b) { return __builtin_fmax(__builtin_fabs(b.lo), __builtin_fabs(b.hi)); }
// Of a line, its range over each tile, and what it changes along the longest edges.
PLD_IN void reach(const Both* l, const Block& b, D* lo, D* hi, F* d) {
  PLD_RANGES {
    const D u = load(b.u[r]), v = load(b.v[r]), at = (D)middle(l[0]) + u * middle(l[1]) + v * middle(l[2]);
    const D open = half(l[0]) + size(u) * half(l[1]) + size(v) * half(l[2]);  // nought at an instant
    const D by = load(b.hu[r]) * greatest(l[1]) + load(b.hv[r]) * greatest(l[2]) + open;
    lo[r] = at - by, hi[r] = at + by;
  }
  const D du = __builtin_convertvector(load(b.du), D), dv = __builtin_convertvector(load(b.dv), D);
  d[0] = up(size(du) * greatest(l[1])), d[1] = up(size(dv) * greatest(l[2]));
  d[2] = up(size(du * middle(l[1]) + dv * middle(l[2])) + size(du) * half(l[1]) + size(dv) * half(l[2]));
}
static void line(Row& o, const Both* l, const Block& b) {
  D lo[kRanges], hi[kRanges];
  F d[kWays];
  reach(l, b, lo, hi, d);
  PLD_RANGES range(o, r, lo[r], hi[r]);
  float by = 1;
  for (int k = 0; k < kWidths; ++k, by *= .5f)
    for (int way = 0; way < kWays; ++way) store(o.d[way][k], d[way] * by), store(o.e[way][k], (F)0.f);
}
static void add(Row& o, const Row& a, const Row& b) {
  PLD_RANGES range(o, r, load(a.lo[r]) + load(b.lo[r]), load(a.hi[r]) + load(b.hi[r]));
  PLD_EDGES put(o, way, k, load(a.d[way][k]) + load(b.d[way][k]), load(a.e[way][k]) + load(b.e[way][k]));
}
static void sub(Row& o, const Row& a, const Row& b) {
  PLD_RANGES range(o, r, load(a.lo[r]) - load(b.hi[r]), load(a.hi[r]) - load(b.lo[r]));
  PLD_EDGES put(o, way, k, load(a.d[way][k]) + load(b.d[way][k]), load(a.e[way][k]) + load(b.e[way][k]));
}
static void shift(Row& o, const Row& a, Both by) {
  PLD_RANGES range(o, r, load(a.lo[r]) + by.lo, load(a.hi[r]) + by.hi);
  PLD_EDGES store(o.d[way][k], load(a.d[way][k])), store(o.e[way][k], load(a.e[way][k]));
}
// a * by.
PLD_IN void times(const Row& a, int r, Both by, D& lo, D& hi) {
  const D al = load(a.lo[r]), ah = load(a.hi[r]), p = al * by.lo, q = al * by.hi, s = ah * by.lo, t = ah * by.hi;
  lo = least(least(p, q), least(s, t)), hi = most(most(p, q), most(s, t));
}
static void scale(Row& o, const Row& a, Both by) {
  PLD_RANGES {
    D lo, hi;
    times(a, r, by, lo, hi);
    range(o, r, lo, hi);
  }
  const F s = up((D)greatest(by));
  PLD_EDGES put(o, way, k, load(a.d[way][k]) * s, load(a.e[way][k]) * s);
}
static void more(Row& o, const Row& a, const Row& b, Both by) {
  PLD_RANGES {
    D lo, hi;
    times(b, r, by, lo, hi);
    range(o, r, load(a.lo[r]) + lo, load(a.hi[r]) + hi);
  }
  const F s = up((D)greatest(by));
  PLD_EDGES put(o, way, k, load(a.d[way][k]) + load(b.d[way][k]) * s, load(a.e[way][k]) + load(b.e[way][k]) * s);
}
static void mul(Row& o, const Row& a, const Row& b) {
  F sa[kRanges], sb[kRanges];
  PLD_RANGES {
    const D al = load(a.lo[r]), ah = load(a.hi[r]), bl = load(b.lo[r]), bh = load(b.hi[r]);
    const D p = al * bl, q = al * bh, s = ah * bl, t = ah * bh;
    range(o, r, least(least(p, q), least(s, t)), most(most(p, q), most(s, t)));
    sa[r] = up(most(size(al), size(ah))), sb[r] = up(most(size(bl), size(bh)));
  }
  PLD_EDGES {
    const int r = range_of(k);
    const F da = load(a.d[way][k]), db = load(b.d[way][k]);
    put(o, way, k, sa[r] * db + sb[r] * da, sa[r] * load(b.e[way][k]) + sb[r] * load(a.e[way][k]) + .25f * da * db);
  }
}
static void square(Row& o, const Row& a) {
  F s[kRanges];
  PLD_RANGES {
    const D lo = load(a.lo[r]), hi = load(a.hi[r]), x = most(size(lo), size(hi)), y = most(most(lo, -hi), (D)0.0);
    range(o, r, y * y, x * x);
    s[r] = 2 * up(x);
  }
  PLD_EDGES {
    const F d = load(a.d[way][k]), t = s[range_of(k)];
    put(o, way, k, t * d, t * load(a.e[way][k]) + .25f * d * d);
  }
}
// Good to some 1e-11 as far as a million: what is further is anywhere from -1 to 1.
PLD_IN void turn(D q, D& s, D& c) {
  const D n = __builtin_elementwise_floor(q * 0.6366197723675814 + .5), r = (q - n * 1.5707963267341256) - n * 6.077100506506192e-11, z = r * r;
  const D a = r + r * z * (-1.6666666666666632e-1 + z * (8.333333333322118e-3 + z * (-1.984126982958954e-4 + z * (2.7557313621385722e-6 + z * (-2.5050747762857807e-8 + z * 1.5896230157654656e-10)))));
  const D b = 1 - .5 * z + z * z * (4.16666666666666e-2 + z * (-1.388888888887411e-3 + z * (2.480158728885e-5 + z * (-2.7557314351390663e-7 + z * (2.087570084197473e-9 - z * 1.1358536521387682e-11)))));
  const D m = n - 4 * __builtin_elementwise_floor(n * .25);  // 0 to 3
  const I odd = (m == 1) | (m == 3), low = m >= 2, turned = (m == 1) | (m == 2);
  const D x = pick(odd, b, a), y = pick(odd, a, b);
  s = pick(low, -x, x), c = pick(turned, -y, y);
}
// The range of the sine from `from` to `to`; how steep it is there at most, and an eighth of how much it bends.
PLD_IN void sine(Row& o, int r, D lo, D hi, F& s, F& q) {
  constexpr double kPi = 3.14159265358979323846;
  D sl, cl, sh, ch;
  turn(lo, sl, cl), turn(hi, sh, ch);
  const D high = __builtin_elementwise_floor(hi / kPi - .5 + 1e-9), first = __builtin_elementwise_floor(lo / kPi - .5 - 1e-9);  // its extremes: at (n + .5) pi
  const D passed = high - first, even = __builtin_elementwise_floor(high * .5) * 2;
  const I far = ~((size(lo) < 1e6) & (size(hi) < 1e6)), some = passed >= 1, both = (passed >= 2) | far;
  // The last extreme that it passes is the highest where its number is even, else the lowest.
  const I top = both | (some & (high == even)), bottom = both | (some & (high != even));
  const D highest = pick(top, (D)1.0, least(most(sl, sh) + 1e-9, (D)1.0)), smallest = pick(bottom, (D)-1.0, most(least(sl, sh) - 1e-9, (D)-1.0));
  range(o, r, smallest, highest);
  const I level = far | (__builtin_elementwise_floor(hi / kPi + 1e-9) != __builtin_elementwise_floor(lo / kPi - 1e-9));  // the cosine's: at n pi
  s = up(pick(level, (D)1.0, least(most(size(cl), size(ch)) + 1e-9, (D)1.0)));
  q = up(most(size(smallest), size(highest))) * .125f;
}
static void wave(Row& o, const Row& a, double turned) {
  F s[kRanges], q[kRanges];
  PLD_RANGES sine(o, r, load(a.lo[r]) + turned, load(a.hi[r]) + turned, s[r], q[r]);
  PLD_EDGES {
    const int r = range_of(k);
    const F d = load(a.d[way][k]);
    put(o, way, k, s[r] * d, s[r] * load(a.e[way][k]) + q[r] * d * d);
  }
}
static void wave_of(Row& o, const Both* l, const Block& b, double turned) {
  D lo[kRanges], hi[kRanges];
  F d[kWays], s[kRanges], q[kRanges];
  reach(l, b, lo, hi, d);
  PLD_RANGES sine(o, r, lo[r] + turned, hi[r] + turned, s[r], q[r]);
  float by = 1;
  for (int k = 0; k < kWidths; ++k, by *= .5f)
    for (int way = 0; way < kWays; ++way) {
      const F x = d[way] * by;
      put(o, way, k, s[range_of(k)] * x, q[range_of(k)] * x * x);
    }
}
static void length(Row& o, const Row* const* a, int count, Both constant) {
  F by[kRanges];
  PLD_RANGES {
    D lo = (D)constant.lo, hi = (D)constant.hi;
    for (int i = 0; i < count; ++i) {
      const D l = load(a[i]->lo[r]), h = load(a[i]->hi[r]), x = most(size(l), size(h)), y = most(most(l, -h), (D)0.0);
      lo += y * y, hi += x * x;
    }
    lo = __builtin_elementwise_sqrt(lo), hi = __builtin_elementwise_sqrt(hi);
    range(o, r, lo, hi);
    by[r] = up(1 / (8 * lo));
  }
  PLD_EDGES {
    F d = (F)0.f, e = (F)0.f;
    for (int i = 0; i < count; ++i) {
      const F x = load(a[i]->d[way][k]), y = load(a[i]->e[way][k]);
      d += x * x, e += y * y;
    }
    const F root = __builtin_elementwise_sqrt(d);  // convex, and never steeper than 1
    put(o, way, k, root * 1.000001f, (__builtin_elementwise_sqrt(e) + least(root * .5f, d * by[range_of(k)])) * 1.000001f);
  }
}
static void either(Row& o, const Row& a, const Row& b, bool larger) {
  F of_a[kRanges], of_b[kRanges], corner[kRanges];
  PLD_RANGES {
    const D al = load(a.lo[r]), ah = load(a.hi[r]), bl = load(b.lo[r]), bh = load(b.hi[r]);
    range(o, r, larger ? most(al, bl) : least(al, bl), larger ? most(ah, bh) : least(ah, bh));
    const I is_a = larger ? al >= bh : ah <= bl, is_b = larger ? bl >= ah : bh <= al;
    of_a[r] = up(pick(is_b, (D)0.0, (D)1.0)), of_b[r] = up(pick(is_a, (D)0.0, (D)1.0)), corner[r] = up(pick(is_a | is_b, (D)0.0, (D).25));
  }
  PLD_EDGES {
    const int r = range_of(k);
    const F da = load(a.d[way][k]) * of_a[r], db = load(b.d[way][k]) * of_b[r];
    put(o, way, k, most(da, db), most(load(a.e[way][k]) * of_a[r], load(b.e[way][k]) * of_b[r]) + corner[r] * (da + db));
  }
}
static void bend(Row& o, const Row* const* a, int count, const Bend& by) {
  PLD_EDGES {
    const int r = range_of(k);
    F d = (F)0.f, e = (F)0.f, l = (F)0.f;
    for (int i = 0; i < count; ++i) {
      const F x = load(a[i]->d[way][k]), s = load(by.s[i][r]);
      d += s * x, e += s * load(a[i]->e[way][k]), l += load(by.l[i][r]) * x;
    }
    const F da = load(a[0]->d[way][k]);
    F q = load(by.aa[r]) * (da * da);
    if (count > 1) {
      const F db = load(a[1]->d[way][k]);
      q += load(by.bb[r]) * (db * db) + load(by.ab[r]) * (da * db);
    }
    put(o, way, k, d, e + least(l, q * .125f));
  }
}
static void line_at(Points& o, const Both* l, const Points& u, const Points& v) { store(o.at, (D)l[0].lo + load(u.at) * l[1].lo + load(v.at) * l[2].lo); }
static void mix_at(Points& o, const Points& a, double x, const Points& b, double y, double z) { store(o.at, load(a.at) * x + load(b.at) * y + z); }
static void mul_at(Points& o, const Points& a, const Points& b) { store(o.at, load(a.at) * load(b.at)); }
static void wave_at(Points& o, const Points& a, double turned) {
  D s, c;
  turn(load(a.at) + turned, s, c);
  store(o.at, s);
}
static constexpr Kernels kThese{line, add, sub, shift, scale, more, mul, square, wave, wave_of, length, either, bend, line_at, mix_at, mul_at, wave_at};
#undef PLD_IN
#undef PLD_EDGES
#undef PLD_RANGES
