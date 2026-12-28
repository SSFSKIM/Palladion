#include "palladion/eval/tables.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>
#include <type_traits>

#include "palladion/eval/copies.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/lines.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scales.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/time.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

constexpr int kMostDeep = 64;  // formulas of columns one behind the other: each is worked out inside the one that reads it
constexpr std::uint32_t kMostPlaces = 1u << 30;
constexpr std::uint32_t kExactWhole = 1u << 24;  // every integer up to this magnitude is exact in a float
constexpr std::uint32_t kMostRows = kExactWhole;

template <class T>
const T* verified(const S::ResourceRef* ref, const PackageResources& resources) {
  if (!ref || ref->index() >= resources.count) return nullptr;
  const auto bytes = resources.bytes(ref->index());
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  return verifier.VerifyBuffer<T>(nullptr) ? flatbuffers::GetRoot<T>(bytes.data()) : nullptr;
}

template <class V>
std::uint32_t size_of(const V* v) { return v ? v->size() : 0; }

bool fits(S::ColumnKind kind, std::uint32_t width) {
  switch (kind) {
    case S::ColumnKind::Number:
    case S::ColumnKind::Whole: return width >= 1 && width <= 4;
    case S::ColumnKind::Place: return width == 2 || width == 3;
    case S::ColumnKind::Turn: return width == 4;
    case S::ColumnKind::Color:
    case S::ColumnKind::Light: return width == 3 || width == 4;
  }
  return false;
}

std::string named(const S::Composition& comp, std::uint32_t node) {
  const auto* nodes = comp.nodes();
  if (node >= size_of(nodes)) return "node " + std::to_string(node) + ", which the composition does not have,";
  const S::Node& n = *nodes->Get(node);
  const std::string type = n.type_name() ? n.type_name()->str() : S::EnumNameNodeKind(n.kind_type());
  return type + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(node) + ")";
}
using Columns = flatbuffers::Vector<flatbuffers::Offset<S::Column>>;
using Samples = flatbuffers::Vector<flatbuffers::Offset<S::TableSamples>>;
std::string column_name(const Columns& columns, std::uint32_t c) {
  const auto* name = columns.Get(c)->name();
  return "column " + (name && name->size() ? "\"" + name->str() + "\"" : std::to_string(c));
}

void refuse(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Composition& comp, std::uint32_t node, const std::string& what) {
  ir::Diagnostic& x = d.add(code, what);
  if (node >= size_of(comp.nodes())) return;
  x.node_id = comp.nodes()->Get(node)->id();
  if (const auto* p = comp.nodes()->Get(node)->provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
}

/// The bytes of a hash, part after part.
class Preimage {
 public:
  explicit Preimage(std::string_view domain) { u32(std::uint32_t(domain.size())).raw(domain.data(), domain.size()); }
  Preimage& u32(std::uint32_t v) { return raw(&v, 4); }
  Preimage& f64(double v) { return raw(&v, 8); }
  Preimage& hash(const ir::Hash& h) { return raw(h.bytes.data(), h.bytes.size()); }
  Preimage& raw(const void* p, std::size_t n) {
    const auto* b = static_cast<const std::uint8_t*>(p);
    bytes_.insert(bytes_.end(), b, b + n);
    return *this;
  }
  ir::Hash done() const { return ir::blake3(bytes_); }

 private:
  std::vector<std::uint8_t> bytes_;
};

ir::Hash hash_of(std::span<const std::uint32_t> v) { return ir::blake3({reinterpret_cast<const std::uint8_t*>(v.data()), v.size_bytes()}); }

using Turn4 = std::array<double, 4>;
/// (w, 0) q / 2: the change of the quaternion q per second that turns at w about the outer axes.
Turn4 turning(const double* w, const Turn4& q) {
  return {0.5 * (w[0] * q[3] + w[1] * q[2] - w[2] * q[1]), 0.5 * (w[1] * q[3] + w[2] * q[0] - w[0] * q[2]),
          0.5 * (w[2] * q[3] + w[0] * q[1] - w[1] * q[0]), -0.5 * (w[0] * q[0] + w[1] * q[1] + w[2] * q[2])};
}
double length(const Turn4& q) { return std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]); }

/// x to y, a share w of the way; with slopes, each times the seconds between the two, the cubic Hermite.
double between(double x, double y, double w) { return x + (y - x) * w; }
double between(double x, double y, double w, double from, double to) {
  return x + (y - x) * (w * w * (3 - 2 * w)) + w * (1 - w) * (from * (1 - w) - to * w);
}

/// What a table and a grid state of their columns and samples alike. The number of samples.
std::uint64_t check_columns(const Columns* columns, const Samples* samples, std::int64_t step, const std::function<void(const std::string&)>& wrong) {
  std::uint32_t sampled = 0;
  std::set<std::string_view> names;
  for (std::uint32_t c = 0; c < size_of(columns); ++c) {
    const S::Column& x = *columns->Get(c);
    const auto bad = [&](const std::string& what) { wrong("has " + column_name(*columns, c) + ", " + what); };
    const std::string_view name = x.name() ? x.name()->string_view() : std::string_view();
    if (name.empty()) bad("which has no name");
    else if (!names.insert(name).second) bad("whose name another column has too");
    if (x.kind() > S::ColumnKind::MAX || x.source() > S::ColumnSource::MAX) {
      bad("of an unknown kind or source");
      continue;
    }
    if (!fits(x.kind(), x.width()))
      bad(std::to_string(x.width()) + " wide, which a " + S::EnumNameColumnKind(x.kind()) + " is not");
    const bool constant = x.source() == S::ColumnSource::Constant, formula = x.source() == S::ColumnSource::Formula;
    const bool made = x.source() == S::ColumnSource::Made;
    if (made != (x.maker() != kNone)) bad(made ? "which is Made, and names no shader that makes it" : "which names a shader that makes it, and is not Made");
    if (!made && x.output()) bad("which names a shader output but is not Made");
    if (!made && (x.least() || x.greatest())) bad("which states what it lies between; only what a shader makes does");
    if (made && (size_of(x.least()) != x.width() || size_of(x.greatest()) != x.width())) {
      bad("which is Made, and states its least and its greatest in " + std::to_string(size_of(x.least())) + " and " + std::to_string(size_of(x.greatest())) + " numbers; each has " +
          std::to_string(x.width()) + ", one a component");
    } else if (made) {
      for (std::uint32_t k = 0; k < x.width(); ++k)
        if (const double low = x.least()->Get(k), high = x.greatest()->Get(k); !std::isfinite(float(low)) || !std::isfinite(float(high)) || !(low <= high))
          bad("whose component " + std::to_string(k) + " lies between " + std::to_string(low) + " and " + std::to_string(high) + "; both are finite, and the first is not above the second");
    }
    sampled += x.source() == S::ColumnSource::Sampled;
    if (constant != (x.data() != nullptr) || formula != (x.formula() != nullptr))
      bad("which is " + std::string(S::EnumNameColumnSource(x.source())) + " and has " +
          (x.data() ? "data" : constant ? "no data" : x.formula() ? "a formula" : "no formula"));
    if (formula && x.formula() && size_of(x.formula()->outputs()) != x.width())
      bad(std::to_string(x.width()) + " wide with a formula of " + std::to_string(size_of(x.formula()->outputs())) + " values");
    if (x.rate() == kNone) continue;
    const S::Column* r = x.rate() < columns->size() ? columns->Get(x.rate()) : nullptr;
    const bool moves = x.kind() == S::ColumnKind::Number || x.kind() == S::ColumnKind::Place || x.kind() == S::ColumnKind::Turn;
    if (x.source() != S::ColumnSource::Sampled || !moves)
      bad("which has a rate; only a sampled Number, Place or Turn has one");
    else if (!r || r->source() != S::ColumnSource::Sampled || r->kind() != S::ColumnKind::Number ||
             r->width() != (x.kind() == S::ColumnKind::Turn ? 3 : x.width()))
      bad("whose rate, " + (r ? column_name(*columns, x.rate()) : "column " + std::to_string(x.rate())) +
          ", is no sampled Number " + std::to_string(x.kind() == S::ColumnKind::Turn ? 3 : x.width()) + " wide");
  }
  std::uint64_t total = 0;
  for (std::uint32_t e = 0; e < size_of(samples); ++e) {
    const S::TableSamples& s = *samples->Get(e);
    total += s.count();
    if (s.count() == 0) wrong("has samples[" + std::to_string(e) + "], which holds none");
    if (size_of(s.values()) != sampled)
      wrong("has samples[" + std::to_string(e) + "] with values for " + std::to_string(size_of(s.values())) + " columns, and " +
            std::to_string(sampled) + " that are sampled");
  }
  if (total > std::numeric_limits<std::uint32_t>::max()) wrong("has more than 2^32 samples");
  if (sampled && total == 0) wrong("has a sampled column and no samples");
  if (total && step <= 0) wrong("has samples " + std::to_string(step) + " flicks apart");
  return total;
}

struct MadeTable {
  std::uint32_t maker = kNone, there = kNone;
  bool eye = false;
};

std::string field_name(const flatbuffers::String* name) { return name ? name->str() : ""; }

