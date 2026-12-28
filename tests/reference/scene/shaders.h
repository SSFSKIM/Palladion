// The shaders that a package holds, as code that runs here, with the values that they are called with at an instant.
#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "package.h"
#include "palladion/reference/picture.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "written.h"

namespace palladion::reference::scene {
using schema::PropertyId;

inline eval::PackageResources resources_of(const ir::Container& package) {
  return {.bytes = [&package](std::uint32_t r) { return package.resource(r); }, .count = std::uint32_t(package.resources.size())};
}

/// The package's shaders, with the values that `nodes` gives them at an instant.
struct Shaders {
  struct Kept {
    std::map<std::pair<std::uint32_t, std::string>, std::shared_ptr<const Code>> codes;  // by source and type
    std::map<std::uint32_t, std::shared_ptr<const eval::RowTable>> grids;                // by node
    struct Made {
      std::string by;  // the values that it was made with
      std::vector<std::shared_ptr<const void>> of;  // what those name by their place in memory
      std::shared_ptr<const Numbers> texture;
    };
    std::map<std::uint32_t, Made> made;  // by node, as at the last instant read
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::shared_ptr<const Numbers>, std::shared_ptr<const std::vector<double>>>> made_numbers;  // of a field's column: its texture as numbers
    std::map<ir::Hash, std::shared_ptr<const Numbers>> numbers;
    /// What the readings of fields between their samples go by: by node, column, moment, component, and after how many places they begin again.
    struct Between {
      std::mutex making;
      std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, unsigned, int>, Grid::Made> of;
    };
    std::shared_ptr<Between> between = std::make_shared<Between>();
  };
  const schema::ScenePackage& package;
  const std::vector<eval::EvaluatedNode>& nodes;  // as they stand while the shutter is open: what textures and grids hold
  const std::vector<eval::EvaluatedNode>& instant;  // and at the instant itself: the numbers of what light meets (follows)
  const ir::Container& container;
  Kept& kept;
  std::map<ir::Hash, std::shared_ptr<const Image>>& images;
  Reading::Shaders& told;
  int threads;
  std::map<std::uint32_t, std::array<double, 4>> of_row = {};  // what a ShaderValue gives the copy that is asked about, by node, in place of the instant's

  const schema::Shader& shader(std::uint32_t node) const { return *package.composition()->nodes()->Get(node)->kind_as_Shader(); }
  auto held(const schema::ResourceRef& r) const { return container.resource(r.index()); }
  const schema::BakedShader& built(const schema::Shader& shader) const {
    const schema::Baked* baked = package.baked();
    if (!baked || !baked->shaders() || !baked->shader_build()) throw Refused("a shader that the package does not hold built");
    for (const schema::BakedShader* b : *baked->shaders())
      if (b->source()->index() == shader.source()->index() && b->type_name()->str() == shader.type_name()->str()) return *b;
    throw std::runtime_error(shader.type_name()->str() + ": a shader that was not built");
  }

  /// Whether a shader's own numbers are those of the instant at which a point is shaded: a surface's or a volume's; a drawing's paint, a texture and
  /// an effect keep the frame's.
  static bool follows(schema::ShaderPoint p) {
    return p == schema::ShaderPoint::SurfaceMaterial || p == schema::ShaderPoint::PaintedSurface || p == schema::ShaderPoint::Matter || p == schema::ShaderPoint::AlongRay;
  }

  /// What the ShaderValue `i` gives a shader of the kind `p` as it is asked about now.
  const double* given(std::uint32_t i, schema::ShaderPoint p) const {
    const auto own = of_row.find(i);
    return own != of_row.end() ? own->second.data() : &(follows(p) ? instant : nodes)[i][PropertyId::ShaderElement][0];
  }

