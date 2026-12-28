// What a solver lets another do with it that works on the same card in the same small steps (together.cpp). By itself each goes
// its own way, by Solver's door; what the two ways have in common is behind these.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

#include "../cloth/card.h"
#include "palladion/sim/cloth.h"
#include "palladion/sim/stiff.h"

namespace palladion::sim {

class Partner : public Solver {
 public:
  using Of = std::function<std::uint64_t(std::uint64_t bytes)>;  // takes so many bytes of the state, and says from where on
  /// Its places in the state: once for all that a step which is begun anew goes back to, and once for the rest.
  virtual void lay(const Of& of, bool kept) = 0;
  virtual Card::Sizes sizes() const = 0;  // but for `state` and `kept`
  virtual void sit(Card* card) = 0;       // where it works from now on
  virtual const Bytes& constant() const = 0;
  virtual void write_record(std::span<std::byte> to, const Card::Places& p) const = 0;

  virtual void take(std::span<const std::uint8_t> given) = 0;  // what the step that comes is given
  virtual void undo(bool all) = 0;  // the card has brought back what it had as the step began: and the rest of it, but how it is cut only with `all`
  /// The step is `periods` long, each of `subs` small steps. And its counts begin.
  virtual void cut(std::uint32_t periods, std::uint32_t subs) = 0;
  virtual void open(std::uint32_t period) = 0;                      // who may meet whom in it
  virtual void touch(std::uint32_t period, std::uint32_t sub) = 0;  // how they push: all partners', and then
  virtual void move(std::uint32_t period, std::uint32_t sub) = 0;   // how they go
  virtual void close(std::uint32_t period) = 0;
  /// Whether to leave off: asked where there is no more than a submission to wait for since it was last asked.
  virtual bool leave(const Stop& stop) = 0;
  struct Verdict {
    bool longer = false;   // a list ran over
    bool shorter = false;  // periods were too long,
    bool finer = false;    // or small steps
    bool again = false;    // more is to be looked for, and it knows for what
    bool good() const { return !longer && !shorter && !finer && !again; }
  };
  /// Of the step that was gone. Throws where there is no state any more; but not if the step is to be begun anew in any case (`anew`).
  virtual Verdict told(bool anew) = 0;
  /// Whether its lists have to be longer before such a state is brought in; from then on they are.
  virtual bool longer_for(std::span<const std::uint8_t> kept) = 0;
  virtual void lengthen() = 0;  // the lists that ran over
  virtual std::uint32_t small() const = 0;  // small steps in the step that comes, at least
  virtual void went() = 0;      // the step is done
};

class ClothPartner : public Partner {
 public:
  virtual std::uint32_t periods() const = 0;  // of the step that comes, by how the last ones went
  virtual void halved() = 0;                  // half as long
  virtual bool first(const Stop& stop) = 0;   // once a step, after `cut`. False: `stop` was true
  virtual double straight() const = 0;        // metres that a body may leave its straight way in a period
  virtual void waits(bool on) = 0;            // whether the stiff bodies only stand there
};
/// A stiff body at a moment, by its middle, in the run's space.
struct StiffNow {
  std::array<double, 3> at{}, v{}, w{};      // where its middle is, how fast that goes, how fast it turns
  std::array<double, 4> turn{1, 0, 0, 0};    // how its shape's own space is turned, w x y z
  std::array<double, 9> whirl{};             // what a twist does to its spin, by rows; 0: nothing does
  double light = 0;                          // one by its mass; 0: nothing moves it
  std::array<double, 3> middle{};            // in its shape's own space, as large as it is
};
class StiffPartner : public Partner {
 public:
  virtual void lasts(double seconds) = 0;       // the steps that come are so long
  virtual std::vector<StiffNow> now() = 0;
  virtual void halved() = 0;                                    // small steps from now on
  virtual void stand(std::span<const std::uint8_t> given) = 0;  // where each is as such a step begins, for a cloth that comes to lie among them
};

inline std::uint64_t whole_bytes(std::uint64_t at) { return (at + 255) / 256 * 256; }
/// Of such a plan. The bodies' record lies behind the cloth's, from whole_bytes of its size on. `grow`: both need new room on a new card.
std::unique_ptr<ClothPartner> cloth_partner(const Plan& plan, gpu::Device& d, std::function<void()> grow);
std::unique_ptr<StiffPartner> stiff_partner(const Plan& plan, gpu::Device& d, double straight, std::function<void()> grow);
double cloth_straight(const Plan& plan);
/// cloth_plan of a cloth whose pins and bodies may be stiff bodies: of a run that has them.
std::unique_ptr<Plan> cloth_beside(Cloth cloth, std::function<ClothGiven(std::uint32_t)> given, std::function<ClothPoints(std::uint32_t, const ir::Hash&)> points);

/// What a step of stiff bodies is given, as bytes and back.
Bytes stiff_bytes(const StiffGiven& given);
StiffGiven stiff_told(std::span<const std::uint8_t> bytes);
/// What a step is given in which all stand as the story begins with them, those too that are on their way then.
Bytes stiff_standing(const Plan& plan);
/// Places of a stiff body's own space as its solver has them: from its middle, along its main axes, as large as it is.
std::vector<std::array<float, 3>> stiff_places(const Plan& plan, std::uint32_t body, std::vector<std::array<float, 3>> places);

}  // namespace palladion::sim
