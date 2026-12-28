// The quality of clear solids that the next frames of cpp/render/sky/tests/frames.h are made by.
#pragma once
#include <string>

namespace palladion::render::clear::test {

/// `quality`: clear_group's; `exact`: so many ways a pixel in its place; `thrown`: thrown_group's; `passed`: sheets::passed_group's. The preset's own where empty.
void ask(const std::string& quality, const std::string& exact = {}, const std::string& thrown = {}, const std::string& passed = {});

}  // namespace palladion::render::clear::test
