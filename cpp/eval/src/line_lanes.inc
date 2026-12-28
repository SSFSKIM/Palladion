// Included once per build of the kernels (line_lanes.cpp), inside a namespace and under that build's target
// attribute.

#define PLD_INLINE static inline __attribute__((always_inline))

typedef double D __attribute__((ext_vector_type(8)));
typedef long I __attribute__((ext_vector_type(8)));  // what comparing D gives: a mask a lane
static_assert(sizeof(long) == sizeof(double) && kWide == 8);

// By reference, as a vector passed by value has another form in every build.
PLD_INLINE void load(D& v, const double* p) { v = *reinterpret_cast<const D*>(p); }
PLD_INLINE void store(double* p, const D& v) { *reinterpret_cast<D*>(p) = v; }
PLD_INLINE void pick(D& out, const I& mask, const D& a, const D& b) { out = (D)((mask & (I)a) | (~mask & (I)b)); }
PLD_INLINE void least(D& out, const D& a, const D& b) { pick(out, a < b, a, b); }
PLD_INLINE void most(D& out, const D& a, const D& b) { pick(out, a > b, a, b); }

/// An interval a lane.
struct R {
  D lo, hi;
};
PLD_INLINE void load(R& r, const double* rows, int order, std::size_t i) {
  load(r.lo, rows + std::size_t(2 * order) * kLanes + i), load(r.hi, rows + std::size_t(2 * order + 1) * kLanes + i);
}
PLD_INLINE void store(double* rows, int order, std::size_t i, const R& r) {
  store(rows + std::size_t(2 * order) * kLanes + i, r.lo), store(rows + std::size_t(2 * order + 1) * kLanes + i, r.hi);
}
PLD_INLINE void plus(R& r, const R& a) { r.lo += a.lo, r.hi += a.hi; }
PLD_INLINE void times(R& r, const R& a, const R& b) {
  const D p = a.lo * b.lo, q = a.lo * b.hi, s = a.hi * b.lo, t = a.hi * b.hi;
  D x, y;
  least(x, p, q), least(y, s, t), least(r.lo, x, y);
  most(x, p, q), most(y, s, t), most(r.hi, x, y);
}
/// By a number that isn't negative.
PLD_INLINE void times(R& r, double k, const R& a) { r.lo = k * a.lo, r.hi = k * a.hi; }
PLD_INLINE void square(R& r, const R& a) {
  const D p = a.lo * a.lo, q = a.hi * a.hi;
  D x;
  least(x, p, q), most(r.hi, p, q);
  const D zero = (D)0.0;
  pick(r.lo, (a.lo <= zero) & (a.hi >= zero), zero, x);
}

// The lanes rough in `a` and `b`.
PLD_INLINE void rough_of(double* out, const Operand* of, int count, std::size_t n) {
  for (std::size_t i = 0; i < n; i += kWide) {
    I m = (I)0;
    for (int k = 0; k < count; ++k)
      if (of[k].top > 1) m |= *reinterpret_cast<const I*>(of[k].rows + kRough * kLanes + i);
    *reinterpret_cast<I*>(out + kRough * kLanes + i) = m;
  }
}

static bool finite(const double* rows, std::size_t count, std::size_t n) {
  D sum = (D)0.0;  // inf - inf and NaN - NaN are NaN
  for (std::size_t r = 0; r < count; ++r)
    for (std::size_t i = 0; i < n; i += kWide) {
      D x;
      load(x, rows + r * kLanes + i);
      sum += x - x;
    }
  double s = 0;
  for (int l = 0; l < 8; ++l) s += sum[l];
  return s == 0;
}

static void settle(double* rows, std::size_t n) {
  for (std::size_t i = 0; i < n; i += kWide) {
    D sum = (D)0.0;
    for (std::size_t r = 4; r < 10; ++r) {
      D x;
      load(x, rows + r * kLanes + i);
      sum += x - x;
    }
    *reinterpret_cast<I*>(rows + kRough * kLanes + i) |= sum != (D)0.0;
  }
}