/// A table may mix ordinary columns with outputs in any order. The index is in the Row, not the table.
MadeTable check_outputs(const S::ScenePackage& pkg, const S::Table& t, const std::function<void(const std::string&)>& wrong) {
  using Type = S::ShaderFieldType;
  const auto& comp = *pkg.composition();
  MadeTable out;
  const S::BakedShader* row = nullptr;
  std::set<std::uint32_t> bound;
  for (std::uint32_t c = 0; c < size_of(t.columns()); ++c) {
    const S::Column& x = *t.columns()->Get(c);
    if (x.source() != S::ColumnSource::Made || x.maker() == kNone) continue;
    const auto bad = [&](const std::string& what) { wrong("has " + column_name(*t.columns(), c) + ", " + what); };
    if (out.maker == kNone) {
      const auto* s = x.maker() < comp.nodes()->size() ? comp.nodes()->Get(x.maker())->kind_as_Shader() : nullptr;
      if (!s || s->point() != S::ShaderPoint::DataRow) {
        bad("made by " + named(comp, x.maker()) + ", which is no DataRow");
        continue;
      }
      out.maker = x.maker();
      if (const auto index = baked_shader(pkg, out.maker); index >= 0) {
        row = pkg.baked()->shaders()->Get(std::uint32_t(index));
        if (!row->run() || t.rows() % row->run())
          wrong("has " + std::to_string(t.rows()) + " rows, not a whole number of runs of " + std::to_string(row->run()) + " by " + named(comp, out.maker));
        out.eye = row_reads_eye(*row);
      }
    }
    if (out.maker != x.maker()) bad("whose maker is not the table's one maker " + named(comp, out.maker));
    const std::string output = "output " + std::to_string(x.output());
    if (!bound.insert(x.output()).second) bad("which binds " + output + " a second time");
    const bool whole = x.kind() == S::ColumnKind::Whole;
    const bool there = field_name(x.name()) == "there";
    if (there) {
      out.there = c;
      if (!whole || x.width() != 1 || size_of(x.least()) != 1 || size_of(x.greatest()) != 1 ||
          x.least()->Get(0) != 0 || x.greatest()->Get(0) != 1)
        bad("which gives presence and must be a Whole 1 wide with bounds [0, 1]");
    }
    const auto* f = row && x.output() < size_of(row->outputs()) ? row->outputs()->Get(x.output()) : nullptr;
    if (whole && size_of(x.least()) == x.width() && size_of(x.greatest()) == x.width()) {
      const int low = f && f->type() == Type::Uint ? 0 : -int(kExactWhole);
      for (std::uint32_t k = 0; k < x.width(); ++k) {
        const double a = x.least()->Get(k), b = x.greatest()->Get(k);
        if (a < low || b > kExactWhole || std::trunc(a) != a || std::trunc(b) != b)
          bad("whose Whole bounds must be integers from " + std::to_string(low) + " to " + std::to_string(kExactWhole) + ", exact in a float");
      }
    }
    if (!row) continue;  // The wire package has no reflected type yet.
    if (!f) {
      bad("which names " + output + " but its maker has only " + std::to_string(size_of(row->outputs())));
      continue;
    }
    if (field_name(x.name()) != field_name(f->name())) bad("whose " + output + " is named \"" + field_name(f->name()) + "\"");
    if (x.width() != f->size() || f->elements() != 1) bad("whose " + output + " must be " + std::to_string(x.width()) + " numbers wide");
    if (whole ? !(f->type() == Type::Uint || (!there && f->type() == Type::Int)) : f->type() != Type::Float)
      bad("whose " + output + " is " + S::EnumNameShaderFieldType(f->type()) + "; expected " + (there ? "Uint" : whole ? "Int or Uint" : "Float"));
  }
  if (row)
    for (std::uint32_t k = 0; k < size_of(row->outputs()); ++k)
      if (!bound.contains(k)) wrong("has no column for output \"" + field_name(row->outputs()->Get(k)->name()) + "\" of " + named(comp, out.maker));
  return out;
}

void check_row_spaces(const S::Composition& comp, const S::Shader& shader, const std::function<void(const std::string&)>& wrong) {
  const auto& nodes = *comp.nodes();
  const auto single = [&](std::uint32_t i, const std::string& what) {
    while (i > 0) {
      const auto parent = nodes.Get(i)->parent();
      if (parent < 0 || std::uint32_t(parent) >= i) break;
      i = std::uint32_t(parent);
      if (nodes.Get(i)->kind_as_Copies()) {
        wrong(what + ", which has no single pose below " + named(comp, i));
        break;
      }
    }
  };
  if (const auto frame = shader.frame(); frame != kNone) {
    if (frame >= nodes.size()) wrong("names frame " + std::to_string(frame) + ", which the composition does not have");
    else single(frame, "uses the frame of " + named(comp, frame));
  }
  if (!shader.points()) return;
  for (const auto* p : *shader.points()) {
    const auto id = p->surface();
    const std::string what = "takes Points \"" + field_name(p->field()) + "\" from " + named(comp, id);
    const auto* s = id < nodes.size() ? nodes.Get(id)->kind_as_Surface() : nullptr;
    const auto* sampled = s ? s->source_as_SampledMesh() : nullptr;
    const auto* skin = s ? s->source_as_SkinnedMesh() : nullptr;
    if (!(sampled && sampled->mesh()) && !(skin && skin->mesh() && !skin->slot())) {
      wrong(what + ", which has no single sampled or skinned mesh with its own points");
      continue;
    }
    single(id, what);
  }
}

/// The only direct reader is Lines. Expressions (including indirect reads through
/// formulas and copies) have to go through Composition.column_reads, checked separately.
bool check_made_readers(const S::Composition& comp, const std::map<std::uint32_t, MadeTable>& made, ir::Diagnostics& d) {
  using Source = S::ColumnSource;
  const auto& nodes = *comp.nodes();
  bool ok = true;
  const auto wrong = [&](std::uint32_t i, const std::string& what) {
    refuse(d, ir::code("TABLE_INVALID"), comp, i, named(comp, i) + " " + what);
    ok = false;
  };
  std::vector<std::uint32_t> drawing(nodes.size(), kNone);
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const S::Node& n = *nodes.Get(i);
    const auto* l = n.kind_as_Lines();
    const auto* copies = n.kind_as_Copies();
    const auto* cloud = n.kind_as_Density() ? n.kind_as_Density()->cloud() : nullptr;
    const auto t = l ? l->table() : copies ? copies->table() : cloud ? cloud->table() : kNone;
    const auto found = made.find(t);
    if (found == made.end()) continue;
    const auto& columns = *nodes.Get(t)->kind_as_Table()->columns();
    const auto is = [&](std::uint32_t k, Source source) { return k < columns.size() && columns.Get(k)->source() == source; };
    const auto unsupported = [&](std::uint32_t k) {
      if (is(k, Source::Made))
        wrong(i, "reads " + column_name(columns, k) + " of " + named(comp, t) + (cloud ? " for a Cloud" : "") +
                 "; a made column can only give Lines its place, presence, width or color");
    };
    if (copies) {
      for (auto k : {copies->place(), copies->turn(), copies->size(), copies->shown(), copies->which()}) unsupported(k);
    } else if (cloud) {
      for (auto k : cloud_columns(*cloud)) unsupported(k);
    } else {
      drawing[i] = i;
      const auto& m = found->second;
      if (!is(l->place(), Source::Made))
        wrong(i, "must take its place from a made column of " + named(comp, t));
      if (m.there != kNone && l->shown() != m.there)
        wrong(i, "must use " + column_name(columns, m.there) + " of " + named(comp, t) + " as shown so that missing points part the line");
      if (m.there == kNone && l->shown() < columns.size() && !is(l->shown(), Source::Constant))
        wrong(i, "takes shown from " + column_name(columns, l->shown()) + "; without a made 'there', shown must be constant");
      if (l->line() < columns.size() && !is(l->line(), Source::Constant))
        wrong(i, "takes its line from " + column_name(columns, l->line()) + "; membership of made lines must be constant");
      for (auto k : {l->start(), l->end(), l->light(), l->along()}) unsupported(k);
      if (m.eye && l->casts_shadows()) wrong(i, "would cast a shadow from rows made for an Eye; a lamp has no such view");
    }
  }

  // A host box takes in descendants as well. Carry a witness only where the
  // drawing contributes to its parent's box, not through a clip or mask.
  for (std::uint32_t i = nodes.size(); i-- > 0;) {
    const auto& n = *nodes.Get(i);
    if (drawing[i] != kNone && takes_room(n.part()) && n.parent() >= 0 && std::uint32_t(n.parent()) < i)
      drawing[std::uint32_t(n.parent())] = drawing[i];
  }
  const auto host = [&](std::uint32_t i, const std::string& what) {
    if (i < drawing.size() && drawing[i] != kNone)
      wrong(i, "is read by " + what + ", which cannot read the GPU points of " + named(comp, drawing[i]));
  };
  if (comp.reads())
    for (const auto* r : *comp.reads())
      if (r->drawing() == kAnyDrawing && (r->channel() == S::ReadChannel::AnchorBox || r->channel() == S::ReadChannel::PointsBox))
        host(r->node(), "a box expression");
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const auto& n = *nodes.Get(i);
    if (n.avoid()) {
      host(i, "avoidance");
      if (n.avoid()->obstacles())
        for (auto k : *n.avoid()->obstacles()) host(k, "avoidance");
    }
    if (drawing[i] == kNone || !takes_room(n.part()) || n.parent() < 0 || std::uint32_t(n.parent()) >= i) continue;
    const auto& parent = *nodes.Get(std::uint32_t(n.parent()));
    if ((parent.kind_as_FlexContainer() || parent.kind_as_GridContainer()) && (!n.layout_item() || n.layout_item()->in_flow()))
      host(i, "a layout");
  }
  if (comp.layout_poses())
    for (const auto* pose : *comp.layout_poses())
      if (pose->sets())
        for (const auto* set : *pose->sets())
          if (const auto* item = set->state_as_LayoutItem(); item && item->in_flow() && set->fields() && set->fields()->size() && set->fields()->Get(0) == 0)
            host(set->node(), "a layout pose");
  if (comp.names())
    for (const auto* group : *comp.names()) {
      if (group->around())
        for (auto i : *group->around()) host(i, "a label");
      if (group->names())
        for (const auto* name : *group->names()) {
          host(name->words(), "a label");
          if (name->places())
            for (const auto* p : *name->places())
              if (!p->point()) host(p->node(), "a label");
        }
    }
  return ok;
}

}  // namespace

// ------------------------------------------------------------------ what a package may state

bool row_reads_eye(const S::BakedShader& row) {
  const auto* fields = row.fields();
  return fields && std::any_of(fields->begin(), fields->end(), [](const auto* f) { return f->type() == S::ShaderFieldType::Eye; });
}

bool check_tables(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  std::map<std::uint32_t, MadeTable> made;
  std::map<std::uint32_t, std::uint32_t> by;
  bool ok = true;
  for (std::uint32_t i = 0; i < size_of(nodes); ++i) {
    const S::Node& n = *nodes->Get(i);
    const auto wrong = [&](const std::string& what) {
      refuse(d, ir::code("TABLE_INVALID"), *comp, i, named(*comp, i) + " " + what);
      ok = false;
    };
    if (n.parent() >= 0 && n.parent() < std::int32_t(i) && nodes->Get(std::uint32_t(n.parent()))->kind_as_Table())
      wrong("lies under a Table, which holds nothing");
    if (const auto* s = n.kind_as_Shader(); s && s->point() == S::ShaderPoint::DataRow) check_row_spaces(*comp, *s, wrong);
    const S::Table* t = n.kind_as_Table();
    if (!t) continue;
    if (t->rows() == 0 || t->rows() > kMostRows)
      wrong("has " + std::to_string(t->rows()) + " rows; a table has 1 to 2^24");
    check_columns(t->columns(), t->samples(), t->sample_step(), wrong);
    const MadeTable m = check_outputs(pkg, *t, wrong);
    if (m.maker == kNone) continue;
    made.emplace(i, m);
    if (const auto [first, fresh] = by.emplace(m.maker, i); !fresh)
      wrong("has maker " + named(*comp, m.maker) + " which already makes another table, " + named(*comp, first->second));
  }
  return ok && (made.empty() || check_made_readers(*comp, made, d));
}

namespace {
RowSource source_of(const S::Table& t) { return {t.rows(), t.numbers(), t.columns(), t.samples(), t.sample_step()}; }
RowSource source_of(const S::SampledField& f) { return {places(f), nullptr, f.columns(), f.samples(), f.sample_step()}; }
}  // namespace