  /// What `node` says of a surface.
  std::shared_ptr<const Written> written(std::uint32_t node, const Code::Values* rest_of = nullptr) {
    const schema::ShaderPoint point = shader(node).point();
    if (point != schema::ShaderPoint::PaintedSurface && point != schema::ShaderPoint::SurfaceMaterial) throw Refused("a surface whose shader is no material");
    return code(node).with(values(node, rest_of));
  }
  /// What `node`, a Matter, says a body is made of. `matter` lacks the time and the seed.
  std::shared_ptr<const Written> made_of(std::uint32_t node, Matter matter, const Code::Values* rest_of = nullptr) {
    const schema::Shader& s = shader(node);
    if (s.point() != schema::ShaderPoint::Matter) throw Refused("a body whose inside is a shader of another kind");
    if (built(s).reads() & eval::kGivesWay) throw Refused("a body that is seen into, by a shader that says how far light goes in it");
    const auto& all = *package.composition()->nodes();
    for (std::uint32_t i = node + 1; i < all.size(); ++i)
      if (const schema::ShaderValue* v = all.Get(i)->kind_as_ShaderValue(); v && all.Get(i)->parent() == std::int64_t(node) && v->field()->str() == "at.seconds") matter.seconds = given(i, s.point())[0];
    matter.seed = seed(s);
    return code(node).with(values(node, rest_of), matter);
  }

  bool gives_way(std::uint32_t node) { return built(shader(node)).reads() & eval::kGivesWay; }
  bool asks_depth(std::uint32_t node) { return built(shader(node)).reads() & eval::kReadsDepth; }

  /// One number for a shader: by the page, of its type's name, each word's length before it. For the 52nd's packages of its source's hash as well.
  std::uint32_t seed(const schema::Shader& s) const {
    std::vector<std::uint8_t> bytes;
    const auto put = [&](const auto& what) { bytes.insert(bytes.end(), what.begin(), what.end()); };
    const auto word = [&](const std::string& what) {
      for (std::size_t k = 0; k < 8; ++k) bytes.push_back(std::uint8_t(std::uint64_t(what.size()) >> 8 * k));
      put(what);
    };
    if (package.schema_version() > 80) word("palladion.scene.shader-seed.v2");
    else word("palladion.scene.shader-seed.v1"), put(ir::blake3(held(*s.source())).bytes);
    word(s.type_name()->str());
    const ir::Hash hash = ir::blake3(bytes);
    std::uint32_t seed = 0;
    for (std::size_t k = 0; k < 4; ++k) seed |= std::uint32_t(hash.bytes[k]) << 8 * k;
    return seed;
  }

  const Code& code(std::uint32_t node) {
    const schema::Shader& s = shader(node);
    const schema::BakedShader& b = built(s);
    const std::string type = s.type_name()->str();
    const auto& files = *flatbuffers::GetRoot<schema::ShaderSource>(held(*s.source()).data())->files();
    const auto module = held(*package.baked()->shader_build()->module_());
    told.types.insert(type), told.module = ir::blake3(module).hex();
    for (const schema::ShaderFile* f : files)
      for (const char* function : {"resolved", "random", "random3", "noise", "encoded", "linear", "tangentNormal", "tones", "held", "power", "between"})
        if (std::regex_search(f->text()->str(), std::regex("\\b" + std::string(function) + "\\s*\\("))) told.shared.insert(function);
    std::shared_ptr<const Code>& code = kept.codes[{s.source()->index(), type}];
    if (code) return *code;
    using Type = Code::Field::Type;
    std::vector<Code::Field> fields;
    if (b.fields())
      for (const schema::ShaderField* f : *b.fields()) {
        if (f->name()->str().find('.') != std::string::npos) continue;  // of a Matter: what it looks at beside its Params
        unsigned axes = 0;
        const Type is = [&] {
          switch (f->type()) {
            case schema::ShaderFieldType::Float: return Type::Float;
            case schema::ShaderFieldType::Int: return Type::Int;
            case schema::ShaderFieldType::Uint: return Type::Uint;
            case schema::ShaderFieldType::Bool: return Type::Bool;
            case schema::ShaderFieldType::Texture: return Type::Texture;
            case schema::ShaderFieldType::TextureUint: return Type::Whole;
            case schema::ShaderFieldType::Sampler: return Type::Sampler;
            case schema::ShaderFieldType::Field1: axes = 1; return Type::Grid;
            case schema::ShaderFieldType::Field2: axes = 2; return Type::Grid;
            case schema::ShaderFieldType::Field3: axes = 3; return Type::Grid;
          }
          throw Refused("a shader with a field of a kind this renderer does not know");
        }();
        fields.push_back({is, f->name()->str(), f->size(), f->elements(), axes});
      }
    using Kind = Code::Kind;
    Kind kind = Kind::Material;
    Code::Texel texel;
    if (s.point() == schema::ShaderPoint::PaintedSurface) kind = Kind::Painted;
    if (s.point() == schema::ShaderPoint::Matter) kind = Kind::Matter;
    if (s.point() == schema::ShaderPoint::FrameEffect) kind = Kind::Frame;
    if (s.point() == schema::ShaderPoint::FrameFilter) kind = b.passes() ? Kind::FramePasses : Kind::FrameFilter;
    if (s.point() == schema::ShaderPoint::Paint) kind = Kind::Paint;
    if (s.point() == schema::ShaderPoint::DataTexel) {
      kind = b.passes() ? Kind::Passes : Kind::Texel;
      texel = texel_of(s.format());
    }
    std::vector<Code::File> texts;
    for (const schema::ShaderFile* f : files) texts.push_back({f->path()->str(), f->text()->str()});
    code = std::make_shared<const Code>(flatbuffers::GetRoot<schema::ShaderSource>(module.data())->files()->Get(0)->text()->str(), texts, type, fields, kind, texel);
    return *code;
  }

