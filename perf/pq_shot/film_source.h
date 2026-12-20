#pragma once
#include "transmission.h"
#include "palladion/render/tier0/display_list.h"
#include <functional>

namespace pqfilm {
// Legacy mass is for cross-checking only. Never pass it to the
// arrangement or reducer. The display list is borrowed for this pose.
using Visit=std::function<void(unsigned,const palladion::render::tier0::DisplayList&,
                               const std::vector<double>&)>;
void source(int first,std::vector<Site>& sites,const Visit& visit);
} // namespace pqfilm