static void add(double* out, Operand a, Operand b, int top, std::size_t n) {
  for (int c = 0; c <= top; ++c)
    for (std::size_t i = 0; i < n; i += kWide) {
      R x{(D)0.0, (D)0.0}, y{(D)0.0, (D)0.0};
      if (c <= a.top) load(x, a.rows, c, i);
      if (c <= b.top) load(y, b.rows, c, i);
      plus(x, y);
      store(out, c, i, x);
    }
  if (top > 1) {
    const Operand of[2] = {a, b};
    rough_of(out, of, 2, n);
  }
}
static void subtract(double* out, Operand a, Operand b, int top, std::size_t n) {
  for (int c = 0; c <= top; ++c)
    for (std::size_t i = 0; i < n; i += kWide) {
      R x{(D)0.0, (D)0.0}, y{(D)0.0, (D)0.0};
      if (c <= a.top) load(x, a.rows, c, i);
      if (c <= b.top) load(y, b.rows, c, i);
      const R r{x.lo - y.hi, x.hi - y.lo};
      store(out, c, i, r);
    }
  if (top > 1) {
    const Operand of[2] = {a, b};
    rough_of(out, of, 2, n);
  }
}
static void offset(double* out, Operand a, double lo, double hi, bool less, int top, std::size_t n) {
  const D below = (D)lo, above = (D)hi;
  for (int c = 0; c <= top; ++c)
    for (std::size_t i = 0; i < n; i += kWide) {
      R x{(D)0.0, (D)0.0};
      if (c <= a.top) load(x, a.rows, c, i);
      if (less) {
        const R r{c ? -x.hi : below - x.hi, c ? -x.lo : above - x.lo};
        store(out, c, i, r);
      } else {
        const R r{c ? x.lo : x.lo + below, c ? x.hi : x.hi + above};
        store(out, c, i, r);
      }
    }
  if (top > 1) rough_of(out, &a, 1, n);
}

template <class F>
PLD_INLINE void each_end(double* out, Operand a, bool turns, int top, std::size_t n, F f) {
  for (int c = 0; c <= top; ++c)
    for (std::size_t i = 0; i < n; i += kWide) {
      R x{(D)0.0, (D)0.0};
      if (c <= a.top) load(x, a.rows, c, i);
      f(x.lo), f(x.hi);
      const R r{turns ? x.hi : x.lo, turns ? x.lo : x.hi};
      store(out, c, i, r);
    }
  if (top > 1) rough_of(out, &a, 1, n);
}
static void scale(double* out, Operand a, double by, int top, std::size_t n) {
  const D k = (D)by;
  each_end(out, a, by < 0, top, n, [&k](D& x) __attribute__((always_inline)) { x *= k; });
}
static void divide(double* out, Operand a, double by, int top, std::size_t n) {
  const D k = (D)by;
  each_end(out, a, by < 0, top, n, [&k](D& x) __attribute__((always_inline)) { x /= k; });
}
static void scale_between(double* out, Operand a, double lo, double hi, int top, std::size_t n) {
  const R k{(D)lo, (D)hi};
  for (int c = 0; c <= top; ++c)
    for (std::size_t i = 0; i < n; i += kWide) {
      R x{(D)0.0, (D)0.0}, r;
      if (c <= a.top) load(x, a.rows, c, i);
      times(r, x, k);
      store(out, c, i, r);
    }
  if (top > 1) rough_of(out, &a, 1, n);
}