std::uint32_t places(const S::SampledField& f) {
  std::uint64_t n = 1;
  for (std::uint32_t a = 0; a < size_of(f.axes()); ++a) n = std::min<std::uint64_t>(n * f.axes()->Get(a)->count(), 0xFFFFFFFFu);
  return std::uint32_t(n);
}

namespace {
bool laid_out(GridTexture& t) {
  constexpr std::uint32_t kMost = GridTexture::kMost;
  const auto [x, y, z] = t.count;
  constexpr std::uint32_t kPlaces = kMost * kMost;
  if (!x || !y || !z || x > kPlaces || y > kPlaces || z > kPlaces) return false;
  const auto pieces = [](std::uint32_t n) { return (n + kMost - 1) / kMost; };
  std::uint64_t width = std::uint64_t(std::min(x, kMost)) * pieces(y), height = std::uint64_t(std::min(y, kMost)) * pieces(x);
  if (z > 1) {
    if (x > kMost || y > kMost) return false;
    const std::uint32_t down = kMost / y;
    t.across = (z + down - 1) / down;
    width = std::uint64_t(x) * t.across, height = std::uint64_t(y) * ((z + t.across - 1) / t.across);
  }
  if ((x > kMost && y > kMost) || width > kMost || height > kMost) return false;
  t.width = std::uint32_t(width), t.height = std::uint32_t(height);
  return true;
}
}  // namespace

std::optional<GridTexture> GridTexture::of(const S::SampledField& f) {
  GridTexture t;
  for (std::uint32_t a = 0; a < std::min(size_of(f.axes()), 3u); ++a) t.count[a] = f.axes()->Get(a)->count();
  return laid_out(t) ? std::optional(t) : std::nullopt;
}
GridTexture GridTexture::of(const std::array<std::uint32_t, 3>& count) {
  GridTexture t;
  t.count = count;
  laid_out(t);
  return t;
}

GridCopies GridCopies::of(const GridTexture& g) {
  GridCopies c;
  c.width = g.width, c.height = g.height;
  const auto [x, y, z] = g.count;
  const std::uint32_t most = std::max(x, y), levels = std::uint32_t(std::bit_width(most - 1));
  if (z > 1 || !levels || most > GridTexture::kMost) return c;
  const std::uint32_t end = along(most, levels) + 1;
  const std::uint32_t width = x >= y ? std::max(x, end) : x + (x + 1) / 2, height = x >= y ? y + (y + 1) / 2 : std::max(y, end);
  if (std::max(width, height) > GridTexture::kMost) return c;
  return {levels, width, height};
}

float half_value(std::uint16_t h) {
  const std::uint32_t sign = std::uint32_t(h & 0x8000u) << 16, e = h >> 10 & 31u, f = h & 1023u;
  if (e == 0) return std::bit_cast<float>(sign | std::bit_cast<std::uint32_t>(float(f) * 0x1p-24f));
  return std::bit_cast<float>(sign | (e == 31 ? 255u : e + 112u) << 23 | f << 13);
}

namespace {
/// Tells each way in which a field's record is not one that a grid can be read from.
template <class Wrong>
void each_field_problem(const S::SampledField& f, const Wrong& wrong) {
  const std::uint32_t axes = size_of(f.axes());
  if (axes < 1 || axes > 3) {
    wrong("has " + std::to_string(axes) + " axes; a grid has 1 to 3");
    return;
  }
  std::uint64_t whole = 1;
  for (std::uint32_t a = 0; a < axes; ++a) {
    const S::FieldAxis& x = *f.axes()->Get(a);
    const std::string at = "has axis " + std::to_string(a) + " ";
    if (x.count() == 0) wrong(at + "with no sample");
    if (!std::isfinite(x.first()) || !std::isfinite(x.step()) || x.step() == 0)
      wrong(at + "from " + std::to_string(x.first()) + " in steps of " + std::to_string(x.step()) + "; both are finite, and a step is not 0");
    if (x.past() > S::Spread::MAX) wrong(at + "that goes on in an unknown way past its ends");
    whole = std::min<std::uint64_t>(whole * x.count(), std::uint64_t(1) << 31);
  }
  if (whole > kMostPlaces) wrong("has " + std::to_string(whole) + " places; a grid has 2^30 at the most");
  if (!size_of(f.columns())) wrong("has no column");
  check_columns(f.columns(), f.samples(), f.sample_step(), wrong);
  const S::Column* flow = f.flow() < size_of(f.columns()) ? f.columns()->Get(f.flow()) : nullptr;
  if (f.flow() != kNone && (!flow || flow->source() != S::ColumnSource::Sampled || flow->kind() != S::ColumnKind::Number || flow->width() != axes))
    wrong("has a flow, " + (flow ? column_name(*f.columns(), f.flow()) : "column " + std::to_string(f.flow())) + ", that is no sampled Number " + std::to_string(axes) +
          " wide, as many as it has axes");
  for (std::uint32_t c = 0; c < size_of(f.columns()); ++c) {
    const S::Column& x = *f.columns()->Get(c);
    const auto bad = [&](const std::string& what) { wrong("has " + column_name(*f.columns(), c) + ", " + what); };
    if (x.source() == S::ColumnSource::Made && x.output()) bad("which names an output; only a DataRow of a Table has several");
    if (x.source() == S::ColumnSource::Made && axes > 2) bad("made by a shader; a grid of three axes has none yet");
    if (x.source() == S::ColumnSource::Made && x.kind() == S::ColumnKind::Color) bad("a Color made by a shader; what a shader makes is a Number, a Light or a Whole");
    if (x.source() == S::ColumnSource::Made && x.kind() == S::ColumnKind::Light && x.width() == 4 && size_of(x.least()) == 4 && x.least()->Get(3) < 0)
      bad("a Light whose alpha may be below 0; it is mixed by it");
    if (x.source() == S::ColumnSource::Formula) bad("a formula, which a grid's columns are not: a surface or a shader works it out from the field");
    if (x.kind() == S::ColumnKind::Place || x.kind() == S::ColumnKind::Turn)
      bad("a " + std::string(S::EnumNameColumnKind(x.kind())) + "; a grid holds Numbers, Colors, Lights and Wholes");
    if (x.rate() != kNone && f.flow() != kNone) bad("which has a rate beside the field's flow: it is followed along the one or the other");
  }
  for (std::uint32_t e = 0; e < size_of(f.samples()); ++e)
    if (f.samples()->Get(e)->rows()) wrong("has samples[" + std::to_string(e) + "] of some places only; a grid's have every one");
}

}  // namespace

bool field_well_formed(const S::SampledField& f) {
  bool ok = true;
  each_field_problem(f, [&](const std::string&) { ok = false; });
  return ok;
}

bool check_fields(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; i < size_of(nodes); ++i) {
    const S::Node& n = *nodes->Get(i);
    const auto wrong = [&](const std::string& what) {
      refuse(d, ir::code("FIELD_INVALID"), *comp, i, named(*comp, i) + " " + what);
      ok = false;
    };
    if (n.parent() >= 0 && n.parent() < std::int32_t(i) && nodes->Get(std::uint32_t(n.parent()))->kind_as_SampledField())
      wrong("lies under a SampledField, which holds nothing");
    const S::SampledField* f = n.kind_as_SampledField();
    if (!f) continue;
    each_field_problem(*f, wrong);
    for (std::uint32_t c = 0; c < size_of(f->columns()); ++c) {
      const S::Column& x = *f->columns()->Get(c);
      if (x.source() != S::ColumnSource::Made || x.maker() == kNone || size_of(f->axes()) < 1 || size_of(f->axes()) > 2) continue;
      const S::Shader* s = x.maker() < size_of(nodes) ? nodes->Get(x.maker())->kind_as_Shader() : nullptr;
      const std::string is = "has " + column_name(*f->columns(), c) + ", made by " + named(*comp, x.maker());
      const std::uint32_t across = f->axes()->Get(0)->count(), down = size_of(f->axes()) > 1 ? f->axes()->Get(1)->count() : 1;
      static constexpr std::uint8_t kWidths[] = {1, 2, 4, 1, 2, 4};  // TexelFormat; past them whole numbers
      if (!s || s->point() != S::ShaderPoint::DataTexel) wrong(is + ", which makes no texture; only a DataTexel Shader does");
      else if (s->width() != across || s->height() != down)
        wrong(is + ", a texture of " + std::to_string(s->width()) + " x " + std::to_string(s->height()) + "; the grid has " + std::to_string(across) + " x " + std::to_string(down) + " places");
      else if (baked_shader(pkg, x.maker()) >= 0 &&  // its type alone says what a texel holds
               (std::size_t(s->format()) >= std::size(kWidths) || kWidths[std::size_t(s->format())] != x.width()))
        wrong(is + ", whose texels are " + S::EnumNameTexelFormat(s->format()) + "; the column is " + std::to_string(x.width()) + " numbers wide");
    }
  }
  return ok;
}

