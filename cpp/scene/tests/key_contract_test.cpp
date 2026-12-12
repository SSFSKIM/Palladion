// The key's contract (pld_scene_key_contract) with N1's key, sections_digest. N3 links the same
// library into its own test with its graph's hash.
#include "palladion/scene/testing/key_contract.h"

namespace {

[[maybe_unused]] const bool registered =
    (palladion::scene::testing::register_key_contract(
         "SectionsDigest", [](const palladion::scene::FrameDescription& d) { return palladion::scene::sections_digest(d); }),
     true);

}  // namespace