static void multiply(double* out, Operand a, Operand b, int top, std::size_t n) {
  for (std::size_t i = 0; i < n; i += kWide) {
    R x[5], y[5];
    for (int c = 0; c <= top; ++c) {
      if (c <= a.top) load(x[c], a.rows, c, i);
      if (c <= b.top) load(y[c], b.rows, c, i);
    }
    for (int c = 0; c <= top; ++c) {
      R sum{(D)0.0, (D)0.0};
      bool first = true;
      for (int j = c > b.top ? c - b.top : 0; j <= (c < a.top ? c : a.top); ++j) {
        R p;
        times(p, x[j], y[c - j]);
        if (first) sum = p, first = false;
        else plus(sum, p);
      }
      store(out, c, i, sum);
    }
  }
  if (top > 1) {
    const Operand of[2] = {a, b};
    rough_of(out, of, 2, n);
  }
}

/// The coefficients 2 to 4 of g(a), from its own 1 to 4.
PLD_INLINE void composed(double* out, Operand a, const R (&g)[5], std::size_t i) {
  R a1, a11, t, u;
  load(a1, a.rows, 1, i);
  square(a11, a1);
  if (a.top <= 1) {
    times(t, g[2], a11), store(out, 2, i, t);
    times(u, a1, a11), times(t, g[3], u), store(out, 3, i, t);
    square(u, a11), times(t, g[4], u), store(out, 4, i, t);
    return;
  }
  R a2, a3, a4, r;
  load(a2, a.rows, 2, i), load(a3, a.rows, 3, i), load(a4, a.rows, 4, i);
  times(r, g[1], a2), times(t, g[2], a11), plus(r, t), store(out, 2, i, r);
  times(r, g[1], a3), times(u, a1, a2), times(t, g[2], u), times(t, 2.0, t), plus(r, t);
  times(u, a1, a11), times(t, g[3], u), plus(r, t), store(out, 3, i, r);
  times(r, g[1], a4), square(u, a2), times(t, a1, a3), times(t, 2.0, t), plus(u, t), times(t, g[2], u), plus(r, t);
  times(u, a11, a2), times(t, g[3], u), times(t, 3.0, t), plus(r, t);
  square(u, a11), times(t, g[4], u), plus(r, t), store(out, 4, i, r);
}
static void compose(double* out, Operand a, const double* g, std::size_t n) {
  rough_of(out, &a, 1, n);
  for (std::size_t i = 0; i < n; i += kWide) {
    R t[5];
    for (int c = 1; c <= 4; ++c) load(t[c], g, c - 1, i);
    composed(out, a, t, i);
  }
  settle(out, n);
}

// ---------------------------------------------------------------- sine and cosine

/// Both of x, |x| at most kFar: x less the nearest whole number of quarter turns, in two doubles (the first quarter in
/// three parts, of 33 bits, 33 and 53, so that each product with that number is exact but the last), and the minimax
/// polynomials of fdlibm (Sun, 1993) over an eighth of a turn. `turned` holds the quarter's number, modulo 4.
constexpr double kFar = 0x1p20;
PLD_INLINE void sine_cosine(D& s, D& c, const D& x) {
  const D far = (D)0x1.8p52;
  const D shifted = x * 6.36619772367581382433e-01 + far, q = shifted - far;
  const D r0 = x - q * 1.57079632673412561417e+00;
  const D w0 = q * 6.07710050630396597660e-11, r = r0 - w0;
  const D w = q * 2.02226624879595063154e-21 - ((r0 - r) - w0);
  const D y = r - w, tail = (r - y) - w;
  const D z = y * y, v = z * y;
  const D p = 8.33333333332248946124e-03 +
              z * (-1.98412698298579493134e-04 +
                   z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
  const D sine = y - ((z * (0.5 * tail - v * p) - tail) - v * -1.66666666666666324348e-01);
  const D zz = z * z;
  const D e = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * 2.48015872894767294178e-05)) +
              zz * zz * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11));
  const D half = 0.5 * z, near = (D)1.0 - half;
  const D cosine = near + ((((D)1.0 - near) - half) + (z * e - y * tail));
  const I quarter = (I)shifted, one = (I)1L, two = (I)2L;
  const I odd = (quarter & one) == one;
  D a, b;
  pick(a, odd, cosine, sine), pick(b, odd, sine, cosine);
  // The sine turns its sign in the third and the fourth quarter, the cosine in the second and the third.
  s = (D)((I)a ^ ((quarter & two) << 62)), c = (D)((I)b ^ (((quarter + one) & two) << 62));
}
/// Of the lanes from i on, which are finite; those too far by the library.
PLD_INLINE void sine_cosine(D& s, D& c, const D& x, const D& size) {
  sine_cosine(s, c, x);
  const I far = ~(size <= (D)kFar);
  long any = 0;
  for (int l = 0; l < 8; ++l) any |= far[l];
  if (__builtin_expect(any != 0, 0))
    for (int l = 0; l < 8; ++l)
      if (far[l]) s[l] = library_sine(true, x[l]), c[l] = library_sine(false, x[l]);
}
PLD_INLINE void size_of(D& out, const D& x) { out = (D)((I)x & (I)std::numeric_limits<long>::max()); }

