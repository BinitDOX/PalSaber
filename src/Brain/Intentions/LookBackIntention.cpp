#include <algorithm>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/ReunionPose.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
class LookBackIntention : public Intention {
 public:
  char const* Id() const override { return "look-back"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || MenuLaser::ModalOpen() || MenuLaser::PointersTaken())
      return 0;
    if (w.watchedFor < 0.9f || !a.FacesPlayer()) return 0;
    return 2.4f;
  }
  void Begin(Actor& a) override {
    t = 0, away = 0;
    a.LookAtPlayer(3);
    bool shy = Rng::Chance(CurrentPersonality().shyness * 0.6f);
    a.Face(shy ? Expression::Shy : Expression::Joy, shy ? 0.45f : 0.55f, 2.5f);
    float roll = Rng::Range(0, 1);
    char const* how = "a smile";
    if (a.Now().posture == Posture::Standing && !a.Moving() && !HandProps::HandsBusy() && roll < 0.3f) ReunionPose::Wave(Rng::Range(1.0f, 1.6f)), how = "a short wave";
    else if (roll < 0.55f) a.HeadTilt(-7, Rng::Jitter(5), 0.8f), how = "a nod";
    step = "looking at player";
  }
  Status Tick(Actor& a, float dt) override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu) return Status::Done;
    t += dt;
    away = w.beingWatched ? 0 : away + dt;
    if (away > 2.2f || t > 45) return Status::Done;
    if (w.beingWatched) a.LookAtPlayer(1.2f);
    return Status::Running;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 12; }

 private:
  float t = 0, away = 0;
};
PALSABER_INTENTION(LookBackIntention);
}
}
