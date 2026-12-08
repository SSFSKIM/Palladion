// Checks whose cost is out of proportion to the work they check, run where a defect
// is to be found rather than in every frame: the producer's full snapshot check
// (snapshot.h) and the canonical encoding plan against the reflective encoder
// (hash.h). On in debug and sanitizer builds, and in any build when the process
// runs with PALLADION_SELF_CHECK=1; a test may set it either way.
#pragma once

namespace palladion::ir {

bool self_check();
void set_self_check(bool on);

}  // namespace palladion::ir
