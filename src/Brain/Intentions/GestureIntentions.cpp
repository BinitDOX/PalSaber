#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Npc/GestureAnswers.hpp"
#include "Utils/Rng.hpp"

namespace PalSaber {
namespace {
using namespace M;
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

class GestureWalk : public Intention {
 public:
  float Utility(Actor const&) const override { return 0; }
  float Cooldown() const override { return 0; }
  bool Interruptible() const override { return phase == Phase::There && stay < 1.5f; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }

  void Begin(Actor& a) override {
    retries = 0;
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      phase = Phase::GettingUp;
      step = "getting up";
    } else {
      Go(a);
    }
  }
  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    if (phase == Phase::There) return (stay -= dt) > 0 ? Status::Running : Status::Done;
    if (a.Moving()) return Status::Running;
    if (phase == Phase::GettingUp || (len(flat(sub(to, a.Position()))) > 0.4f && retries++ < 2)) {
      Go(a);
      return Status::Running;
    }
    phase = Phase::There;
    step = "there";
    stay = Arrived(a);
    return Status::Running;
  }

 protected:
  virtual V3 Target(Actor& a, float& yaw) = 0;
  virtual float Arrived(Actor& a) = 0;

 private:
  enum class Phase { GettingUp, Walking, There };
  void Go(Actor& a) {
    float yaw = 0;
    to = Target(a, yaw);
    a.WalkTo(to, yaw);
    phase = Phase::Walking;
    step = "walking";
  }
  Phase phase = Phase::There;
  V3 to{0, 0, 0};
  float stay = 0;
  int retries = 0;
};

class Shooed : public GestureWalk {
 public:
  char const* Id() const override { return "shooed"; }
  void Begin(Actor& a) override {
    offended = GestureAnswers::offended;
    a.Face(offended ? Expression::Angry : Expression::Joy, 0.6f, 3);
    GestureWalk::Begin(a);
  }

 protected:
  V3 Target(Actor& a, float& yaw) override {
    V3 p = a.Position();
    float side = p.x < 0 ? -1.0f : 1.0f;
    float angle = side * Rng::Range(80, 125) * DEG, r = Rng::Range(2.4f, 2.8f);
    V3 spot = v3(std::sin(angle) * r, 0, std::cos(angle) * r);
    yaw = YawTo(spot, a.PlayerHead()) + (offended ? side * 70 : 0);
    return spot;
  }
  float Arrived(Actor& a) override {
    if (offended) {
      a.Face(Expression::Angry, 0.35f, 5);
      a.HeadTilt(8, 0, 3);
      a.LookAt(add(a.Position(), v3(a.Position().x, 0.6f, 0)), 4);
      return Rng::Range(8, 14);
    }
    a.LookAtPlayer(2);
    a.Face(Expression::Joy, 0.5f, 2);
    return Rng::Range(4, 8);
  }

 private:
  bool offended = false;
};
PALSABER_INTENTION(Shooed);

}
}
