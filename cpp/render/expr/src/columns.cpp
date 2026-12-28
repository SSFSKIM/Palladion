#include "palladion/render/expr/columns.h"

#include <bit>
#include <map>
#include <utility>

namespace palladion::render::expr {

std::vector<std::uint32_t> samples_of(const Column& c) {
  const eval::SampledTable& t = *c.table;
  std::vector<std::uint32_t> out;
  const bool curve = t.between == schema::SamplesBetween::Curve;
  out.reserve(t.count() * (curve ? 2u : 1u));
  for (std::uint32_t i = 0; i < t.count(); ++i) {
    out.push_back(std::bit_cast<std::uint32_t>(float(t.values[std::size_t(i) * t.dims + c.component])));
    if (curve) out.push_back(std::bit_cast<std::uint32_t>(float(t.slope(i, c.component))));
  }
  return out;
}

void put_headers(std::vector<std::uint32_t>& aux, const Lowered& l) {
  for (const Column& c : l.columns) {
    const eval::SampledTable& t = *c.table;
    const double scale = double(t.count() - 1) / (t.domain_max - t.domain_min);
    aux.insert(aux.end(), {0, t.count() | (std::uint32_t(t.between) << 29), std::bit_cast<std::uint32_t>(static_cast<float>(t.domain_min)),
                           std::bit_cast<std::uint32_t>(static_cast<float>(scale))});
  }
}

std::vector<std::uint32_t> constant_words(const Lowered& l) {
  std::vector<std::uint32_t> out;
  out.reserve(l.constants.size() + kColumnHeader * l.columns.size());
  for (float c : l.constants) out.push_back(std::bit_cast<std::uint32_t>(c));
  put_headers(out, l);
  return out;
}

void put_samples(std::vector<std::uint32_t>& aux, std::uint32_t headers, const Lowered& l) {
  std::map<std::pair<const eval::SampledTable*, std::uint32_t>, std::uint32_t> placed;
  for (std::size_t k = 0; k < l.columns.size(); ++k) {
    const Column& c = l.columns[k];
    const auto [at, first] = placed.try_emplace({c.table.get(), c.component}, std::uint32_t(aux.size()));
    if (first) {
      const std::vector<std::uint32_t> samples = samples_of(c);
      aux.insert(aux.end(), samples.begin(), samples.end());
    }
    aux[headers + kColumnHeader * k] = at->second;
  }
}

}  // namespace palladion::render::expr
