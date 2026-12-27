// What makes the columns a line reads. The frame describes the small inputs only; the graph supplies
// the posed points from the same products as the surface, and the projection of the actual (possibly cropped) view.
#pragma once
#include "palladion/scene/row_maps.h"

namespace palladion::scene {

struct MadeRows {
  struct Column {
    std::uint32_t width = 0;
    std::array<float, 4> least{}, greatest{};
  };
  struct Points {
    std::uint32_t draw = 0;  // link only, not identity; in the Scene3 that holds these rows
    bool reordered = false;
  };
  struct Step {
    std::shared_ptr<const ShaderCall> call;
    std::vector<RowMap> maps;            // per Points field in Params order
    std::array<double, 16> frame{};      // for an Eye alone
  };

  std::vector<Column> columns;            // in Row order
  std::vector<Points> points;
  std::vector<Step> steps;                // one if held
  std::uint32_t rows = 0;
  bool eye = false;
  Hash hash;                             // bindings into this scene; the graph substitutes the actual poses and eye
};

}  // namespace palladion::scene
