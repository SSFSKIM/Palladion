// The place at rest and the paints of a field and of a form (description.h Rest, FieldUse, FormUse), with their hashes.
#pragma once
#include "palladion/scene/description.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene {

inline constexpr std::string_view kRestNetDomain = "palladion.scene.rest-net.v1";
inline constexpr std::string_view kRestDomain = "palladion.scene.rest.v1";
inline constexpr std::string_view kFieldDomain = "palladion.scene.field.v1";
inline constexpr std::string_view kFormDomain = "palladion.scene.form.v1";
inline constexpr std::string_view kFormUseDomain = "palladion.scene.form-use.v1";
inline constexpr std::string_view kShaderUseDomain = "palladion.scene.shader-use.v1";
inline constexpr std::string_view kEdgeDomain = "palladion.scene.edge.v1";
inline constexpr std::string_view kGrainDomain = "palladion.scene.grain.v1";

Hash rest_net_hash(const RestNet& n, Bytes* preimage = nullptr);
Hash rest_hash(const Rest& r, Bytes* preimage = nullptr);
Hash field_hash(const FieldUse& f, Bytes* preimage = nullptr);
Hash form_hash(const Form& f, Bytes* preimage = nullptr);
Hash wide_room_hash(const WideRoom& room);
Hash form_use_hash(const FormUse& f, Bytes* preimage = nullptr);
Hash shader_use_hash(const ShaderUse& u, Bytes* preimage = nullptr);
Hash edge_hash(const EdgeUse& e, Bytes* preimage = nullptr);
Hash grain_hash(const Grain& g, Bytes* preimage = nullptr);  // zero for none

std::shared_ptr<const RestNet> make_rest_net(std::vector<Vec2> places, std::vector<std::uint32_t> triangles);
/// `corners`: as many as the net has, finite or not.
std::shared_ptr<const Rest> make_rest(std::shared_ptr<const RestNet> net, std::vector<Vec2> corners, const Affine2d& place = {1, 0, 0, 1, 0, 0});
/// Without the sets of weight 0.
std::shared_ptr<const FieldUse> make_field(FieldUse field);
/// Without the pieces of a radius below 0.
std::shared_ptr<const Form> make_form(double melt, std::vector<FormPiece> pieces);
std::shared_ptr<const FormUse> make_form_use(FormUse form);
std::shared_ptr<const ShaderUse> make_shader_use(ShaderUse use);
/// `d` painted with the surface under its form alone.
Draw2 surface_draw(const FormSurface& surface, Draw2 d);
/// A grain with its hash, none without a strength.
Grain make_grain(Grain grain);
/// An edge with its hash, whose grain has its own.
std::shared_ptr<const EdgeUse> make_edge(EdgeUse edge);

}  // namespace palladion::scene
