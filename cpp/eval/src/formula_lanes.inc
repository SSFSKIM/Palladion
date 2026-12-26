// Included once per build of the kernels (formula_lanes.cpp), inside a namespace and under that build's
// target attribute.

template <int W>
struct Vec {
  typedef double D __attribute__((ext_vector_type(W)));
  typedef long I __attribute__((ext_vector_type(W)));  // what comparing D gives: a mask a lane
  static_assert(sizeof(long) == sizeof(double));
};

template <int W>
struct K {
  using D = typename Vec<W>::D;
  using I = typename Vec<W>::I;

  static inline __attribute__((always_inline)) void load(D& v, const double* p) { v = *reinterpret_cast<const D*>(p); }
  static inline __attribute__((always_inline)) void store(double* p, const D& v) { *reinterpret_cast<D*>(p) = v; }

  // Each lane one or the other, by an all-ones mask.
  static inline __attribute__((always_inline)) void pick(D& out, const I& mask, const D& a, const D& b) {
    out = (D)((mask & (I)a) | (~mask & (I)b));
  }

  static void run(const Run* runs, std::size_t count, const Op* ops, const double* constants, const GeneralOp* general,
                  double* rows) {
    for (const Run* r = runs; r != runs + count; ++r) {
      const Op* o = ops + r->begin;
      const Op* const end = o + r->count;
#define PLD_ROW(i) (rows + std::size_t(i) * W)
#define PLD_BINARY(name, expression)             \
  case Kernel::name:                             \
    for (; o != end; ++o) {                      \
      D x, y;                                    \
      load(x, PLD_ROW(o->a));                    \
      load(y, PLD_ROW(o->b));                    \
      store(PLD_ROW(o->out), expression);        \
    }                                            \
    break;
#define PLD_CONSTANT(name, expression)           \
  case Kernel::name:                             \
    for (; o != end; ++o) {                      \
      D x;                                       \
      load(x, PLD_ROW(o->a));                    \
      const D y = (D)constants[o->b];            \
      store(PLD_ROW(o->out), expression);        \
    }                                            \
    break;
#define PLD_UNARY(name, expression)              \
  case Kernel::name:                             \
    for (; o != end; ++o) {                      \
      D x;                                       \
      load(x, PLD_ROW(o->a));                    \
      store(PLD_ROW(o->out), expression);        \
    }                                            \
    break;
#define PLD_COMPARE(name, expression)            \
  case Kernel::name:                             \
    for (; o != end; ++o) {                      \
      D x, y;                                    \
      load(x, PLD_ROW(o->a));                    \
      load(y, PLD_ROW(o->b));                    \
      const I m = expression;                    \
      store(PLD_ROW(o->out), (D)(m & (I)one));   \
    }                                            \
    break;
      const D one = (D)1.0, zero = (D)0.0;
      const I sign = (I)std::numeric_limits<long>::min();
      switch (r->kernel) {
        PLD_BINARY(AddRR, x + y)
        PLD_BINARY(SubRR, x - y)
        PLD_BINARY(MulRR, x * y)
        PLD_BINARY(DivRR, x / y)
        PLD_CONSTANT(AddRC, x + y)
        PLD_CONSTANT(SubRC, x - y)
        PLD_CONSTANT(SubCR, y - x)
        PLD_CONSTANT(MulRC, x * y)
        PLD_CONSTANT(DivRC, x / y)
        PLD_CONSTANT(DivCR, y / x)
        PLD_UNARY(Neg, (D)((I)x ^ sign))
        PLD_UNARY(Sqrt, __builtin_elementwise_sqrt(x))
        PLD_UNARY(Abs, (D)((I)x & ~sign))
        PLD_UNARY(Floor, __builtin_elementwise_floor(x))
        PLD_UNARY(Ceil, __builtin_elementwise_ceil(x))
        PLD_COMPARE(Lt, x < y)
        PLD_COMPARE(Le, x <= y)
        PLD_COMPARE(Eq, x == y)
        PLD_COMPARE(And, (x != zero) & (y != zero))
        PLD_COMPARE(Or, (x != zero) | (y != zero))
        case Kernel::Not:
          for (; o != end; ++o) {
            D x;
            load(x, PLD_ROW(o->a));
            store(PLD_ROW(o->out), (D)((x == zero) & (I)one));
          }
          break;
        case Kernel::Min:  // expr_ops.cpp v_min: a NaN first operand, a NaN second, then min_picks_first
          for (; o != end; ++o) {
            D x, y, v;
            load(x, PLD_ROW(o->a));
            load(y, PLD_ROW(o->b));
            const I first = (x != x) | ((y == y) & ((x < y) | ((x == y) & ((I)x < (I)zero))));
            pick(v, first, x, y);
            store(PLD_ROW(o->out), v);
          }
          break;
        case Kernel::Max:
          for (; o != end; ++o) {
            D x, y, v;
            load(x, PLD_ROW(o->a));
            load(y, PLD_ROW(o->b));
            const I first = (x != x) | ((y == y) & ((y < x) | ((x == y) & ((I)x >= (I)zero))));
            pick(v, first, x, y);
            store(PLD_ROW(o->out), v);
          }
          break;
        case Kernel::Select:
          for (; o != end; ++o) {
            D c, x, y, v;
            load(c, PLD_ROW(o->a));
            load(x, PLD_ROW(o->b));
            load(y, PLD_ROW(o->c));
            const I chosen = (c < zero) | (c > zero) | (c != c);  // != 0, a NaN included
            pick(v, chosen, x, y);
            store(PLD_ROW(o->out), v);
          }
          break;
        case Kernel::Splat:
          for (; o != end; ++o) store(PLD_ROW(o->out), (D)constants[o->a]);
          break;
        case Kernel::Call1: {
          const OpContext context;
          for (; o != end; ++o) {
            const double* x = PLD_ROW(o->a);
            double* v = PLD_ROW(o->out);
            for (int l = 0; l < W; ++l) v[l] = r->rule(x + l, context);
          }
          break;
        }
        case Kernel::General:
          for (; o != end; ++o) {
            const GeneralOp& g = general[o->c];
            const double *a = PLD_ROW(o->a), *b = PLD_ROW(o->b);
            double* v = PLD_ROW(o->out);
            for (int l = 0; l < W; ++l) {
              const double x[kMostOperands] = {a[l], b[l]};
              v[l] = g.rule(x, g.context);
            }
          }
          break;
        case Kernel::Several:
          for (; o != end; ++o) {
            const GeneralOp& g = general[o->a];
            double* v = PLD_ROW(o->out);
            for (int l = 0; l < W; ++l) {
              double x[kMostOperands] = {};
              for (std::uint32_t k = 0; k < g.count; ++k) x[k] = PLD_ROW(g.in[k])[l];
              v[l] = g.rule(x, g.context);
            }
          }
          break;
        case Kernel::Count: break;
      }
#undef PLD_BINARY
#undef PLD_CONSTANT
#undef PLD_UNARY
#undef PLD_COMPARE
    }
  }