bool check_column_reads(const S::ScenePackage& pkg, const Graph& graph, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const auto* reads = comp ? comp->column_reads() : nullptr;
  bool ok = true;
  const auto wrong = [&](std::uint32_t node, const std::string& what, ExprOp of = ExprOp::Column) {
    const S::NodeKind kind = node < size_of(nodes) ? nodes->Get(node)->kind_type() : S::NodeKind::NONE;
    if (kind == S::NodeKind::SampledField) of = ExprOp::Field;
    if (kind == S::NodeKind::ColorScale) of = ExprOp::ScaleColor;
    refuse(d, of == ExprOp::Field ? ir::code("FIELD_INVALID") : of == ExprOp::ScaleColor ? ir::code("SCALE_INVALID") : ir::code("TABLE_INVALID"), *comp, node, what);
    ok = false;
  };
  for (std::uint32_t r = 0; r < size_of(reads); ++r) {
    const S::ColumnRead& x = *reads->Get(r);
    const S::Table* t = x.table() < size_of(nodes) ? nodes->Get(x.table())->kind_as_Table() : nullptr;
    const std::string what = "Composition.column_reads[" + std::to_string(r) + "] ";
    if (const S::SampledField* f = x.table() < size_of(nodes) ? nodes->Get(x.table())->kind_as_SampledField() : nullptr) {
      if (x.column() >= size_of(f->columns()))
        wrong(x.table(), what + "reads column " + std::to_string(x.column()) + " of " + named(*comp, x.table()) + ", which has " +
                             std::to_string(size_of(f->columns())));
      else if (x.component() >= f->columns()->Get(x.column())->width())
        wrong(x.table(), what + "reads component " + std::to_string(x.component()) + " of " + named(*comp, x.table()) + "'s " +
                             column_name(*f->columns(), x.column()) + ", which is " + std::to_string(f->columns()->Get(x.column())->width()) + " wide");
    } else if (x.table() < size_of(nodes) && nodes->Get(x.table())->kind_as_ColorScale()) {
      if (x.column() != 0 || x.component() > 3)
        wrong(x.table(), what + "reads component " + std::to_string(x.component()) + " of column " + std::to_string(x.column()) + " of " +
                             named(*comp, x.table()) + ", a ColorScale: it has one column, a colour and its opacity");
    } else if (!t) {
      wrong(x.table(), what + "reads " + named(*comp, x.table()) + " which is no Table");
    } else if (x.column() >= size_of(t->columns()) && x.component() != kRowItself && x.component() != kRowNumber) {
      wrong(x.table(), what + "reads column " + std::to_string(x.column()) + " of " + named(*comp, x.table()) + ", which has " +
                           std::to_string(size_of(t->columns())));
    } else if (x.component() != kRowItself && x.component() != kRowNumber && t->columns()->Get(x.column())->source() == S::ColumnSource::Made) {
      wrong(x.table(), what + "reads " + column_name(*t->columns(), x.column()) + " of " + named(*comp, x.table()) +
                           ", made on the GPU; no expression can read it, including a formula of another column");
    } else if (x.component() != kRowItself && x.component() != kRowNumber && x.component() >= t->columns()->Get(x.column())->width()) {
      wrong(x.table(), what + "reads component " + std::to_string(x.component()) + " of " + named(*comp, x.table()) + "'s " +
                           column_name(*t->columns(), x.column()) + ", which is " + std::to_string(t->columns()->Get(x.column())->width()) + " wide");
    }
  }
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
    const ExprNode& n = graph.nodes[i];
    if (n.op != ExprOp::Column && n.op != ExprOp::Field && n.op != ExprOp::ScaleColor) continue;
    const std::string what = "expression node " + std::to_string(i) + " reads ";
    if (n.index >= size_of(reads)) {
      wrong(kNone, what + "Composition.column_reads[" + std::to_string(n.index) + "], which does not exist", n.op);
      continue;
    }
    const std::uint32_t of = reads->Get(n.index)->table();
    if (of >= size_of(nodes)) continue;  // said above
    const S::SampledField* f = nodes->Get(of)->kind_as_SampledField();
    const bool scale = nodes->Get(of)->kind_type() == S::NodeKind::ColorScale;
    if (scale != (n.op == ExprOp::ScaleColor))
      wrong(of, what + (scale ? "a row or a place of " + named(*comp, of) + ", which has colours by value" : "a colour of " + named(*comp, of) + ", which is no ColorScale"), n.op);
    else if ((f != nullptr) != (n.op == ExprOp::Field))
      wrong(of, what + (f ? "a row of " : "a place of ") + named(*comp, of) + ", which has " + (f ? "places" : "rows"));
    else if (f && n.args.size() == size_of(f->axes()) + 2 && size_of(f->axes()) <= 2) {
      const std::uint32_t c = reads->Get(n.index)->column();
      if (c < size_of(f->columns()) && f->columns()->Get(c)->source() != S::ColumnSource::Made)
        wrong(of, what + "the mean of " + column_name(*f->columns(), c) + " of " + named(*comp, of) + ", whose numbers are given; only a column that a shader makes has its means so far");
    } else if (f && n.args.size() != size_of(f->axes()) + 1)
      wrong(of, what + named(*comp, of) + " by " + std::to_string(n.args.size()) + " numbers; it takes one for each of its " +
                    std::to_string(size_of(f->axes())) + " axes, and the seconds along its samples");
  }
  if (!ok) return false;

  // What each formula reads, and from there the circles.
  using Place = std::pair<std::uint32_t, std::uint32_t>;  // a table's node and a column
  std::map<Place, std::vector<Place>> leads;
  std::vector<std::uint32_t> mark(graph.nodes.size(), 0), stack;
  std::uint32_t walk = 0;
  for (std::uint32_t i = 0; i < size_of(nodes); ++i) {
    const S::Table* t = nodes->Get(i)->kind_as_Table();
    for (std::uint32_t c = 0; t && c < size_of(t->columns()); ++c) {
      const S::ExprRef* f = t->columns()->Get(c)->formula();
      if (!f || !f->outputs()) continue;
      ++walk;
      auto& to = leads[{i, c}];
      stack.assign(f->outputs()->begin(), f->outputs()->end());
      while (!stack.empty()) {
        const std::uint32_t x = stack.back();
        stack.pop_back();
        if (x >= graph.nodes.size() || mark[x] == walk) continue;
        mark[x] = walk;
        const ExprNode& n = graph.nodes[x];
        for (std::uint32_t o : n.operands()) stack.push_back(o);
        if (n.op != ExprOp::Column) continue;
        const S::ColumnRead& r = *reads->Get(n.index);
        if (n.a == kNone && r.table() != i)
          wrong(i, named(*comp, i) + "'s " + column_name(*t->columns(), c) + " reads " + named(*comp, r.table()) +
                       " and names no row of it; only a table's own row goes without saying");
        if (r.component() != kRowItself && r.component() != kRowNumber) to.push_back({r.table(), r.column()});
      }
    }
  }
  std::map<Place, int> state;  // 1 while its own reads are followed, 2 after
  std::map<Place, int> deep;   // how many formulas stand one behind the other, its own the last
  for (const auto& [from, all] : leads) {
    if (state[from]) continue;
    std::vector<std::pair<Place, std::size_t>> path{{from, 0}};
    state[from] = 1;
    while (!path.empty()) {
      auto& [at, next] = path.back();
      const auto found = leads.find(at);
      if (found == leads.end() || next >= found->second.size()) {
        state[at] = 2;
        if (found != leads.end()) {
          int& d = deep[at];
          for (const Place& p : found->second) d = std::max(d, deep[p]);
          if (++d > kMostDeep) {
            wrong(at.first, named(*comp, at.first) + "'s " + column_name(*nodes->Get(at.first)->kind_as_Table()->columns(), at.second) +
                                " is worked out through more than " + std::to_string(kMostDeep) + " columns, one behind the other");
            return false;
          }
        }
        path.pop_back();
        continue;
      }
      const Place to = found->second[next++];
      int& there = state[to];
      if (there == 2) continue;
      if (there == 0) {
        there = 1;
        path.push_back({to, 0});
        continue;
      }
      std::string round;
      for (auto x = std::find_if(path.begin(), path.end(), [&](const auto& p) { return p.first == to; }); x != path.end(); ++x)
        round += column_name(*nodes->Get(x->first.first)->kind_as_Table()->columns(), x->first.second) + " reads ";
      wrong(to.first, named(*comp, to.first) + " works a column out from itself: " + round +
                          column_name(*nodes->Get(to.first)->kind_as_Table()->columns(), to.second) +
                          ". Work it out in the script, as constants or samples");
      return false;
    }
  }
  return ok;
}

namespace {
/// The first of `n` numbers that is not finite, or `n`.
template <class T>
std::size_t first_odd(const T* v, std::size_t n) {
  for (std::size_t from = 0; from < n; from += 4096) {  // all of a stretch at once, which a processor does many at a time
    const std::size_t to = std::min(n, from + 4096);
    bool odd = false;
    if constexpr (std::is_same_v<T, std::uint16_t>)
      for (std::size_t k = from; k < to; ++k) odd |= (v[k] & 0x7c00u) == 0x7c00u;
    else
      for (std::size_t k = from; k < to; ++k) odd |= !(std::fabs(v[k]) <= std::numeric_limits<T>::max());
    if (!odd) continue;
    for (std::size_t k = from; k < to; ++k)
      if constexpr (std::is_same_v<T, std::uint16_t>) {
        if ((v[k] & 0x7c00u) == 0x7c00u) return k;
      } else if (!std::isfinite(v[k])) {
        return k;
      }
  }
  return n;
}

std::string data_problem(const RowSource& t, const PackageResources& resources) {
  std::string why;
  const auto numbers = [&](const S::ResourceRef* ref, const S::Column& c, std::uint64_t each, const std::string& what) {
    const auto* data = verified<S::ColumnData>(ref, resources);
    if (!data) return why = what + " is no ColumnData resource", false;
    const std::uint64_t count = each * c.width(), f = size_of(data->singles()), g = size_of(data->doubles()), h = size_of(data->halves());
    const bool several = (f != 0) + (g != 0) + (h != 0) > 1;
    if (several || f + g + h != count)
      return why = what + " holds " + std::to_string(f + g + h) + " values" + (several ? " in several widths" : "") + " in place of " +
                   std::to_string(count), false;
    const std::size_t odd = f ? first_odd(data->singles()->data(), f) : g ? first_odd(data->doubles()->data(), g) : h ? first_odd(data->halves()->data(), h) : 0;
    if (odd != count) return why = what + " holds a value that is not finite, value " + std::to_string(odd), false;
    const auto at = [&](std::size_t k) { return f ? double(data->singles()->Get(k)) : g ? data->doubles()->Get(k) : double(half_value(data->halves()->Get(k))); };
    if (c.kind() == S::ColumnKind::Turn)
      for (std::size_t k = 0; k < count; k += 4)
        if (const Turn4 q{at(k), at(k + 1), at(k + 2), at(k + 3)}; !(length(q) > 0) || !std::isfinite(length(q)))
          return why = what + " holds a quaternion without a length, turn " + std::to_string(k / 4), false;
    return true;
  };
  const auto list = [&](const S::ResourceRef* ref, const std::string& what, std::span<const std::uint32_t>& out) {
    const auto* data = verified<S::RowList>(ref, resources);
    if (!data) return why = what + " is no RowList resource", false;
    if (data->rows()) out = {data->rows()->data(), data->rows()->size()};
    return true;
  };
  if (t.rows == 0) return "has no rows";  // check_tables' to say: the build looks at both, whatever the first found
  if (t.numbers) {
    std::span<const std::uint32_t> v;
    if (!list(t.numbers, "numbers", v)) return why;
    if (v.size() != t.rows) return "numbers holds " + std::to_string(v.size()) + " in place of " + std::to_string(t.rows);
    std::vector<std::uint32_t> sorted(v.begin(), v.end());
    std::sort(sorted.begin(), sorted.end());
    if (sorted.back() >= kMostRows) return "numbers holds " + std::to_string(sorted.back()) + ", and a number is below 2^24";
    if (const auto twice = std::adjacent_find(sorted.begin(), sorted.end()); twice != sorted.end())
      return "numbers holds " + std::to_string(*twice) + " twice";
  }
  std::vector<const S::Column*> sampled;
  std::vector<std::string> names;
  for (std::uint32_t c = 0; c < size_of(t.columns); ++c) {
    const S::Column& x = *t.columns->Get(c);
    if (x.source() == S::ColumnSource::Sampled) sampled.push_back(&x), names.push_back(column_name(*t.columns, c));
    if (x.source() == S::ColumnSource::Constant && !numbers(x.data(), x, t.rows, column_name(*t.columns, c))) return why;
  }
  for (std::uint32_t e = 0; e < size_of(t.samples); ++e) {
    const S::TableSamples& s = *t.samples->Get(e);
    const std::string what = "samples[" + std::to_string(e) + "]";
    if (size_of(s.values()) != sampled.size()) return what + " has not a value for each sampled column";
    std::uint32_t present = t.rows;
    if (s.rows()) {
      std::span<const std::uint32_t> v;
      if (!list(s.rows(), what + ".rows", v)) return why;
      for (std::size_t k = 0; k < v.size(); ++k)
        if (v[k] >= t.rows || (k && v[k] <= v[k - 1]))
          return what + ".rows is not ascending or names a row past the table's " + std::to_string(t.rows) + ", at " + std::to_string(k);
      present = std::uint32_t(v.size());
    }
    for (std::uint32_t k = 0; k < sampled.size(); ++k)
      if (const S::ResourceRef ref = *s.values()->Get(k); !numbers(&ref, *sampled[k], std::uint64_t(present) * s.count(), what + "'s " + names[k]))
        return why;
  }
  return {};
}
}  // namespace

