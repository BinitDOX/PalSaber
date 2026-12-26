#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Npc/Catch.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

constexpr float kNear = 1.3f, kFar = 2.6f, kBest = 1.9f;

class PlayCatch : public Intention {
 public:
  char const* Id() const override { return "play-catch"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.musicPlaying || a.Lying() || Catch::Cross()) return 0;
    if (w.sinceLookedAt > 40 || w.sinceSongEnded < 15) return 0;
    auto const& m = a.Feel();
    if (m.energy < 0.3f || m.valence < 0.35f) return 0;
    return (-0.1f + 0.45f * m.boredom + 0.25f * m.arousal + 0.15f * m.mischief + 0.15f * m.affection) * (1 - 0.6f * Tiredness(m.energy));
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return !Catch::Playing() || (herIdea && !Catch::YouPlay()) ? LeaveIt::Now : LeaveIt::Busy; }
  float Cooldown() const override { return cooldown; }

  void Begin(Actor& a) override {
    walker = dynamic_cast<SaberPlayDriver::Walker*>(&a);
    herIdea = !Catch::Playing(), refusedBefore = Catch::Refusals();
    missed = Catch::TakeInvite() && herIdea;
    if (missed) return;
    if (herIdea) ((void)0);
    tries = 0;
    placed = started = fetching = false;
    if (!herIdea) {
      a.LookAtPlayer(2);
      a.Face(Expression::Joy, 0.8f, 2.5f);
      static char const* const lines[] = {"ooh, a ball!", "catch? yeah!", "ready~!"};
      a.Say(lines[Rng::RangeInt(0, 2)]);
      start = true;
      Catch::Joins(false);
    }
    step = "getting ready for a game of catch";
  }

  Status Tick(Actor& a, float dt) override {
    if (missed) return Status::Done;
    if (a.Moving()) return Status::Running;
    if (a.Now().posture == Posture::Seated) {
      if (tries++ > 3) return Status::Done;
      a.StandUp();
      return Status::Running;
    }
    if (started && Catch::Over()) return Status::Done;
    if (start) started = true, start = false;
    V3 ball;
    if (Catch::Fetch(ball)) {
      V3 here = flat(a.Position()), to = flat(sub(ball, here));
      if (len(to) > 0.5f && fetchTries++ < 3) {
        V3 spot = sub(flat(ball), mul(norm(to), 0.33f));
        V3 you = flat(a.PlayerHead()), d = sub(spot, here);
        float k = dot(d, d) > 1e-4f ? clamp01(dot(sub(you, here), d) / dot(d, d)) : 0;
        float yaw = std::atan2(to.x, to.z) * RAD;
        if (len(sub(you, add(here, mul(d, k)))) > 0.55f) a.WalkStraightTo(spot, yaw, 1.0f);
        else a.WalkTo(spot, yaw);
        step = "fetching the ball";
      } else {
        Catch::PickUp();
        fetching = true;
        fetchTries = 0;
        step = "picking the ball up";
      }
      return Status::Running;
    }
    fetchTries = 0;
    if (!placed || fetching) {
      if (fetching && (pickedFor += dt) < 1.75f) return Status::Running;
      pickedFor = 0;
      placed = true, fetching = false;
      if (Stand(a)) return Status::Running;
    }
    if (herIdea && !started) {
      started = true;
      Catch::Joins(true);
    }
    step = "playing catch";
    float d = len(flat(sub(a.Position(), a.PlayerHead())));
    if ((d < 0.9f || d > 3.4f) && !Catch::ArmBusy()) Stand(a);
    return Status::Running;
  }

  void End(Actor& a) override {
    if (missed) return;
    if (Catch::GaveWay()) {
      cooldown = Rng::Range(420, 780);
    } else if (herIdea && !started) {
      cooldown = 60;
    } else if (int no = Catch::Refusals(); herIdea && no > refusedBefore) {
      cooldown = std::min(3600.0f, 900.0f * no);
    } else {
      cooldown = Rng::Range(420, 780);
    }
    Catch::Leaves();
    a.Feel().On(Feel::CatchGame, CurrentPersonality().mood);
  }

 private:
  bool Stand(Actor& a) {
    V3 you = flat(a.PlayerHead()), here = flat(a.Position()), d = sub(here, you);
    float dist = len(d), angle = dist > 0.05f ? std::atan2(d.x, d.z) * RAD : 70;
    bool inFront = std::abs(angle) < 58;
    if (inFront) angle = angle < 0 ? -62.0f : 62.0f;
    float want = dist < kNear || dist > kFar ? kBest : dist;
    if (!inFront && std::abs(want - dist) < 0.05f && a.FacesPlayer()) return false;
    V3 spot = add(you, v3(std::sin(angle * DEG) * want, 0, std::cos(angle * DEG) * want));
    V3 back = sub(you, spot);
    float yaw = std::atan2(back.x, back.z) * RAD;
    if (len(sub(spot, here)) < 1.2f) a.WalkStraightTo(spot, yaw, 0.85f);
    else if (walker) walker->WalkToSpot(spot, yaw, 0.6f);
    else a.WalkTo(spot, yaw);
    return true;
  }

  SaberPlayDriver::Walker* walker = nullptr;
  bool missed = false, herIdea = false, placed = false, started = false, start = false, fetching = false;
  int tries = 0, fetchTries = 0, refusedBefore = 0;
  float cooldown = 240, pickedFor = 0;
};
PALSABER_INTENTION(PlayCatch);
}
}