/// The enclosures of the sine and the cosine over [a.lo, a.hi].
PLD_INLINE void sine_cosine(R& s, R& c, const R& a) {
  const D one = (D)1.0;
  D s0, c0, s1, c1, size0, size1, size;
  size_of(size0, a.lo), size_of(size1, a.hi), most(size, size0, size1);
  sine_cosine(s0, c0, a.lo, size), sine_cosine(s1, c1, a.hi, size);
  // The kernels' own rounding, twice an ulp of 1.
  const D slack = (D)0x1p-51;
  least(s.lo, s0, s1), most(s.hi, s0, s1), least(c.lo, c0, c1), most(c.hi, c0, c1);
  s.lo -= slack, s.hi += slack, c.lo -= slack, c.hi += slack;
  // Which quarter turns lie between the ends, or as near one as the reduction's rounding.
  D reach;
  most(reach, one, size);
  const D near = reach * 1e-12, turn = (D)6.36619772367581382433e-01;
  const D from = a.lo * turn - near, to = a.hi * turn + near;
  const auto holds = [&](I& out, double quarter) __attribute__((always_inline)) {  // one that is `quarter` modulo 4
    const D last = __builtin_elementwise_floor((to - quarter) * 0.25) * 4.0 + quarter;
    out = last >= from;
  };
  I m;
  holds(m, 1), pick(s.hi, m, one, s.hi), holds(m, 3), pick(s.lo, m, -one, s.lo);
  holds(m, 0), pick(c.hi, m, one, c.hi), holds(m, 2), pick(c.lo, m, -one, c.lo);
  least(s.hi, s.hi, one), least(c.hi, c.hi, one), most(s.lo, s.lo, -one), most(c.lo, c.lo, -one);
  // A box of a number so large that the turns can't be told: every value.
  const I lost = ~(size < (D)0x1p40);
  pick(s.lo, lost, -one, s.lo), pick(s.hi, lost, one, s.hi), pick(c.lo, lost, -one, c.lo), pick(c.hi, lost, one, c.hi);
}

static void sine(double* out, Operand a, bool is_sin, int top, std::size_t n) {
  if (top > 1) rough_of(out, &a, 1, n);
  for (std::size_t i = 0; i < n; i += kWide) {
    R x, s, c, d, r;
    load(x, a.rows, 0, i), load(d, a.rows, 1, i);
    sine_cosine(s, c, x);
    const R minus{-s.hi, -s.lo};
    const R &v = is_sin ? s : c, &k = is_sin ? c : minus;  // sin' = cos, cos' = -sin
    store(out, 0, i, v);
    times(r, k, d);
    store(out, 1, i, r);
    if (top <= 1) continue;
    R g[5];
    g[1] = k;
    g[2] = {v.hi * -0.5, v.lo * -0.5};
    g[3] = {k.hi * (-1.0 / 6), k.lo * (-1.0 / 6)};
    g[4] = {v.lo * (1.0 / 24), v.hi * (1.0 / 24)};
    composed(out, a, g, i);
  }
  if (top > 1) settle(out, n);
}

