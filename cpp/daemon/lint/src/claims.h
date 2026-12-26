// What a film presents as true and on what grounds (package.fbs Claim), as the storyboard lists it.
#pragma once
#include <string>
#include <vector>

#include "elements.h"
#include "ink.h"
#include "speech.h"

namespace palladion::daemon::lint {

/// By node, whether it, or something it holds, is drawn in the frame at that instant. A morph on screen shows what it
/// comes from and what it becomes.
std::vector<char> drawn_nodes(const Elements& e, const eval::EvaluatedScene& s, Ink& ink);

/// The storyboard's section of the claims, by what shows them: those with an open one first, then as they are first seen;
/// and below them the figures, spoken and shown, the pictures and the rows that no claim is about. `drawn`: drawn_nodes
/// of each cell. Empty for a package without claims.
std::string claims_listed(const Elements& e, const schema::Composition& c, const std::vector<std::vector<char>>& drawn,
                          const Speech& speech);

}  // namespace palladion::daemon::lint