  static Code::Texel texel_of(schema::TexelFormat format) {
    switch (format) {
      case schema::TexelFormat::Half: return {1, false, true};
      case schema::TexelFormat::Half2: return {2, false, true};
      case schema::TexelFormat::Half4: return {4, false, true};
      case schema::TexelFormat::Float: return {1, false, false};
      case schema::TexelFormat::Float2: return {2, false, false};
      case schema::TexelFormat::Float4: return {4, false, false};
      case schema::TexelFormat::Uint: return {1, true, false};
      case schema::TexelFormat::Uint2: return {2, true, false};
      case schema::TexelFormat::Uint4: return {4, true, false};
    }
    throw Refused("a texture of a format this renderer does not know");
  }

  /// The texture that `node`, a DataTexel, makes at this instant.
  std::shared_ptr<const Numbers> made(std::uint32_t node) {
    const schema::Shader& s = shader(node);
    Code::Values v = values(node);
    std::string by(reinterpret_cast<const char*>(v.numbers.data()), v.numbers.size() * sizeof(double));
    std::vector<std::shared_ptr<const void>> of;
    const auto names = [&](std::shared_ptr<const void> p) { by += std::to_string(reinterpret_cast<std::uintptr_t>(p.get())) + ",", of.push_back(std::move(p)); };
    for (const Code::Texture& t : v.textures) t.numbers ? names(t.numbers) : names(t.image);
    const bool grids = !v.grids.empty();  // a grid's moment is not looked into
    Kept::Made& at = kept.made[node];
    if (at.texture && !grids && at.by == by) return at.texture;
    at = {std::move(by), std::move(of), code(node).make(std::move(v), seed(s), s.width(), s.height(), threads)};
    return at.texture;
  }

  /// What a shader makes of a column of `node`, a SampledField, at this instant: its numbers row after row, each held to what the column says
  /// that it lies between.
  std::shared_ptr<const std::vector<double>> made_numbers(std::uint32_t node, std::uint32_t column) {
    const schema::SampledField& field = *package.composition()->nodes()->Get(node)->kind_as_SampledField();
    const schema::Column& c = *field.columns()->Get(column);
    const std::shared_ptr<const Numbers> texture = made(c.maker());
    auto& [of, numbers] = kept.made_numbers[{node, column}];
    if (of == texture) return numbers;
    const std::size_t width = c.width(), places = std::size_t(texture->width) * texture->height;
    std::size_t grid = 1;
    for (const schema::FieldAxis* a : *field.axes()) grid *= a->count();
    if (places != grid || texture->channels < width || texture->whole) throw std::runtime_error("numbers on a grid that a shader makes in another form than the grid's");
    auto out = std::make_shared<std::vector<double>>();
    for (std::size_t k = 0; k < places; ++k)
      for (std::size_t j = 0; j < width; ++j)
        out->push_back(std::clamp(double(std::bit_cast<float>(texture->words[k * texture->channels + j])), c.least()->Get(std::uint32_t(j)), c.greatest()->Get(std::uint32_t(j))));
    of = texture, numbers = std::move(out);
    return numbers;
  }