  static void points(const double* rows, const PointsOut& out) {
    const D zero = (D)0.0;
    D lo[2] = {(D)__builtin_inf(), (D)__builtin_inf()}, hi[2] = {(D)-__builtin_inf(), (D)-__builtin_inf()};
    for (std::size_t k = 0; k + 1 < out.count; k += 2) {
      D x, y;
      load(x, PLD_ROW(out.rows[k]));
      load(y, PLD_ROW(out.rows[k + 1]));
      const I drawn = ((x - x) == zero) & ((y - y) == zero);
      pick(lo[0], drawn & (x < lo[0]), x, lo[0]);
      pick(lo[1], drawn & (y < lo[1]), y, lo[1]);
      pick(hi[0], drawn & (hi[0] < x), x, hi[0]);
      pick(hi[1], drawn & (hi[1] < y), y, hi[1]);
    }
    store(out.box, lo[0]);
    store(out.box + W, lo[1]);
    store(out.box + 2 * W, hi[0]);
    store(out.box + 3 * W, hi[1]);
    std::size_t k = 0;
    if constexpr (W == 8) {  // eight coordinates of eight lanes turned at once
      for (; k + 8 <= out.count; k += 8) {
        D a[8], b[8], c[8];
        for (int j = 0; j < 8; ++j) load(a[j], PLD_ROW(out.rows[k + std::size_t(j)]));
        for (int j = 0; j < 8; j += 2) {
          b[j] = __builtin_shufflevector(a[j], a[j + 1], 0, 8, 2, 10, 4, 12, 6, 14);
          b[j + 1] = __builtin_shufflevector(a[j], a[j + 1], 1, 9, 3, 11, 5, 13, 7, 15);
        }
        for (int j = 0; j < 8; j += 4)
          for (int i = 0; i < 2; ++i) {
            c[j + i] = __builtin_shufflevector(b[j + i], b[j + i + 2], 0, 1, 8, 9, 4, 5, 12, 13);
            c[j + i + 2] = __builtin_shufflevector(b[j + i], b[j + i + 2], 2, 3, 10, 11, 6, 7, 14, 15);
          }
        for (int i = 0; i < 4; ++i) {
          typedef double U __attribute__((ext_vector_type(8), aligned(8)));
          *reinterpret_cast<U*>(out.points[i] + k) = __builtin_shufflevector(c[i], c[i + 4], 0, 1, 2, 3, 8, 9, 10, 11);
          *reinterpret_cast<U*>(out.points[i + 4] + k) = __builtin_shufflevector(c[i], c[i + 4], 4, 5, 6, 7, 12, 13, 14, 15);
        }
      }
    }
    for (; k < out.count; ++k)
      for (int l = 0; l < W; ++l) out.points[l][k] = PLD_ROW(out.rows[k])[l];
  }
#undef PLD_ROW
};

constexpr Kernels kOne{&K<1>::run, &K<1>::points}, kWide{&K<kLanes>::run, &K<kLanes>::points};