std::string table_data_problem(const S::Table& t, const PackageResources& resources) { return data_problem(source_of(t), resources); }
std::string field_data_problem(const S::SampledField& f, const PackageResources& resources) {
  if (std::string why = data_problem(source_of(f), resources); !why.empty()) return why;
  // A colour is mixed by its alpha: one below 0 would make of the mix a colour that none of them is near.
  const RowTable rows(f, resources);
  for (std::uint32_t c = 0; c < size_of(f.columns()); ++c) {
    const S::Column& x = *f.columns()->Get(c);
    if (x.kind() != S::ColumnKind::Light || x.width() != 4 || x.source() == S::ColumnSource::Made) continue;
    for (std::uint32_t k = 0; k < (rows.sampled(c) ? rows.samples() : 1); ++k) {
      const RowTable::Numbers v = rows.sample(c, k);
      for (std::size_t p = 0; p < places(f); ++p)
        if (v[4 * p + 3] < 0) return "holds a Light whose alpha is below 0, " + column_name(*f.columns(), c) + ", sample " + std::to_string(k) + ", place " + std::to_string(p);
    }
  }
  return "";
}

// ------------------------------------------------------------------ constants and samples

RowTable::RowTable(const S::Table& t, const PackageResources& resources) : RowTable(source_of(t), resources) {}
RowTable::RowTable(const S::SampledField& f, const PackageResources& resources) : RowTable(source_of(f), resources) {}

RowTable::RowTable(const RowSource& t, const PackageResources& resources) : rows_(t.rows), step_(t.step) {
  const auto numbers = [&](const S::ResourceRef* ref) {
    const auto* data = flatbuffers::GetRoot<S::ColumnData>(resources.bytes(ref->index()).data());
    Numbers out;
    out.resource = ref->index();
    if (size_of(data->singles())) out.f = data->singles()->data();
    else if (size_of(data->halves())) out.h = data->halves()->data();
    else if (data->doubles()) out.d = data->doubles()->data();
    return out;
  };
  const auto list = [&](const S::ResourceRef* ref) {
    const auto* v = flatbuffers::GetRoot<S::RowList>(resources.bytes(ref->index()).data())->rows();
    return v ? std::span<const std::uint32_t>(v->data(), v->size()) : std::span<const std::uint32_t>();
  };
  if (t.numbers) numbers_ = list(t.numbers);
  numbers_key_ = Preimage("palladion.table.numbers").hash(hash_of(numbers_)).done();
  std::uint32_t sampled = 0;
  for (std::uint32_t c = 0; c < size_of(t.columns); ++c) {
    const S::Column& x = *t.columns->Get(c);
    Column out{x.kind(), x.source(), x.width(), x.rate(), kNone, {}, {}, {}};
    if (x.source() == S::ColumnSource::Sampled) out.sampled = sampled++;
    if (x.source() == S::ColumnSource::Constant) {
      out.constant = numbers(x.data());
      out.constant_key = ir::blake3(resources.bytes(x.data()->index()));
    }
    columns_.push_back(out);
  }
  for (std::uint32_t e = 0; e < size_of(t.samples); ++e) {
    const S::TableSamples& s = *t.samples->Get(e);
    Entry out;
    out.first = samples_;
    if (s.rows()) out.list = list(s.rows()), out.all = out.list.size() == rows_;  // ascending and below: every row
    if (!out.all) out.rows_key = hash_of(out.list), out.places_key = Preimage("palladion.table.places").u32(rows_).hash(out.rows_key).done();
    for (std::uint32_t k = 0; k < sampled; ++k) {
      const S::ResourceRef ref = *s.values()->Get(k);
      out.values.push_back(numbers(&ref));
    }
    samples_ += s.count();
    entries_.push_back(std::move(out));
  }
  for (Column& c : columns_) {
    if (c.kind != S::ColumnKind::Place) continue;
    std::array<double, 3> lo, hi;
    lo.fill(INFINITY), hi.fill(-INFINITY);
    const auto hold = [&](const Numbers& v, std::size_t rows) {
      for (std::size_t r = 0; r < rows; ++r)
        for (std::uint32_t j = 0; j < c.width; ++j) lo[j] = std::min(lo[j], v[r * c.width + j]), hi[j] = std::max(hi[j], v[r * c.width + j]);
    };
    if (c.constant.f || c.constant.d || c.constant.h) hold(c.constant, rows_);
    for (std::uint32_t e = 0; c.sampled != kNone && e < entries_.size(); ++e)
      hold(entries_[e].values[c.sampled], std::size_t((e + 1 < entries_.size() ? entries_[e + 1].first : samples_) - entries_[e].first) * present(entries_[e]));
    for (std::uint32_t j = 0; j < c.width; ++j)
      if (lo[j] <= hi[j]) c.origin[j] = 64 * std::nearbyint((lo[j] / 2 + hi[j] / 2) / 64);
  }
}

bool RowTable::ever_absent() const {
  return std::any_of(entries_.begin(), entries_.end(), [](const Entry& e) { return !e.all; });
}

std::size_t RowTable::part_size(std::uint32_t column, std::uint32_t k) const {
  const Column& c = columns_[column];
  return std::size_t(c.sampled == kNone ? rows_ : present(entry(k))) * c.width;
}

void RowTable::part(std::uint32_t column, std::uint32_t k, std::span<float> out) const {
  const Column& c = columns_[column];
  const Numbers& v = c.sampled == kNone ? c.constant : entry(k).values[c.sampled];
  const std::size_t from = c.sampled == kNone ? 0 : (k - entry(k).first) * out.size();
  for (std::size_t j = 0; j < out.size(); ++j) out[j] = float(v[from + j] - (c.kind == S::ColumnKind::Place ? c.origin[j % c.width] : 0.0));
}

ir::Hash RowTable::part_key(std::uint32_t column, std::uint32_t k) const {
  const Column& c = columns_[column];
  Preimage p("palladion.table.part");
  p.u32(c.width).hash(c.sampled == kNone ? c.constant_key : slice(c, k).hash);
  for (double o : c.origin) p.f64(o);
  return p.done();
}

void RowTable::places(std::uint32_t k, std::span<std::uint32_t> out) const {
  std::fill(out.begin(), out.end(), 0u);
  for (const std::uint32_t row : entry(k).list) out[2 * (row / 32)] |= 1u << (row % 32);
  for (std::size_t w = 2, n = 0; w < out.size(); w += 2) out[w + 1] = std::uint32_t(n += std::size_t(std::popcount(out[w - 2])));
}

RowTable::Moment RowTable::at(std::int64_t flicks) const {
  if (samples_ == 0 || flicks <= 0) return {};
  const std::int64_t k = flicks / step_;
  if (k >= std::int64_t(samples_) - 1) return {samples_ - 1, 0};
  return {std::uint32_t(k), double(flicks % step_) / double(step_)};
}

RowTable::Moment RowTable::after(double s) const {
  const double flicks = std::nearbyint(s * double(kFlicksPerSecond));
  return at(!(flicks > 0) ? 0 : flicks >= 0x1p62 ? std::int64_t(1) << 62 : std::int64_t(flicks));
}

RowTable::Part RowTable::part(std::uint32_t column, std::uint32_t k) const {
  const Column& c = columns_[column];
  Part p;
  const Numbers& v = c.sampled == kNone ? c.constant : entry(k).values[c.sampled];
  p.resource = v.resource, p.width = v.h ? Width::Half : v.f ? Width::Single : Width::Double;
  p.hash = c.sampled == kNone ? c.constant_key : slice(c, k).hash;
  if (c.sampled != kNone) p.first = std::uint64_t(k - entry(k).first) * rows_ * c.width;
  return p;
}

RowTable::Numbers RowTable::sample(std::uint32_t column, std::uint32_t k) const {
  const Column& c = columns_[column];
  if (c.sampled == kNone) return c.constant;
  const Entry& e = entry(k);
  Numbers v = e.values[c.sampled];
  const std::size_t from = std::size_t(k - e.first) * rows_ * c.width;
  if (v.f) v.f += from;
  else if (v.d) v.d += from;
  else v.h += from;
  return v;
}

const RowTable::Entry& RowTable::entry(std::uint32_t k) const {
  return *(std::upper_bound(entries_.begin(), entries_.end(), k, [](std::uint32_t at, const Entry& e) { return at < e.first; }) - 1);
}

std::uint32_t RowTable::place(std::uint32_t k, std::uint32_t row) const {
  const Entry& e = entry(k);
  if (e.all) return row < rows_ ? row : kNone;
  const auto at = std::lower_bound(e.list.begin(), e.list.end(), row);
  return at != e.list.end() && *at == row ? std::uint32_t(at - e.list.begin()) : kNone;
}

double RowTable::seconds() const { return double(step_) / double(kFlicksPerSecond); }

void RowTable::value(std::uint32_t column, std::uint32_t row, Moment m, std::span<double> out) const {
  const Column& c = columns_[column];
  const auto of = [&](const Column& x, std::uint32_t k, std::uint32_t at, double* to) {
    const Entry& e = entry(k);
    const std::size_t each = present(e);
    for (std::uint32_t j = 0; j < x.width; ++j) to[j] = e.values[x.sampled][((k - e.first) * each + at) * x.width + j];
  };
  Turn4 x{}, y{};
  if (c.sampled == kNone)
    for (std::uint32_t j = 0; j < c.width; ++j) x[j] = c.constant[std::size_t(row) * c.width + j];
  else
    of(c, m.k, place(m.k, row), x.data());
  const bool turn = c.kind == S::ColumnKind::Turn;
  const auto unit = [](Turn4& q) {
    const double l = length(q);
    for (double& v : q) v /= l;
  };
  if (turn) unit(x);
  const std::uint32_t after = c.sampled != kNone && m.share > 0 && c.kind != S::ColumnKind::Whole ? place(m.k + 1, row) : kNone;
  if (after != kNone) {
    of(c, m.k + 1, after, y.data());
    Turn4 from{}, to{};
    if (c.rate != kNone) {
      of(columns_[c.rate], m.k, place(m.k, row), from.data());
      of(columns_[c.rate], m.k + 1, after, to.data());
    }
    // What stands still has one key all the way (key()), so it has one value, to the last bit.
    if (Turn4 given{}; of(c, m.k, place(m.k, row), given.data()), given == y && from == Turn4{} && to == Turn4{}) {
      std::copy_n(x.data(), c.width, out.data());
      return;
    }
    if (turn) {
      unit(y);
      if (x[0] * y[0] + x[1] * y[1] + x[2] * y[2] + x[3] * y[3] < 0)
        for (double& v : y) v = -v;
    }
    if (c.rate != kNone) {
      if (turn) from = turning(from.data(), x), to = turning(to.data(), y);
      for (double& v : from) v *= seconds();
      for (double& v : to) v *= seconds();
    }
    const bool light = c.kind == S::ColumnKind::Light && c.width == 4;
    const double alpha = light ? between(x[3], y[3], m.share) : 0;
    for (std::uint32_t j = 0; j < c.width; ++j) {
      if (light && j < 3) {
        if (alpha != 0) x[j] = between(x[j] * x[3], y[j] * y[3], m.share) / alpha;
      } else if (c.rate != kNone) {
        x[j] = between(x[j], y[j], m.share, from[j], to[j]);
      } else {
        x[j] = between(x[j], y[j], m.share);
      }
    }
    if (turn) unit(x);
  }
  for (std::uint32_t j = 0; j < c.width; ++j) out[j] = x[j];
}