static void sine_points(double* out, const double* a, bool is_sin, bool slopes, std::size_t n) {
  for (std::size_t i = 0; i < n; i += kWide) {
    D x, s, c, size;
    load(x, a + i), size_of(size, x);
    sine_cosine(s, c, x, size);
    store(out + i, is_sin ? s : c);
    if (!slopes) continue;
    D d, r;
    load(d, a + kLanes + i);
    r = (is_sin ? c : -s) * d;
    pick(r, d == (D)0.0, (D)0.0, r);
    store(out + kLanes + i, r);
  }
}

// ---------------------------------------------------------------- tables

/// The segment, and the share of it at x, which is within the grid.
PLD_INLINE void place(I& segment, D& share, const TableGrid& t, const D& x) {
  const double last = double(t.count) - 1;
  const D s = (x - t.min) / (t.max - t.min) * last;
  D at = __builtin_elementwise_floor(s);
  least(at, at, (D)(last - 1));
  share = s - at;
  segment = __builtin_convertvector(at, I);
}
/// The segments counted from the table's first sample; those that aren't the table's, which nothing asks, its nearest.
PLD_INLINE void own_segments(I& out, const LineTable& t, const std::int64_t* segment) {
  const I first = (I)long(t.first), last = (I)(long(t.size) - 2), zero = (I)0L;
  I at = *reinterpret_cast<const I*>(segment) - first;
  const I below = at < zero, above = at > last;
  at = (at & ~below & ~above) | (last & above);
  out = at;
}
PLD_INLINE void gather(D& out, const double* from, const I& at) {
  for (int l = 0; l < 8; ++l) out[l] = from[at[l]];
}
/// On the line between two samples, never beyond either.
PLD_INLINE void between(D& out, const D& a, const D& b, const D& share) {
  D low, high;
  out = a + share * (b - a);
  least(low, a, b), most(high, a, b);
  most(out, out, low), least(out, out, high);
}

static void place_points(const TableGrid& t, const double* x, Places& out, std::size_t n) {
  for (std::size_t i = 0; i < n; i += kWide) {
    D v, in, share;
    I segment;
    load(v, x + i);
    const I before = v < (D)t.min, past = v >= (D)t.max, none = ~((v - v) == (D)0.0);
    most(in, v, (D)t.min), least(in, in, (D)t.max);
    pick(in, none, (D)t.min, in);
    place(segment, share, t, in);
    pick(share, before, (D)-1.0, share), pick(share, past, (D)2.0, share);
    pick(share, none, (D)std::numeric_limits<double>::quiet_NaN(), share);
    store(out.share + i, share);
    *reinterpret_cast<I*>(out.segment + i) = segment;
  }
}
static void read_points(double* out, const LineTable& t, const Places& at, const double* a, bool slopes, std::size_t n) {
  for (std::size_t i = 0; i < n; i += kWide) {
    I segment;
    own_segments(segment, t, at.segment + i);
    D p, q, share, v;
    load(share, at.share + i);
    gather(p, t.at(), segment), gather(q, t.at() + 1, segment);
    between(v, p, q, share);
    const I before = share < (D)0.0, past = share > (D)1.0, none = share != share;
    pick(v, before, p, v), pick(v, past, q, v), pick(v, none, (D)std::numeric_limits<double>::quiet_NaN(), v);
    if (slopes) {
      D rise, d, r;
      gather(rise, t.rise(), segment);
      load(d, a + kLanes + i);
      r = rise * d;
      pick(r, before | past | none | (d == (D)0.0), (D)0.0, r);
      store(out + kLanes + i, r);
    }
    store(out + i, v);
  }
}

