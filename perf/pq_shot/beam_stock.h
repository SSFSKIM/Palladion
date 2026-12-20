#pragma once
#include "palladion/render/tier0/resolve.h"
#include <functional>

namespace pqbeam {
using Borrow=std::function<void(unsigned,const palladion::render::tier0::DisplayList&,
                                const palladion::render::tier0::Overlay&)>;
void stock_pair(int first,const Borrow& borrow);
} // namespace pqbeam
