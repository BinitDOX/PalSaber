#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/HumShare.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Remind.hpp"
#include "Core/Milestones.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/MenuLaser.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
class MilestoneIntention : public Intention {
 public:
  char const* Id() const override { return "milestone"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || MenuLaser::ModalOpen()) return 0;
    if (!Milestones::Ready() || Confetti::Waiting(15) != Confetti::Moment::None) return 0;
    double clock = HumShare::Clock();
    if (clock - checkedAt > 3) checkedAt = clock, due = Milestones::Due();
    if (!due) return 0;
    if (due->kind == Milestones::Kind::Days) {
      double since = Remind::SinceGreeted();
      if (since > 3 && since < 120) return 3;
      return w.sinceLookedAt < 3 ? 1.5f : 0;
    }
    if (w.sinceSongEnded > 2 && w.sinceSongEnded < 90) return 3;
    return w.sinceLookedAt < 3 ? 1.5f : 0;
  }
  void Begin(Actor& a) override {
    t = 0, said = false, popped = false;
    m = Milestones::Due();
    if (!m) return;
    stands = a.Now().posture == Posture::Standing;
    a.LookAtPlayer(4.5f);
    a.Face(Expression::Surprised, 0.85f, 0.7f);
    step = "milestone";
  }
  Status Tick(Actor& a, float dt) override {
    if (!m || a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (t > 0.7f && !said) {
      said = true;
      Milestones::Celebrated(*m);
      a.SayVoiced(m->line, m->line);
      a.Face(Expression::Joy, 1.0f, 3.2f);
      if (stands && a.HasAnim("Cheer_Fist") && (m->big || Rng::Chance(0.6f))) a.Once("Cheer_Fist", 0.2f);
    }
    if (said && !stands && t < 2.4f) a.HeadTilt(-6 * std::sin((t - 0.7f) * 9), 0, 0.15f);
    if (said && m->big && !popped && t > 2.6f) {
      popped = true;
      Popper();
    }
    return t < 3.6f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 30; }
  bool Interruptible() const override { return said; }
  LeaveIt ForYou(Actor const&) const override { return said ? LeaveIt::Now : LeaveIt::Soon; }

 private:
  static void Popper() { Confetti::Happened(Confetti::Moment::Milestone); }
  mutable double checkedAt = -1e9;
  mutable std::optional<Milestones::Milestone> due;
  std::optional<Milestones::Milestone> m;
  float t = 0;
  bool said = false, popped = false, stands = true;
};
PALSABER_INTENTION(MilestoneIntention);
}
}
