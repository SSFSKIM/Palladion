#include "records.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "id_step.h"
#include "palladion/eval/shaders.h"
#include "palladion/render/package/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/scene/cutting.h"

namespace palladion::render::materials {
namespace {
// From a way in the scene to one in the surface's own space: the inverse of `model`'s first three columns, or 0 for one that
// is flat.
void put_own(const float* model, float (&own)[3][4]) {
  double m[3][3];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) m[r][c] = model[4 * c + r];
  const auto minor = [&](int r, int c) {
    const int a = (r + 1) % 3, b = (r + 2) % 3, x = (c + 1) % 3, y = (c + 2) % 3;
    return m[a][x] * m[b][y] - m[a][y] * m[b][x];
  };
  const double det = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
  if (!(std::abs(det) > 0) || !std::isfinite(1 / det)) return;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) own[r][c] = float(minor(c, r) / det);
}

}  // namespace

const FrameData& data_of(const void* frame) {
  const auto* d = regions::FrameContext::from(frame).producers.materials.get();
  if (!d) throw std::invalid_argument("the frame context holds nothing of its surfaces' shaders (materials::FrameData)");
  return *d;
}
const S::BakedShader& row_of(const FrameData& d, U code) { return *d.shaders().package().shaders()[d.codes()[code]].row; }

// What a point takes, as cpp/render/package's cost has it; finding it and storing what comes of it is some hundreds of operations.
constexpr Bytes kDepthOperations = 20'000;  // provisional: of one that asks how deep it lies, the way through a skin's tree
Bytes point_operations(const FrameData& d, U code) {
  const S::BakedShader& row = row_of(d, code);
  return row.operations() + kPointOperations + (d.deep() && (row.reads() & eval::kReadsDepth) ? kDepthOperations : 0);
}
Bytes point_ps(const FrameData& d, U code, gpu::DeviceClass cls) {
  const S::BakedShader& row = row_of(d, code);
  const long double fs = (long double)point_operations(d, code) * package::operation_price(cls).value() + (long double)row.texture_reads() * package::read_price().value();
  return Bytes(std::min<long double>(fs / 1000 + 1, 1e18L));
}
std::string too_dear(const FrameData& d, U code) {
  return "the shader \"" + d.shaders().package().shaders()[d.codes()[code]].name + "\" may take " + std::to_string(row_of(d, code).operations()) + " operations and " +
         std::to_string(row_of(d, code).texture_reads()) + " texel reads at one point, more than this machine's GPU is given time for; lower the limits of its loops";
}

