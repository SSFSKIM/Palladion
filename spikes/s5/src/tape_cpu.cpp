#include "tape_cpu.hpp"
#include <cmath>
#include <cstring>
namespace s5 {
void run_tape_f32(const Tape& tp, bool surface, float t, const std::vector<Sample>& s, std::vector<float>& out) {
  out.assign(4 + 12 * s.size(), 0.f);
  std::vector<float> rv(tp.n_regs + 1), ra(tp.n_regs + 1), rb(tp.n_regs + 1);
  for (size_t i = 0; i < s.size(); ++i) {
    float P[3] = {0, 0, 0}, Pu[3] = {0, 0, 0}, Pv[3] = {0, 0, 0};
    for (int pc = 1; pc <= tp.n_instr; ++pc) {
      const uint32_t* I = &tp.words[4 * pc];
      uint32_t op = I[0] & 255, d = I[0] >> 8, a = I[1], b = I[2], c = I[3];
      if (op == TAPE_OUT) { P[d] = rv[a]; Pu[d] = ra[a]; Pv[d] = rb[a]; continue; }
      float av = 0, aa = 0, ab = 0, bv = 0, ba = 0, bb = 0;
      if (op != 0) { av = rv[a]; aa = ra[a]; ab = rb[a]; }
      if (op >= 4 && op != 8 && !(op >= 9 && op <= 16)) { bv = rv[b]; ba = ra[b]; bb = rb[b]; }
      float ov = 0, oa = 0, ob = 0;
      switch ((Op)op) {
        case Op::Const: std::memcpy(&ov, &a, 4); break;
        case Op::U: ov = s[i].u; oa = 1; break;
        case Op::V: ov = s[i].v; ob = 1; break;
        case Op::T: ov = t; break;
        case Op::Add: ov = av + bv; oa = aa + ba; ob = ab + bb; break;
        case Op::Sub: ov = av - bv; oa = aa - ba; ob = ab - bb; break;
        case Op::Mul: ov = av * bv; oa = aa * bv + av * ba; ob = ab * bv + av * bb; break;
        case Op::Div: { float q = av / bv; ov = q; oa = (aa - q * ba) / bv; ob = (ab - q * bb) / bv; } break;
        case Op::Neg: ov = -av; oa = -aa; ob = -ab; break;
        case Op::Sin: { float cc = std::cos(av); ov = std::sin(av); oa = cc * aa; ob = cc * ab; } break;
        case Op::Cos: { float sn = std::sin(av); ov = std::cos(av); oa = -sn * aa; ob = -sn * ab; } break;
        case Op::Tan: { float tt = std::tan(av), k = 1 + tt * tt; ov = tt; oa = k * aa; ob = k * ab; } break;
        case Op::Exp: { float e = std::exp(av); ov = e; oa = e * aa; ob = e * ab; } break;
        case Op::Log: ov = std::log(av); oa = aa / av; ob = ab / av; break;
        case Op::Sqrt: { float q = std::sqrt(av); ov = q; oa = aa / (2 * q); ob = ab / (2 * q); } break;
        case Op::Abs: { bool n = av < 0; ov = n ? -av : av; oa = n ? -aa : aa; ob = n ? -ab : ab; } break;
        case Op::Floor: ov = std::floor(av); break;
        case Op::Min: { bool cc = av < bv; ov = cc ? av : bv; oa = cc ? aa : ba; ob = cc ? ab : bb; } break;
        case Op::Max: { bool cc = bv < av; ov = cc ? av : bv; oa = cc ? aa : ba; ob = cc ? ab : bb; } break;
        case Op::Lt: ov = av < bv ? 1.f : 0.f; break;
        case Op::Eq: ov = av == bv ? 1.f : 0.f; break;
        case Op::Select: { bool cc = av != 0; ov = cc ? bv : rv[c]; oa = cc ? ba : ra[c]; ob = cc ? bb : rb[c]; } break;
        default: break;
      }
      rv[d] = ov; ra[d] = oa; rb[d] = ob;
    }
    float n[3];
    if (surface) { n[0] = Pu[1] * Pv[2] - Pu[2] * Pv[1]; n[1] = Pu[2] * Pv[0] - Pu[0] * Pv[2]; n[2] = Pu[0] * Pv[1] - Pu[1] * Pv[0]; }
    else { n[0] = Pu[0]; n[1] = Pu[1]; n[2] = Pu[2]; }
    float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    float* o = &out[4 + 12 * i];
    for (int k = 0; k < 3; ++k) { o[k] = P[k]; o[3 + k] = Pu[k]; o[6 + k] = Pv[k]; o[9 + k] = n[k] / l; }
  }
}
}
