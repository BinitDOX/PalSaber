#include <cmath>
#include <string>

#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"
#include "Core/FinallyBeat.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/MenuLaser.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
class FinallyBeatIntention : public Intention {
 public:
  char const* Id() const override { return "finally-beat"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || MenuLaser::ModalOpen()) return 0;
    if (Confetti::Waiting(15) != Confetti::Moment::None) return 0;
    auto p = FinallyBeat::Pending();
    if (!p) return 0;
    if (w.lastResult != World::Result::Cleared || w.sinceSongEnded < 1.2f || w.sinceSongEnded > 45) return 0;
    return 4.5f;
  }
  void Begin(Actor& a) override {
    t = 0, said = false, popped = false;
    m = FinallyBeat::Pending();
    if (!m) return;
    FinallyBeat::Took();
    stands = a.Now().posture == Posture::Standing;
    pop = Rng::Chance(m->fails >= 6 ? 0.6f : 0.35f);
    a.LookAtPlayer(5);
    a.Face(Expression::Surprised, 0.9f, 0.6f);
    step = "cleared after fails";
  }
  Status Tick(Actor& a, float dt) override {
    if (!m || a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (t > 0.55f && !said) {
      said = true;
      std::string line = FinallyBeat::Line(Rng::RangeInt(0, 2));
      a.SayVoiced(line, line);
      a.Face(Expression::Joy, 1.0f, 3.5f);
      a.FaceMicro(MicroKind::BrowFlash);
      if (stands && a.HasAnim("Cheer_Fist")) a.Once("Cheer_Fist", 0.2f);
    }
    if (said && t < 2.6f) a.HeadTilt(-7 * std::abs(std::sin((t - 0.55f) * 7)), 0, 0.12f);
    if (said && pop && !popped && t > 2.7f) popped = true, Confetti::Happened(Confetti::Moment::Milestone);
    return t < 3.8f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 20; }
  bool Interruptible() const override { return said; }
  LeaveIt ForYou(Actor const&) const override { return said ? LeaveIt::Now : LeaveIt::Soon; }

 private:
  std::optional<FinallyBeat::Moment> m;
  float t = 0;
  bool said = false, popped = false, pop = false, stands = true;
};
PALSABER_INTENTION(FinallyBeatIntention);
}
}