  /// A column of `node`, a SampledField, at the moment that its SampleTime says.
  std::shared_ptr<const Grid> grid(std::uint32_t node, std::uint32_t column, bool encoded) {
    const schema::SampledField& field = *package.composition()->nodes()->Get(node)->kind_as_SampledField();
    const schema::Column& c = *field.columns()->Get(column);
    auto out = std::make_shared<Grid>();
    for (const schema::FieldAxis* a : *field.axes())
      out->axes.push_back({std::int64_t(a->count()), a->past() == schema::Spread::Pad ? Grid::Axis::Past::Pad : a->past() == schema::Spread::Repeat ? Grid::Axis::Past::Repeat : Grid::Axis::Past::Reflect, a->first(), a->step()});
    out->width = c.width();
    switch (c.kind()) {
      case schema::ColumnKind::Number: break;
      case schema::ColumnKind::Whole: out->nearest = true; break;
      case schema::ColumnKind::Color: out->encoded = !encoded; break;
      case schema::ColumnKind::Light: out->weighed = c.width() == 4; break;
      default: throw Refused("numbers on a grid of a kind this renderer does not know");
    }
    if (c.source() == schema::ColumnSource::Made) {
      out->now = [numbers = made_numbers(node, column)](std::size_t i) { return (*numbers)[i]; };
      return out;
    }
    const auto way = [&](std::uint32_t which) {
      switch (field.columns()->Get(which)->between()) {
        case schema::SamplesBetween::Straight: return Grid::Way::Straight;
        case schema::SamplesBetween::Curve: return Grid::Way::Curve;
        case schema::SamplesBetween::Nearest: return Grid::Way::Nearest;
      }
      throw Refused("samples that are another thing between them than this renderer knows");
    };
    out->way = way(column);
    std::shared_ptr<const eval::RowTable>& table = kept.grids[node];
    if (!table) table = std::make_shared<const eval::RowTable>(field, resources_of(container));
    const auto of = [&](std::uint32_t which, std::uint32_t k) -> Grid::Of { return [table, v = table->sample(which, k)](std::size_t i) { return v[i]; }; };
    const bool sampled = table->sampled(column);
    const eval::RowTable::Moment moment = sampled ? table->after(nodes[node][PropertyId::SampleTime][0]) : eval::RowTable::Moment{};
    out->now = of(column, moment.k);
    if (moment.share > 0 && !out->nearest) {
      out->next = of(column, moment.k + 1), out->share = moment.share, out->seconds = table->seconds(), out->between = Grid::Between::Mixed;
      const std::uint32_t change = field.flow() != UINT32_MAX ? field.flow() : c.rate();
      if (change != UINT32_MAX) out->from = of(change, moment.k), out->to = of(change, moment.k + 1), out->between = field.flow() != UINT32_MAX ? Grid::Between::Followed : Grid::Between::Cubic, out->change_way = way(change);
    }
    const std::uint32_t change = field.flow() != UINT32_MAX ? field.flow() : c.rate(), k = moment.k;
    out->kept = [between = kept.between, node, column, change, k](unsigned which, unsigned component, int around, const std::function<Grid::Made()>& make) {
      const std::lock_guard one(between->making);
      if (between->of.size() >= 64) between->of.clear();  // of moments long gone; who reads one holds it
      Grid::Made& made = between->of[{node, which < 2 ? column : change, k + which % 2, component, around}];
      if (!made) made = make();
      return made;
    };
    return out;
  }

