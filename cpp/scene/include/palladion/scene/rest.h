// The place at rest and the paint of a field (description.h Rest, FieldUse), with their hashes.
#pragma once
#include "palladion/scene/description.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene {

inline constexpr std::string_view kRestNetDomain = "palladion.scene.rest-net.v1";
inline constexpr std::string_view kRestDomain = "palladion.scene.rest.v1";
inline constexpr std::string_view kFieldDomain = "palladion.scene.field.v1";

Hash rest_net_hash(const RestNet& n, Bytes* preimage = nullptr);
Hash rest_hash(const Rest& r, Bytes* preimage = nullptr);
Hash field_hash(const FieldUse& f, Bytes* preimage = nullptr);

std::shared_ptr<const RestNet> make_rest_net(std::vector<Vec2> places, std::vector<std::uint32_t> triangles);
/// `corners`: as many as the net has, finite or not.
std::shared_ptr<const Rest> make_rest(std::shared_ptr<const RestNet> net, std::vector<Vec2> corners, const Affine2d& place = {1, 0, 0, 1, 0, 0});
/// Without the sets of weight 0.
std::shared_ptr<const FieldUse> make_field(FieldUse field);

}  // namespace palladion::scene