void put_looks(const FrameData& d, U k, const LooksAt& at, std::byte* to) {
  const auto put = [&](Bytes place, const auto& v) { std::memcpy(to + place, &v, sizeof v); };
  const auto word = [&](Bytes place, U value) { put(place, value); };
  const auto& f = d.view();
  const auto& origin = f.source->scene3->origin;
  const auto where = at.casts ? view3d::shares_where(*f.source->scene3) : std::array<U, 2>{};
  for (U i = 0; i < d.looks().size(); ++i) {
    const auto& look = d.looks()[i];
    const auto& call = d.calls()[look.call];
    word(at.draws + look.draw * sizeof(U), 1 + i);
    word(at.codes + i * sizeof(U), call.code);
    U named = ~0u;  // a lamp that gives no light in this frame has no place
    const auto& lamps = f.source->scene3->lamps;
    for (std::size_t n = 0; n < call.of->of->lamps.size(); ++n)
      for (U l = 0; l < std::min<U>(U(lamps.size()), f.view3d.lights); ++l)
        if (lamps[l].named == call.of->of->lamps[n]) named = (named & ~(255u << 8 * n)) | l << 8 * n;
    if (at.lamps) word(at.lamps + i * sizeof(U), named);
    view3d::abi::ImageHead head{};
    const scene::Draw3& draw = f.source->scene3->draw(look.draw);
    if (at.tiles) {
    } else if (draw.kind == scene::Draw3::Kind::Mesh) {
      const auto mesh = f.mesh(look.draw);
      head.uv[0] = mesh.skin.uv, head.uv[1] = mesh.skin.uv2, head.tangent = mesh.skin.tangent, head.color = mesh.skin.color, head.value = mesh.skin.value;
      head.skin = f.residents()->address(mesh.place);
    } else if (draw.kind == scene::Draw3::Kind::Shape) {
      const auto place = f.residence->faces.at(draw.shape->mesh);
      const shapes::Faces faces = shapes::faces_of(f.residents()->layout(place));
      head.uv[0] = faces.uv, head.color = faces.color, head.skin = f.residents()->address(place);
      // Where the pattern on it lies at each corner is in the mesh's block, or it is where the corners are at rest.
      if (faces.own) head.place[0] = faces.own;
      if (const auto* posed = f.view3d.list->surface(look.draw)) {
        head.value = posed->posed.values_at();
        if (posed->posed.rested && !faces.own) head.place[0] = posed->posed.rest_at(), head.place[1] = 3;
      }
    } else {
      head.across = draw.kernel.u_samples, head.down = draw.kernel.v_samples;
      const auto streams = exprnodes::layout_of(draw.kernel);
      head.uv[0] = streams.patches ? streams.shares_words() : streams.side_corners(), head.uv[1] = streams.patches ? view3d::abi::kInPatches : streams.folds;
      if (const U rest = exprnodes::rest_words(draw, streams)) head.place[0] = rest, head.place[1] = 6;
    }
    if (draw.inside_of) head.bits = U((at.insides + i * sizeof(Inside) - (at.heads + i * sizeof head)) / sizeof(U));  // found_point.slang's
    put(at.heads + i * sizeof head, head);
    Look out;
    const scene::Draw3& body = draw.inside_of ? f.source->scene3->draw(*draw.inside_of) : draw;
    const scene::Pose& pose = scene::step_of(body.model, k);
    put_own(pose.turn.data(), out.own);
    if (draw.inside_of) {
      Inside in;
      std::memcpy(in.own, out.own, sizeof in.own);
      for (int r = 0; r < 3; ++r) {
        double from = 0;
        for (int a = 0; a < 3; ++a) from += double(out.own[r][a]) * (origin[std::size_t(a)] - pose.at[std::size_t(a)]);
        in.own[r][3] = float(from);
      }
      if (body.cut_light) std::ranges::copy(*body.cut_light, in.light);
      put(at.insides + i * sizeof in, in);
    }
    const bool given = draw.inside_of && body.cut_color;
    // What a Matter leaves unsaid is as its face has it without one, also where images or a value colour the skin.
    const bool matter = call.of->of->point == S::ShaderPoint::Matter;
    for (std::size_t c = 0; c < 3; ++c) out.own[c][3] = given ? (*body.cut_color)[c] : (matter ? draw : body).material.base_color[c];
    out.cut = draw.inside_of ? 1 | (given ? 2 : 0) | (body.cut_light ? 4 : 0) : 0;  // material_points.slang's
    out.values = U((at.values - at.looks) / sizeof(U)) + call.values, out.code = call.code, out.lamps = named;
    if (matter) {
      const auto part = [](float v) { return U(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535)); };
      out.lamps = part(draw.material.metalness) | part(draw.material.roughness) << 16;
    }
    // Shadows that the shader cannot observe cost no rays. Open, around and
    // unshaded are independent of lamp visibility. Any aggregate over shadowed
    // light needs all lamps; otherwise the named lamps alone are sufficient.
    constexpr U all = eval::kUsesTogether | eval::kUsesRest | eval::kUsesHighlight | eval::kUsesShine;
    if (at.casts && !(row_of(d, call.code).reads() & all)) {
      out.cut |= ~0u << 8;
      for (U n = 0; n < 4; ++n) {
        const U lamp = named >> (8 * n) & 255;
        if (lamp >= 8) continue;
        const U share = (where[lamp >> 2] >> (8 * (lamp & 3))) & 255;
        if (share) out.cut &= ~(256u << (share - 1));
      }
    }
    put(at.looks + i * sizeof out, out);
    if (const auto& skin = d.skins()[i]) {
      Deep deep;
      const scene::Draw3::InBody lies = body.in_body.value_or(scene::Draw3::InBody{});
      for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 4; ++c) deep.rest[r][c] = float(lies.place[4 * r + c]);
      std::ranges::copy(lies.size, deep.size);
      deep.skin = f.residents()->address(*skin);
      put(at.deeps + i * sizeof deep, deep);
    }
  }
  for (const auto& call : d.calls()) {
    std::byte* by = to + at.values + call.values * sizeof(U);
    const auto& words = call.of->words_at(k);
    std::memcpy(by, words.data(), words.size() * sizeof(U));
    by += words.size() * sizeof(U);
    std::size_t texture = 0, sampler = 0;
    if (const auto* fields = row_of(d, call.code).fields())
      for (const S::ShaderField* field : *fields) {
        if (field->type() <= S::ShaderFieldType::Bool) continue;
        if (eval::grid_axes(field->type())) {
          for (U k = 0; k < scene::kFieldTextures; ++k, by += sizeof(Bytes)) {
            const std::int64_t place = call.of->images[texture++];
            const Bytes handle = place < 0 ? 0 : d.shaders().residents()->handle(std::uint32_t(place));
            std::memcpy(by, &handle, sizeof handle);
          }
          continue;
        }
        Bytes handle = 0;  // of a texture that a shader makes: written on the GPU
        if (field->type() == S::ShaderFieldType::Sampler) handle = call.of->samplers[sampler++];
        else if (const std::int64_t place = call.of->images[texture++]; place >= 0) handle = d.shaders().residents()->handle(std::uint32_t(place));
        std::memcpy(by, &handle, sizeof handle);
        by += sizeof handle;
      }
  }
}

View view_of(const FrameData& d, const view3d::SurfaceCamera& camera) {
  const auto& f = d.view();
  View v{};
  std::ranges::copy(camera.origin, v.origin), std::ranges::copy(camera.ahead, v.ahead), std::ranges::copy(camera.across, v.across), std::ranges::copy(camera.down, v.down);
  v.perspective = camera.perspective, v.high = float(f.height);
  v.exposure = float(1.0 / (1.2 * std::exp2(double(f.source->view->exposure_ev100))));
  const auto& origin = f.source->scene3->origin;
  for (std::size_t a = 0; a < 3; ++a) v.scene[a] = float(origin[a]);
  return v;
}

}  // namespace palladion::render::materials