static void place_boxes(const TableGrid& t, const double* rows, const std::uint8_t* marks, BoxPlaces& out, std::size_t n) {
  const D low = (D)t.min, high = (D)t.max;
  for (std::size_t i = 0; i < n; i += kWide) {
    D lo, hi, from, to, x, share0, share1, dlo, dhi;
    I k0, k1;
    load(lo, rows + i), load(hi, rows + kLanes + i);
    load(dlo, rows + 2 * kLanes + i), load(dhi, rows + 3 * kLanes + i);
    const I inside = (lo > low) & (hi < high) & (lo <= hi) & (((dlo - dlo) + (dhi - dhi)) == (D)0.0);
    pick(from, inside, lo, low), pick(to, inside, hi, low);
    place(k0, share0, t, from), place(k1, share1, t, to);
    // Clear of the samples: expr_ops.cpp's knot_near, whose few ulps are the place's own rounding.
    x = __builtin_convertvector(k1, D) + 1.0;
    const D near = x * (8 * std::numeric_limits<double>::epsilon());
    *reinterpret_cast<I*>(out.plain + i) = inside & (k0 == k1) & (share0 > near) & ((1.0 - share1) > near);
    *reinterpret_cast<I*>(out.segment + i) = k0;
    store(out.from + i, share0), store(out.to + i, share1);
  }
  if (marks)
    for (std::size_t i = 0; i < n; ++i)
      if (marks[i]) out.plain[i] = 0;
}
static void read_boxes(double* out, const LineTable& t, const BoxPlaces& at, Operand a, int top, std::size_t n) {
  if (top > 1) rough_of(out, &a, 1, n);
  for (std::size_t i = 0; i < n; i += kWide) {
    I segment;
    own_segments(segment, t, at.segment + i);
    D p, q, from, to, x, y;
    R v, rise, d, r;
    load(from, at.from + i), load(to, at.to + i);
    gather(p, t.lo(), segment), gather(q, t.lo() + 1, segment);
    between(x, p, q, from), between(y, p, q, to), least(v.lo, x, y);
    if (t.around) gather(p, t.hi(), segment), gather(q, t.hi() + 1, segment), between(x, p, q, from), between(y, p, q, to);
    most(v.hi, x, y);
    store(out, 0, i, v);
    gather(rise.lo, t.rise_lo(), segment), rise.hi = rise.lo;
    if (t.around) gather(rise.hi, t.rise_hi(), segment);
    for (int c = 1; c <= top; ++c) {
      if (c <= a.top) load(d, a.rows, c, i), times(r, rise, d);
      else r.lo = r.hi = (D)0.0;
      store(out, c, i, r);
    }
    if (top > 1) *reinterpret_cast<I*>(out + kRough * kLanes + i) |= ~*reinterpret_cast<const I*>(at.plain + i);
  }
}

static void weigh(double* out, const double* rows, std::size_t count, std::size_t width, const double* by) {
  typedef double U __attribute__((ext_vector_type(8), aligned(8)));
  const std::size_t whole = width / 8 * 8;
  for (std::size_t r = 0; r < count; ++r) {
    const double* row = rows + r * width;
    D sum = (D)0.0;
    for (std::size_t c = 0; c < whole; c += 8) sum += *reinterpret_cast<const U*>(row + c) * *reinterpret_cast<const U*>(by + c);
    double s = ((sum[0] + sum[4]) + (sum[1] + sum[5])) + ((sum[2] + sum[6]) + (sum[3] + sum[7]));
    for (std::size_t c = whole; c < width; ++c) s += row[c] * by[c];
    out[r] = s;
  }
}
static void extent(const double* lo, const double* hi, std::size_t count, double& low, double& high) {
  typedef double U __attribute__((ext_vector_type(8), aligned(8)));
  low = lo[0], high = hi[0];
  std::size_t i = 0;
  if (count >= 8) {
    D l = *reinterpret_cast<const U*>(lo), h = *reinterpret_cast<const U*>(hi);
    for (i = 8; i + 8 <= count; i += 8) {
      const D x = *reinterpret_cast<const U*>(lo + i), y = *reinterpret_cast<const U*>(hi + i);
      least(l, x, l), most(h, y, h);
    }
    for (int k = 0; k < 8; ++k) low = l[k] < low ? l[k] : low, high = h[k] > high ? h[k] : high;
  }
  for (; i < count; ++i) low = lo[i] < low ? lo[i] : low, high = hi[i] > high ? hi[i] : high;
}