void RowTable::values(std::uint32_t column, Moment m, std::span<double> out) const {
  const Column& c = columns_[column];
  const std::size_t w = c.width, n = std::size_t(rows_) * w;
  const bool mixes = c.sampled != kNone && m.share > 0 && c.kind != S::ColumnKind::Whole && m.k + 1 < samples_;
  const bool every = samples_ == 0 || (entry(m.k).all && (!mixes || entry(m.k + 1).all));
  if (every && c.kind != S::ColumnKind::Turn && !(mixes && (c.rate != kNone || c.kind == S::ColumnKind::Light))) {
    const auto widen = [&](const Numbers& v, double* to) {
      if (v.f) std::copy_n(v.f, n, to);
      else if (v.d) std::copy_n(v.d, n, to);
      else for (std::size_t j = 0; j < n; ++j) to[j] = v[j];
    };
    widen(sample(column, m.k), out.data());
    if (!mixes) return;
    const Numbers after = sample(column, m.k + 1);
    for (std::size_t row = 0; row < n; row += w) {
      double y[4], *x = out.data() + row;
      bool still = true;  // what stands still has one value all the way, to the last bit (value())
      for (std::size_t j = 0; j < w; ++j) y[j] = after[row + j], still = still && x[j] == y[j];
      for (std::size_t j = 0; !still && j < w; ++j) x[j] = between(x[j], y[j], m.share);
    }
    return;
  }
  for (std::uint32_t row = 0; row < rows_; ++row)
    if (const auto to = out.subspan(row * w, w); there(row, m)) value(column, row, m, to);
    else std::ranges::fill(to, NAN);
}

RowTable::Slice RowTable::slice(const Column& c, std::uint32_t k) const {
  const std::pair at{c.sampled, k};
  {
    std::lock_guard hold(kept_->lock);
    if (const auto found = kept_->slices.find(at); found != kept_->slices.end()) return found->second;
  }
  const Entry& e = entry(k);
  const std::size_t each = std::size_t(present(e)) * c.width, from = (k - e.first) * each;
  const Numbers& v = e.values[c.sampled];
  Slice out;
  out.hash = Preimage(v.f ? "singles" : v.h ? "halves" : "doubles")
                 .hash(v.f ? ir::blake3({reinterpret_cast<const std::uint8_t*>(v.f + from), each * 4})
                       : v.h ? ir::blake3({reinterpret_cast<const std::uint8_t*>(v.h + from), each * 2})
                       : v.d ? ir::blake3({reinterpret_cast<const std::uint8_t*>(v.d + from), each * 8}) : ir::Hash{})
                 .done();
  out.zero = true;
  for (std::size_t j = 0; out.zero && j < each; ++j) out.zero = v[from + j] == 0;
  std::lock_guard hold(kept_->lock);
  return kept_->slices.emplace(at, out).first->second;
}

ir::Hash RowTable::key(std::uint32_t column, Moment m) const {
  const Column& c = columns_[column];
  Preimage p("palladion.table.column");
  p.u32(rows_).u32(std::uint32_t(c.kind)).u32(c.width);
  if (c.sampled == kNone) return p.u32(0).hash(c.constant_key).done();
  const Slice x = slice(c, m.k);
  p.hash(entry(m.k).rows_key).hash(x.hash);
  if (m.share == 0 || c.kind == S::ColumnKind::Whole) return p.u32(1).done();
  const Slice y = slice(c, m.k + 1);
  const bool same = y.hash == x.hash && entry(m.k + 1).rows_key == entry(m.k).rows_key;
  std::optional<Slice> from, to;
  if (c.rate != kNone) from = slice(columns_[c.rate], m.k), to = slice(columns_[c.rate], m.k + 1);
  if (same && (!from || (from->zero && to->zero))) return p.u32(1).done();
  p.u32(from ? 3 : 2).hash(entry(m.k + 1).rows_key).hash(y.hash).f64(m.share);
  if (from) p.hash(from->hash).hash(to->hash).f64(seconds());
  return p.done();
}

ir::Hash RowTable::rows_key(Moment m) const {
  return Preimage("palladion.table.rows").u32(rows_).hash(samples_ ? entry(m.k).rows_key : ir::Hash{}).done();
}

// ------------------------------------------------------------------ formulas

struct RowTables::Working {
  const Instant& at;
  std::map<std::uint32_t, RowTable::Moment> moments;                                               // by table
  std::map<std::array<std::uint32_t, 3>, std::optional<std::array<double, 4>>> values;              // by table, column and row
  std::map<std::pair<std::uint32_t, std::uint32_t>, ir::Hash> keys;                                // by table and column

  RowTable::Moment moment(const RowTables& t, std::uint32_t node) {
    const auto found = moments.find(node);
    return found != moments.end() ? found->second : moments.emplace(node, t.moment(node, at)).first->second;
  }
};

struct RowTables::Values final : ColumnValues {
  const RowTables& tables;
  Working& w;
  std::uint32_t row;
  Values(const RowTables& t, Working& working, std::uint32_t r) : tables(t), w(working), row(r) {}

  double value(std::uint32_t index, const double* of) const override {
    const S::ColumnReadT& r = tables.reads_[index];
    std::uint32_t which = row;
    if (of) {
      const double near = std::floor(*of + 0.5);
      if (!(near >= 0 && near < double(kMostRows))) return NAN;
      which = std::uint32_t(near);
    }
    const Held& t = tables.tables_.at(r.table);
    if (r.component == kRowItself || r.component == kRowNumber) {
      if (which >= t.rows->rows() || !t.rows->there(which, w.moment(tables, r.table))) return NAN;
      return r.component == kRowItself ? which : t.rows->number(which);
    }
    const std::array at{r.table, r.column, which};
    auto known = w.values.find(at);
    if (known == w.values.end()) {
      std::optional<std::array<double, 4>> got(std::in_place);
      if (!tables.value(r.table, r.column, which, w, {got->data(), t.widths[r.column]})) got.reset();
      known = w.values.emplace(at, got).first;
    }
    return known->second ? (*known->second)[r.component] : NAN;
  }
};

std::optional<RowTables> RowTables::open(const S::ScenePackage& pkg, const Graph& graph, const PackageResources& resources,
                                         std::string& error) {
  RowTables out;
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  for (std::uint32_t r = 0; comp && r < size_of(comp->column_reads()); ++r) {
    const S::ColumnRead& x = *comp->column_reads()->Get(r);
    S::ColumnReadT& to = out.reads_.emplace_back();
    to.table = x.table(), to.column = x.column(), to.component = x.component();
  }
  const auto compile = [&](const S::ExprRef& f, std::uint32_t params) -> std::shared_ptr<const Program> {
    auto program = Program::compile(graph, {f.outputs()->data(), f.outputs()->size()}, params, error);
    return program ? std::make_shared<const Program>(std::move(*program)) : nullptr;
  };
  const auto work_out = [&](std::optional<Formula>& formula, const S::ExprRef& f, std::uint32_t params) {
    formula.emplace();
    if (!(formula->program = compile(f, params))) return false;
    Graph part = part_of(graph, {f.outputs()->data(), f.outputs()->size()}, formula->outputs, [&](ExprNode& n) {
      Leaf leaf{Leaf::Kind::Time, 0, {}};
      switch (n.op) {
        case ExprOp::Param: formula->numbers |= n.index == 1; return;
        case ExprOp::Time: break;
        case ExprOp::Read: leaf = {Leaf::Kind::Read, n.index, {}}; break;
        case ExprOp::Column: leaf = {Leaf::Kind::Column, n.index, {}}; break;
        case ExprOp::Sampled: leaf = {Leaf::Kind::Table, n.resource, ir::blake3(resources.bytes(n.resource))}; break;
        case ExprOp::Field: leaf = {Leaf::Kind::Table, n.index, graph.fields.at(n.index)->key()}; break;  // the program is compiled
        default: return;
      }
      (n.op == ExprOp::Sampled ? n.resource : n.index) = std::uint32_t(formula->leaves.size());
      formula->leaves.push_back(leaf);
    });
    part.scales = graph.scales;  // by the package's numbers, which go with the leaves: a kernel and a key have the colours
    std::vector<std::uint32_t> ahead;
    part = without_scales(part, formula->outputs, &ahead);
    if (!ahead.empty()) {
      std::vector<std::uint32_t> outputs;
      const Graph alone = part_of(part, ahead, outputs, [&](ExprNode& n) {
        if (n.op == ExprOp::Read) n.index = formula->leaves[n.index].index;
      });
      auto program = Program::compile(alone, outputs, 0, error);
      if (!program) return false;
      formula->ahead = std::make_shared<const Program>(std::move(*program));
      const std::vector<std::uint32_t> of = formula->outputs;
      const std::vector<Leaf> had = std::exchange(formula->leaves, {});
      const auto leaf = [&](ExprNode& n) {
        if (n.op != ExprOp::Time && n.op != ExprOp::Read && n.op != ExprOp::Column && n.op != ExprOp::Sampled && n.op != ExprOp::Field) return;
        std::uint32_t& at = n.op == ExprOp::Sampled ? n.resource : n.index;
        formula->leaves.push_back(had[at]);
        at = std::uint32_t(formula->leaves.size() - 1);
      };
      part = part_of(part, of, formula->outputs, leaf, [&](std::uint32_t x) -> std::optional<ExprNode> {
        const auto k = std::find(ahead.begin(), ahead.end(), x);
        if (k == ahead.end()) return std::nullopt;
        formula->leaves.push_back({Leaf::Kind::Ahead, std::uint32_t(k - ahead.begin()), {}});
        return ExprNode{.op = ExprOp::Read, .type = ExprType::F64, .index = std::uint32_t(formula->leaves.size() - 1)};
      });
    }
    Preimage whole("palladion.table.formula");
    for (std::uint32_t o : formula->outputs) whole.u32(o);
    formula->graph = whole.hash(ir::blake3(serialize(part))).done();
    formula->part = std::make_shared<const Graph>(std::move(part));
    return true;
  };
  for (std::uint32_t i = 0; i < size_of(nodes); ++i) {
    const S::Table* t = nodes->Get(i)->kind_as_Table();
    if (!t) continue;
    if (error = table_data_problem(*t, resources); !error.empty()) {
      error = named(*comp, i) + ": " + error;
      return std::nullopt;
    }
    Held& held = out.tables_[i];
    held.rows = std::make_unique<RowTable>(*t, resources);
    held.nth = std::uint32_t(out.nodes_.size()), out.nodes_.push_back(i);
    for (std::uint32_t c = 0; c < size_of(t->columns()); ++c) {
      const S::Column& x = *t->columns()->Get(c);
      held.kinds.push_back(x.kind()), held.widths.push_back(x.width());
      auto& formula = held.formulas.emplace_back();
      if (x.source() == S::ColumnSource::Formula && !work_out(formula, *x.formula(), 2)) return std::nullopt;
    }
  }
  // What a copied node has by the row: one more column each, after the table's own.
  std::vector<std::int32_t> over(size_of(nodes), -1);
  for (std::uint32_t i = 0; i < size_of(nodes); ++i) {
    const std::int32_t up = nodes->Get(i)->parent();
    if (up >= 0 && up < std::int32_t(i)) over[i] = nodes->Get(std::uint32_t(up))->kind_as_Copies() ? up : over[std::size_t(up)];
    if (over[i] < 0) continue;
    const std::uint32_t table = nodes->Get(std::uint32_t(over[i]))->kind_as_Copies()->table();
    for (std::uint32_t k = 0; k < size_of(nodes->Get(i)->properties()); ++k) {
      const S::Property& p = *nodes->Get(i)->properties()->Get(k);
      const S::ExprRef* e = p.value_as_ExprRef();
      if (!own_of_each_copy(nodes->Get(i)->kind_type(), p.id()) || !e || !e->outputs() || !of_the_row(graph, {e->outputs()->data(), e->outputs()->size()})) continue;
      Held& held = out.tables_.at(table);
      out.own_[{i, p.id()}] = std::uint32_t(held.formulas.size());
      held.kinds.push_back(S::ColumnKind::Number), held.widths.push_back(e->outputs()->size());
      if (!work_out(held.formulas.emplace_back(), *e, 0)) return std::nullopt;
    }
    const S::Surface* worn = nodes->Get(i)->kind_as_Surface();
    if (!worn) continue;
    for (const std::uint32_t v : values_of_the_row(*comp, graph, worn->shader()))
      for (const S::Property* p : *nodes->Get(v)->properties()) {
        if (p->id() != S::PropertyId::ShaderElement || out.own_.count({v, p->id()})) continue;
        const S::ExprRef* e = p->value_as_ExprRef();
        Held& held = out.tables_.at(table);
        out.own_[{v, p->id()}] = std::uint32_t(held.formulas.size());
        held.kinds.push_back(S::ColumnKind::Number), held.widths.push_back(e->outputs()->size());
        if (!work_out(held.formulas.emplace_back(), *e, 0)) return std::nullopt;
      }
  }
  return out;
}