  /// With `rest_of`, values that this gave of `node` before, its numbers alone are read again.
  Code::Values values(std::uint32_t node, const Code::Values* rest_of = nullptr) {
    const auto& all = *package.composition()->nodes();
    const schema::Shader& s = shader(node);
    const schema::BakedShader& b = built(s);
    const std::string type = s.type_name()->str();
    const bool encoded = s.point() == schema::ShaderPoint::Paint;  // its colours arrive as they are stated, and not as light
    Code::Values values;
    if (rest_of) values = *rest_of, values.numbers.clear();
    if (!b.fields()) return values;
    for (const schema::ShaderField* f : *b.fields()) {
      const std::string name = f->name()->str();
      if (name.find('.') != std::string::npos) continue;
      const bool on_grid = f->type() == schema::ShaderFieldType::Field1 || f->type() == schema::ShaderFieldType::Field2 || f->type() == schema::ShaderFieldType::Field3;
      const bool numbers = !(on_grid || f->type() == schema::ShaderFieldType::Texture || f->type() == schema::ShaderFieldType::TextureUint || f->type() == schema::ShaderFieldType::Sampler);
      if (rest_of && !numbers) continue;
      if (on_grid || f->type() == schema::ShaderFieldType::Texture || f->type() == schema::ShaderFieldType::TextureUint) {
        const schema::ShaderTexture* texture = nullptr;
        if (s.textures())
          for (const schema::ShaderTexture* t : *s.textures())
            if (t->field()->str() == name) texture = t;
        if (!texture) throw std::runtime_error(type + "." + name + ": no texture");
        if (on_grid) values.grids.push_back(grid(texture->node(), texture->column(), encoded));
        else if (texture->image()) values.textures.push_back(image(*texture->image(), f->color() && !encoded));
        else if (all.Get(texture->node())->kind_as_Shader()) values.textures.push_back({.image = {}, .numbers = made(texture->node())});
        else throw Refused("a shader that reads a clip's frame");
      } else if (f->type() == schema::ShaderFieldType::Sampler) {
        const schema::ShaderSampler* sampler = nullptr;
        if (s.samplers())
          for (const schema::ShaderSampler* t : *s.samplers())
            if (t->field()->str() == name) sampler = t;
        if (!sampler) throw std::runtime_error(type + "." + name + ": no sampler");
        const auto wrap = [](schema::TextureWrap w) { return w == schema::TextureWrap::Clamp ? Code::Sampler::Wrap::Clamp : w == schema::TextureWrap::Repeat ? Code::Sampler::Wrap::Repeat : Code::Sampler::Wrap::Mirror; };
        values.samplers.push_back({sampler->smooth(), wrap(sampler->wrap_u()), wrap(sampler->wrap_v())});
      } else {
        const std::size_t first = values.numbers.size();
        values.numbers.resize(first + std::size_t(f->size()) * f->elements());
        std::size_t met = 0;
        for (std::uint32_t i = node + 1; i < all.size(); ++i) {
          const schema::ShaderValue* v = all.Get(i)->kind_as_ShaderValue();
          if (!v || all.Get(i)->parent() != std::int64_t(node) || v->field()->str() != name) continue;
          const bool clear = f->color() && f->size() == 3 && v->size() == 4;  // a colour of the scene's, whose alpha the field has no place for
          if ((v->size() != f->size() && !clear) || v->element() >= f->elements()) throw std::runtime_error(type + "." + name + ": a value of another size than its field");
          ++met;
          for (std::size_t k = 0; k < f->size(); ++k) {
            double x = given(i, s.point())[k];
            if (f->color() && !encoded && k < 3) x = decode(x);
            if (f->range()) x = std::clamp(x, f->range()->x(), f->range()->y());
            values.numbers[first + v->element() * f->size() + k] = x;
          }
        }
        if (met != f->elements()) throw std::runtime_error(type + "." + name + ": not all of it is given");
      }
    }
    return values;
  }

  Code::Texture image(const schema::ResourceRef& ref, bool color) {
    const auto bytes = held(ref);
    const ir::Hash hash = ir::blake3(bytes);
    const schema::ImageData& data = *flatbuffers::GetRoot<schema::ImageData>(bytes.data());
    if (data.pixels()) {
      std::shared_ptr<const Image>& image = images[hash];
      if (!image) image = std::make_shared<const Image>(Image{data.width(), data.height(), {data.pixels()->begin(), data.pixels()->end()}});
      return {image, color};
    }
    std::shared_ptr<const Numbers>& numbers = kept.numbers[hash];
    if (!numbers) {  // each of 65535, or 16-bit floats
      Numbers n{.width = data.width(), .height = data.height(), .channels = data.channels(), .words = {}};
      const auto put = [&](double v) { n.words.push_back(std::bit_cast<std::uint32_t>(float(v))); };
      if (data.numbers())
        for (const std::uint16_t v : *data.numbers()) put(v / 65535.0);
      else if (data.halves())
        for (const std::uint16_t v : *data.halves()) put(eval::half_value(v));
      if (n.words.size() != std::size_t(n.width) * n.height * n.channels) throw std::runtime_error("a picture of numbers that lacks some");
      numbers = std::make_shared<const Numbers>(std::move(n));
    }
    return {.image = {}, .numbers = numbers};
  }
};

}  // namespace palladion::reference::scene