// ---------------------------------------------------------------- points

template <class V, class S>
PLD_INLINE void of_points(double* out, const double* a, const double* b, bool slopes, std::size_t n, V value, S slope) {
  for (std::size_t i = 0; i < n; i += kWide) {
    D x, y, r;
    load(x, a + i), load(y, b + i);
    value(r, x, y);
    if (slopes) {
      D dx, dy, d;
      load(dx, a + kLanes + i), load(dy, b + kLanes + i);
      slope(d, x, y, dx, dy);
      store(out + kLanes + i, d);
    }
    store(out + i, r);
  }
}
static void add_points(double* out, const double* a, const double* b, bool slopes, std::size_t n) {
  of_points(out, a, b, slopes, n, [](D& r, const D& x, const D& y) __attribute__((always_inline)) { r = x + y; },
            [](D& r, const D&, const D&, const D& dx, const D& dy) __attribute__((always_inline)) { r = dx + dy; });
}
static void subtract_points(double* out, const double* a, const double* b, bool slopes, std::size_t n) {
  of_points(out, a, b, slopes, n, [](D& r, const D& x, const D& y) __attribute__((always_inline)) { r = x - y; },
            [](D& r, const D&, const D&, const D& dx, const D& dy) __attribute__((always_inline)) { r = dx - dy; });
}
static void multiply_points(double* out, const double* a, const double* b, bool slopes, std::size_t n) {
  of_points(out, a, b, slopes, n, [](D& r, const D& x, const D& y) __attribute__((always_inline)) { r = x * y; },
            [](D& r, const D& x, const D& y, const D& dx, const D& dy) __attribute__((always_inline)) {
              // A slope of 0 stays 0 whatever it is multiplied by.
              const D zero = (D)0.0;
              D p, q;
              pick(p, dx == zero, zero, y * dx), pick(q, dy == zero, zero, x * dy);
              r = p + q;
            });
}
static void divide_points(double* out, const double* a, const double* b, bool slopes, std::size_t n) {
  of_points(out, a, b, slopes, n, [](D& r, const D& x, const D& y) __attribute__((always_inline)) { r = x / y; },
            [](D& r, const D& x, const D& y, const D& dx, const D& dy) __attribute__((always_inline)) {
              const D zero = (D)0.0;
              D q;
              pick(q, dy == zero, zero, x / y * dy);
              const D rise = dx - q;
              pick(r, rise == zero, zero, rise / y);
            });
}
static void offset_points(double* out, const double* a, double by, bool less, bool slopes, std::size_t n) {
  const D k = (D)by;
  for (std::size_t i = 0; i < n; i += kWide) {
    D x, d;
    load(x, a + i);
    store(out + i, less ? k - x : x + k);
    if (!slopes) continue;
    load(d, a + kLanes + i);
    store(out + kLanes + i, less ? -d : d);
  }
}
static void scale_points(double* out, const double* a, double by, bool slopes, std::size_t n) {
  const D k = (D)by;
  for (std::size_t i = 0; i < n; i += kWide) {
    D x, d;
    load(x, a + i);
    store(out + i, x * k);
    if (!slopes) continue;
    load(d, a + kLanes + i);
    pick(d, d == (D)0.0, (D)0.0, k * d);
    store(out + kLanes + i, d);
  }
}

constexpr Kernels kKernels{&add, &subtract, &offset, &scale, &scale_between, &divide, &multiply, &sine, &compose, &finite, &settle,
                           &place_boxes, &read_boxes, &add_points, &subtract_points, &multiply_points, &divide_points, &scale_points, &offset_points, &sine_points,
                           &place_points, &read_points, &weigh, &extent};
#undef PLD_INLINE