RowSources row_sources(const S::Composition& comp, const Graph& graph, std::uint32_t user, bool worn) {
  const auto& nodes = *comp.nodes();
  RowSources out;
  std::set<std::pair<std::uint32_t, std::uint32_t>> met;
  std::vector<std::span<const std::uint32_t>> todo;  // expressions whose column reads are to be followed
  const auto take = [&](const S::ExprRef* e) {
    if (!e || !e->outputs()) return;
    out.outputs.insert(out.outputs.end(), e->outputs()->begin(), e->outputs()->end());
    todo.push_back({e->outputs()->data(), e->outputs()->size()});
  };
  const auto table = [&](std::uint32_t t) {
    if (std::find(out.tables.begin(), out.tables.end(), t) == out.tables.end()) out.tables.push_back(t);
  };
  const auto column = [&](std::uint32_t t, std::uint32_t c) {
    table(t);
    const S::Table& of = *nodes[t]->kind_as_Table();
    if (c >= size_of(of.columns()) || !met.insert({t, c}).second) return;
    if (of.columns()->Get(c)->source() == S::ColumnSource::Formula) take(of.columns()->Get(c)->formula());
  };
  const S::Copies* copies = nodes[user]->kind_as_Copies();
  if (const S::Surface* worn = nodes[user]->kind_as_Surface()) {  // below a Copies: what its rows tell its shader
    for (std::int32_t up = nodes[user]->parent(); up >= 0; up = nodes[std::uint32_t(up)]->parent())
      if (const S::Copies* over = nodes[std::uint32_t(up)]->kind_as_Copies()) {
        table(over->table());
        break;
      }
    for (const std::uint32_t v : values_of_the_row(comp, graph, worn->shader()))
      for (const S::Property* p : *nodes[v]->properties())
        if (p->id() == S::PropertyId::ShaderElement) take(p->value_as_ExprRef());
  } else if (copies) {
    table(copies->table());
    for (const std::uint32_t k : {copies->place(), copies->turn(), copies->size(), copies->shown(), copies->which()}) column(copies->table(), k);
  } else {
    const S::Lines* lines = nodes[user]->kind_as_Lines();
    const std::uint32_t of = lines ? lines->table() : nodes[user]->kind_as_Density()->cloud()->table();
    table(of);
    const auto named = [&](const auto& columns) {
      for (const std::uint32_t k : columns) column(of, k);
    };
    if (lines) named(line_columns(*lines));
    else named(cloud_columns(*nodes[user]->kind_as_Density()->cloud()));
  }
  std::vector<char> below(copies && worn ? nodes.size() : 0, 0);
  for (std::uint32_t i = user + 1; i < below.size(); ++i) {  // parents precede children
    const std::int32_t up = nodes[i]->parent();
    below[i] = up >= std::int32_t(user) && (std::uint32_t(up) == user || below[std::size_t(up)]);
    if (!below[i]) continue;
    for (std::uint32_t k = 0; k < size_of(nodes[i]->properties()); ++k) {
      const S::Property& p = *nodes[i]->properties()->Get(k);
      const S::ExprRef* e = p.value_as_ExprRef();
      if (own_of_each_copy(nodes[i]->kind_type(), p.id()) && e && e->outputs() && of_the_row(graph, {e->outputs()->data(), e->outputs()->size()})) take(e);
    }
  }
  while (!todo.empty()) {
    const auto outputs = todo.back();
    todo.pop_back();
    for (const std::uint32_t r : column_reads_of(graph, outputs)) {
      const S::ColumnRead& x = *comp.column_reads()->Get(r);
      if (x.component() == kRowItself || x.component() == kRowNumber) table(x.table());
      else column(x.table(), x.column());
    }
  }
  return out;
}

const RowTable* RowTables::table(std::uint32_t node) const {
  const auto found = tables_.find(node);
  return found == tables_.end() ? nullptr : found->second.rows.get();
}

RowTable::Moment RowTables::moment(std::uint32_t node, const Instant& at) const {
  const Held& t = tables_.at(node);
  return at.along.empty() ? t.rows->at(at.flicks) : t.rows->after(at.along[t.nth]);
}

RowPlan::Value::Of RowTables::Held::of(std::uint32_t column) const {
  if (formulas[column]) return RowPlan::Value::Of::Formula;
  if (rows->stored(column)) return RowPlan::Value::Of::Stored;
  throw std::invalid_argument("column " + std::to_string(column) + " is made by a shader, not available to an ordinary row reader");
}

bool RowTables::value(std::uint32_t node, std::uint32_t column, std::uint32_t row, const Instant& at, std::span<double> out) const {
  Working w{at, {}, {}, {}};
  return value(node, column, row, w, out);
}

void RowTables::evaluate(const Program& program, const Instant& at, std::span<double> out) const {
  Working w{at, {}, {}, {}};
  const Values values(*this, w, 0);  // each of its leaves names its row (validate.cpp)
  program.evaluate(Point{.time = FrameGrid::seconds(at.flicks), .params = {}, .reads = at.reads, .columns = &values}, out);
}

bool RowTables::value(std::uint32_t node, std::uint32_t column, std::uint32_t row, Working& w, std::span<double> out) const {
  const Held& t = tables_.at(node);
  const RowTable::Moment m = w.moment(*this, node);
  if (row >= t.rows->rows() || !t.rows->there(row, m)) return false;
  if (t.of(column) == RowPlan::Value::Of::Stored) {
    t.rows->value(column, row, m, out);
    return true;
  }
  const double params[2] = {double(row), double(t.rows->number(row))};
  const Values values(*this, w, row);
  t.formulas[column]->program->evaluate(
      Point{.time = FrameGrid::seconds(w.at.flicks), .params = params, .reads = w.at.reads, .columns = &values}, out);
  if (t.kinds[column] == S::ColumnKind::Turn) {
    const double l = length({out[0], out[1], out[2], out[3]});
    for (std::uint32_t j = 0; j < 4; ++j) out[j] /= l;  // none of length 0: not a number, as any other that is not finite
  }
  return true;
}

void RowTables::values(std::uint32_t node, std::uint32_t column, const Instant& at, std::span<double> out) const {
  Working w{at, {}, {}, {}};
  const std::size_t width = tables_.at(node).widths[column];
  for (std::uint32_t row = 0; row < tables_.at(node).rows->rows(); ++row)
    if (const auto to = out.subspan(row * width, width); !value(node, column, row, w, to)) std::ranges::fill(to, NAN);
}

void RowTables::each(std::uint32_t node, std::span<const std::uint32_t> columns, const Instant& at, const std::function<void(std::uint32_t, std::span<const double>)>& take) const {
  Working w{at, {}, {}, {}};
  const Held& t = tables_.at(node);
  std::vector<double> values;
  for (std::uint32_t row = 0; row < t.rows->rows(); ++row) {
    values.clear();
    bool there = true;
    for (const std::uint32_t c : columns) {
      const std::size_t first = values.size();
      values.resize(first + t.widths[c]);
      there = there && value(node, c, row, w, std::span(values).subspan(first));
    }
    if (there) take(row, values);
  }
}

ir::Hash RowTables::key(std::uint32_t node, std::uint32_t column, const Instant& at) const {
  Working w{at, {}, {}, {}};
  return key(node, column, w);
}

