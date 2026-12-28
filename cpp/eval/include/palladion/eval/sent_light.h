// The light that a scene's surfaces send on, measured when its package is built: rays from what the camera sees gather, over
// every bounce, how much of each lamp's, of the sky's and of what shines by itself comes back from things there.
//
// What a frame shades by is a few places in the world, each with five numbers a colour: what a surface that faces `n` there
// gets is x + yzw . n, and between the places it is the nearer ones' most (sent_weight). The numbers are for each light by
// itself and for one unit of it, so a lamp that dims or changes its colour needs no measuring again; what moves does, at a few
// moments, and between two of them the numbers go over evenly.
//
// That is for a surface that is wholly open. The fifth number is what a hollow lacks of it, times what it doesn't keep of light
// that is even (lifted): how dark hollows are is measured too, as places in one already are in its shade.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/surface_answers.h"
#include "palladion/ir/blobs.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"
#include "palladion/eval/time.h"
#include "palladion/eval/watch.h"

namespace palladion::eval {

struct SentLight {
  /// What a column of numbers is for one unit of.
  enum class Of : std::uint8_t {
    Lamp,                       // `node`: a sun's lux, a panel's lumens, of each colour
    Overhead, Horizon, Ground,  // what the skies and environments have there together
    Glow,                       // what shines by itself, but for each Shine, as it does at the moment
    Even,                       // light that comes evenly from far off, of which this counts what arrives too
    Shine,                      // `node`: a surface whose emission changes, for each unit of it
    Around,                     // the fills: what arrives of them where the way is open, and where a thing shuts it as much in its colour
    GlowOn,                     // where an automatic fill isn't 1: what surfaces send on of Glow, which then holds what comes straight
    ShineOn,                    // and of a Shine
    GlowStraight,               // what comes straight of those in the package's glows (glows.h), which Glow then leaves out
    ShineStraight,              // and of a Shine
  };
  struct Light {
    Of of = Of::Glow;
    std::uint32_t node = 0;
    bool operator==(const Light&) const = default;
  };
  static constexpr std::size_t kNumbers = 5;
  using Place = std::array<std::array<float, kNumbers>, 3>;  // for red, green and blue

  std::vector<std::array<double, 3>> places;  // in the world
  std::vector<float> reaches;                 // how far each of them does, about
  double near = 1.2;                          // within which what stands near a surface keeps some of it off, in the world's units
  std::vector<Light> lights;
  std::vector<std::int64_t> frames;  // the moments, ascending
  std::vector<Place> numbers;        // by moment, then light, then place
  /// Of all that moves from a moment to the next, how much has by the start of each frame from the first moment on, 0 to 1: where
  /// nothing moves the numbers keep still, and what moves at once takes them along at once.
  std::vector<float> gone;
  std::vector<std::int64_t> jumps;  // the scene's (watch.h)

  /// The moments between which a time lies, and how far on it is from the first to the next: by how much has moved.
  struct Between {
    std::size_t one = 0, next = 0;
    double share = 0;
  };
  Between between(const FrameGrid& grid, std::int64_t time) const;

  const Place& at(std::size_t moment, std::size_t light, std::size_t place) const { return numbers[(moment * lights.size() + light) * places.size() + place]; }
};

class KeptSentLight;  // sent_light_kept.h
class OpensShaderSays;  // shader_says.h

struct SentLightOptions {
  KeptSentLight* kept = nullptr;  // asked first, and told: the result is the same one
  unsigned threads = 0;
  /// Who answers for the surfaces that wear a shader. Without one, and where it has no answer, each is its BaseColor, all over and matte.
  OpenSurfaceAnswers answers = {};
  const ir::Blobs* blobs = nullptr;  // where the points of a SampledMesh are; without them, or where one is missing, such a body is left out
  const OpensShaderSays* says = nullptr;  // without it what a shader draws sends light back as its stand-in does, without its colour
  std::uint32_t most_places = 64;
  std::uint32_t most_moments = 24;
  std::uint32_t still = 16384, moving = 2048, rays = 16;  // the points of a scene that keeps still, those of each moment of another, and the rays of a point
  std::uint32_t check = 0;                               // rays of each of a few thousand other points, by which `times->against` is found
  /// Seconds that each part took, for who times a build.
  struct Times {
    double gathered = 0, asked = 0, traced = 0, fitted = 0;
    bool kept = false;  // it was found, and nothing measured
    std::uint32_t triangles = 0, points = 0, moments = 0;
    std::uint32_t answers = 0;    // points that shaders were asked at,
    std::uint64_t steps = 0;      // and the steps it took (SurfaceAnswer)
    double middle = 0;            // of the ways from a surface to what is there, the middle one
    std::vector<double> nears;    // what is missing with 16 places, by the shares of that which `near` was tried at
    std::vector<double> lacked;   // about how many codes of 255 are missing with 1, 4, 16, ... places, the rays' own chance with them
    std::vector<double> against;  // and with `check` of each moment by itself, with nearly none of that
  }* times = nullptr;
};

/// Whether node `i` is an automatic fill of 0 at every moment, which says that surfaces send nothing on, and is no light itself.
bool fill_of_none(const schema::ScenePackage& package, std::uint32_t i);
/// Whether a package asks for it: one with an automatic fill but of 0, or a sky or an environment that casts shadows beside none of 0; or with a surface that
/// shines, or a body that is cut open and shines inside, where some lamp casts shadows too or no light is stated at all. Where every light stated throws no shadow, what shines is
/// only seen: what is measured is kept off by things, and a little glow would darken the light from all round of the whole scene, and
/// have it drawn for the price of that.
bool wants_sent_light(const schema::ScenePackage& package);
/// Or may, by a surface whose shader gives light of its own: what that says is asked for then, and none is measured where it gives none.
bool may_want_sent_light(const schema::ScenePackage& package);
/// Of one with a surface that shines, whether that lights others at all, by the same rule (glows.h).
bool lets_glows_light(const schema::ScenePackage& package);
/// Of one that was wanted because a shader might say a light: whether none did, so that the scene is as one that wants none.
bool sends_nothing(const schema::ScenePackage& package, const SentLight& light);
/// The first surface that shines and would light others, in a package that isn't measured for its lights throw no shadows.
std::optional<std::uint32_t> glow_that_lights_nothing(const schema::ScenePackage& package);
/// Of a package with its other bakes. No places where the camera sees nothing that is lit.
std::optional<SentLight> bake_sent_light(const ir::Container& package, ir::Diagnostics& diagnostics, const SentLightOptions& options = {});

/// The one that a built package holds; null where it has none. An error where it is not one that a build writes.
std::shared_ptr<const SentLight> held_sent_light(const ir::Container& package, std::string& error);

}  // namespace palladion::eval