ir::Hash RowTables::key(std::uint32_t node, std::uint32_t column, Working& w) const {
  if (const auto known = w.keys.find({node, column}); known != w.keys.end()) return known->second;
  const Held& t = tables_.at(node);
  if (t.of(column) == RowPlan::Value::Of::Stored) return w.keys[{node, column}] = t.rows->key(column, w.moment(*this, node));
  const Formula& f = *t.formulas[column];
  Preimage p("palladion.table.worked_out");
  p.u32(t.rows->rows()).u32(std::uint32_t(t.kinds[column])).u32(t.widths[column]).hash(f.graph);
  if (f.numbers) p.hash(t.rows->numbers_key());
  std::vector<double> ahead(f.ahead ? f.ahead->output_count() : 0);
  if (f.ahead) f.ahead->evaluate(Point{.time = FrameGrid::seconds(w.at.flicks), .reads = w.at.reads}, ahead);
  for (const Leaf& leaf : f.leaves) {
    p.u32(std::uint32_t(leaf.kind));
    switch (leaf.kind) {
      case Leaf::Kind::Time: p.f64(FrameGrid::seconds(w.at.flicks)); break;
      case Leaf::Kind::Read: p.f64(w.at.reads[leaf.index]); break;
      case Leaf::Kind::Table: p.hash(leaf.hash); break;
      case Leaf::Kind::Ahead: p.f64(ahead[leaf.index]); break;
      case Leaf::Kind::Column: {
        const S::ColumnReadT& r = reads_[leaf.index];
        const RowTable& of = *tables_.at(r.table).rows;
        p.u32(r.component).hash(of.rows_key(w.moment(*this, r.table)));
        if (r.component == kRowNumber) p.hash(of.numbers_key());
        else if (r.component != kRowItself) p.hash(key(r.table, r.column, w));
        break;
      }
    }
  }
  return w.keys[{node, column}] = p.done();
}

ir::Hash RowTables::rows_key(std::uint32_t node, const Instant& at) const { return tables_.at(node).rows->rows_key(moment(node, at)); }

std::uint32_t RowTables::own(std::uint32_t node, S::PropertyId property) const {
  const auto found = own_.find({node, property});
  return found == own_.end() ? kNone : found->second;
}

RowPlan RowTables::plan(std::span<const std::pair<std::uint32_t, std::uint32_t>> wanted, std::uint32_t itself) const {
  using Of = RowPlan::Value::Of;
  RowPlan out;
  std::map<std::array<std::uint32_t, 3>, std::uint32_t> made;  // by what it is of, table and column
  const std::function<std::uint32_t(Of, std::uint32_t, std::uint32_t)> value = [&](Of of, std::uint32_t table, std::uint32_t column) {
    const Held& t = tables_.at(table);
    if (of == Of::Number && t.rows->numbers().empty()) of = Of::Row;
    if (of == Of::Row || of == Of::Number) column = 0;
    const std::array key{std::uint32_t(of), table, column};
    if (const auto known = made.find(key); known != made.end()) return known->second;
    RowPlan::Value v;
    v.of = of, v.table = table, v.column = column, v.rows = t.rows->rows();
    if (of == Of::Stored) v.width = t.widths[column], v.kind = t.kinds[column];
    if (of == Of::Formula) {
      const Formula& f = *t.formulas[column];
      v.width = t.widths[column], v.kind = t.kinds[column], v.outputs = f.outputs, v.ahead = f.ahead;
      auto graph = std::make_shared<Graph>(*f.part);
      const auto use = [&](std::uint32_t made, std::uint32_t component) {
        const RowPlan::Value::Use u{made, component};
        const auto at = std::find(v.uses.begin(), v.uses.end(), u);
        if (at != v.uses.end()) return std::uint32_t(at - v.uses.begin());
        v.uses.push_back(u);
        const RowPlan::Value& read = out.values[made];
        if (read.of == Of::Formula) v.after = std::max(v.after, read.after + 1);
        return std::uint32_t(v.uses.size() - 1);
      };
      for (ExprNode& n : graph->nodes) {
        if (n.op == ExprOp::Param && n.index == 1) {  // the author's number: the row, where it has none
          n.index = 0;
          if (!t.rows->numbers().empty()) n.op = ExprOp::Column, n.index = use(value(Of::Number, table, 0), 0);
        } else if (n.op == ExprOp::Time || n.op == ExprOp::Read) {
          const Leaf& leaf = f.leaves[n.index];
          v.leaves.push_back(leaf.kind == Leaf::Kind::Time ? kNone : leaf.kind == Leaf::Kind::Ahead ? RowPlan::Value::kAhead | leaf.index : leaf.index);
        } else if (n.op == ExprOp::Column) {
          const S::ColumnReadT& r = reads_[f.leaves[n.index].index];
          const bool itself = r.component == kRowItself, number = r.component == kRowNumber;
          const Of kind = itself ? Of::Row : number ? Of::Number : tables_.at(r.table).of(r.column);
          n.index = use(value(kind, r.table, r.column), itself || number ? 0 : r.component);
        }
      }
      std::vector<std::uint8_t> bytes = serialize(*graph);
      for (const std::uint32_t o : v.outputs)
        for (int k = 0; k < 4; ++k) bytes.push_back(std::uint8_t(o >> (8 * k)));
      v.name = ir::blake3(bytes);
      v.graph = std::move(graph);
      if (t.rows->ever_absent()) v.itself = value(Of::Row, table, 0);
    }
    out.values.push_back(std::move(v));
    return made[key] = std::uint32_t(out.values.size() - 1);
  };
  for (const auto& [table, column] : wanted) out.wanted.push_back(value(tables_.at(table).of(column), table, column));
  if (itself != kNone) out.wanted.push_back(value(Of::Row, itself, 0));
  return out;
}

RowAsk RowTables::placing(const S::Copies& c, std::uint32_t children) const {
  RowAsk out;
  out.table = c.table();
  RowAsk::Placing& p = out.placing.emplace();
  p.children = children;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted;
  std::vector<std::uint32_t*> to;
  for (const auto& [column, at] : {std::pair{c.place(), &p.place}, {c.turn(), &p.turn}, {c.size(), &p.size}, {c.shown(), &p.shown}, {c.which(), &p.which}})
    if (column != kNone) wanted.push_back({c.table(), column}), to.push_back(at);
  const RowTable& rows = *tables_.at(c.table()).rows;
  const bool absent = rows.ever_absent();
  if (absent) to.push_back(&p.itself);
  out.plan = plan(wanted, absent ? c.table() : kNone);
  for (std::size_t k = 0; k < to.size(); ++k) *to[k] = out.plan.wanted[k];
  if (p.place != kNone && out.plan.values[p.place].of == RowPlan::Value::Of::Stored) p.origin = rows.origin(c.place());
  return out;
}

RowAsk RowTables::keeping(std::uint32_t table, std::span<const std::uint32_t> columns, std::uint32_t place) const {
  RowAsk out;
  out.table = table;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> wanted;
  for (const std::uint32_t c : columns) wanted.push_back({table, c});
  out.plan = plan(wanted);
  if (place != kNone && out.plan.values[out.plan.wanted[place]].of == RowPlan::Value::Of::Stored)
    if (const auto& from = tables_.at(table).rows->origin(columns[place]); from != std::array<double, 3>{}) out.counted = place, out.origin = from;
  return out;
}

RowTable::Moment RowWork::moment(std::uint32_t step, std::uint32_t table) const {
  return moments[step * of.size() + std::size_t(std::find(of.begin(), of.end(), table) - of.begin())];
}

RowWork RowTables::work(std::shared_ptr<const RowTables> tables, std::shared_ptr<const RowAsk> ask, std::span<const Instant> steps) {
  RowWorking out(std::move(tables), std::move(ask));
  for (const Instant& at : steps) out.step(at);
  return out.done();
}

RowWorking::RowWorking(std::shared_ptr<const RowTables> tables, std::shared_ptr<const RowAsk> ask) {
  for (const RowPlan::Value& v : ask->plan.values)
    if (std::find(made_.of.begin(), made_.of.end(), v.table) == made_.of.end()) made_.of.push_back(v.table);
  made_.ask = std::move(ask), made_.tables = std::move(tables);
}

void RowWorking::step(const RowTables::Instant& at) {
  const RowPlan& plan = made_.ask->plan;
  RowTables::Working w{at, {}, {}, {}};
  Preimage p("palladion.rows.step");
  for (const std::uint32_t v : plan.wanted) {
    const RowPlan::Value& x = plan.values[v];
    p.hash(x.of == RowPlan::Value::Of::Row ? made_.tables->rows_key(x.table, at) : made_.tables->key(x.table, x.column, w));
    // Where a row is not there it has no value, of constants and of a formula too, whose keys do not say which there are.
    const RowTable& rows = *made_.tables->table(x.table);
    if (rows.ever_absent() && (x.of == RowPlan::Value::Of::Formula || (x.of == RowPlan::Value::Of::Stored && !rows.sampled(x.column))))
      p.hash(rows.rows_key(w.moment(*made_.tables, x.table)));
  }
  keys_.push_back(p.done());
  for (const std::uint32_t t : made_.of) made_.moments.push_back(made_.tables->moment(t, at));
  std::vector<double> ahead;
  for (const RowPlan::Value& v : plan.values) {
    ahead.resize(v.ahead ? v.ahead->output_count() : 0);
    if (v.ahead) v.ahead->evaluate(Point{.time = FrameGrid::seconds(at.flicks), .reads = at.reads}, ahead);
    for (const std::uint32_t leaf : v.leaves)
      made_.leaves.push_back(float(leaf == kNone ? FrameGrid::seconds(at.flicks) : leaf & RowPlan::Value::kAhead ? ahead[leaf & ~RowPlan::Value::kAhead] : at.reads[leaf]));
  }
}

RowWork RowWorking::done() {
  const RowPlan& plan = made_.ask->plan;
  const std::size_t steps = keys_.size();
  const bool held = std::all_of(keys_.begin(), keys_.end(), [&](const ir::Hash& k) { return k == keys_[0]; });
  made_.steps = held ? 1 : std::uint32_t(steps);
  if (held && steps > 1) made_.moments.resize(made_.of.size()), made_.leaves.resize(made_.leaves.size() / steps);
  Preimage whole("palladion.rows");
  whole.u32(made_.steps).u32(std::uint32_t(plan.wanted.size()));
  if (const auto& p = made_.ask->placing) {
    const auto place = [&](std::uint32_t v) { whole.u32(v == kNone ? kNone : std::uint32_t(std::find(plan.wanted.begin(), plan.wanted.end(), v) - plan.wanted.begin())); };
    for (const std::uint32_t v : {p->place, p->turn, p->size, p->shown, p->which, p->itself}) place(v);
    whole.u32(p->children);
    for (const double x : p->origin) whole.f64(x);  // what its places are counted from
  }
  if (made_.ask->counted != kNone) whole.u32(made_.ask->counted);  // whose key says from where
  for (std::uint32_t s = 0; s < made_.steps; ++s) whole.hash(keys_[s]);
  // With nothing wanted no key says which rows these are, and their number lays out the result.
  if (plan.wanted.empty()) whole.u32(made_.tables->table(made_.ask->table)->rows());
  made_.hash = whole.done();
  return std::move(made_);
}

}  // namespace palladion::eval
