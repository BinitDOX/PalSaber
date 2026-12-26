#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Utils/Rng.hpp"

namespace PalSaber {
using namespace M;

namespace {
float FaceTowards(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

template <size_t N>
char const* Pick(char const* const (&lines)[N]) { return lines[Rng::RangeInt(0, (int)N - 1)]; }
}

class ComeHere : public Intention {
 public:
  char const* Id() const override { return "come-here"; }
  float Utility(Actor const&) const override { return 0; }
  bool Interruptible() const override { return phase == Phase::There && timer < 1.5f; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 0; }

  void Begin(Actor& a) override {
    auto const& m = a.Feel();
    slow = m.energy < 0.35f || Rng::Chance(0.15f);
    teasing = !slow && Rng::Chance(0.15f + 0.5f * m.mischief);
    retries = 0;
    if (V3 to = flat(sub(a.PlayerHead(), a.Position())); len(to) < 1.0f) {
      if (a.Now().posture == Posture::Standing && !a.FacesPlayer()) a.WalkStraightTo(a.Position(), FaceTowards(a.Position(), a.PlayerHead()), 1);
      return Stay(a);
    }
    a.LookAtPlayer(1.5f);
    a.Face(teasing ? Expression::Joy : Expression::Relaxed, teasing ? 0.7f : 0.45f, 2);
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      phase = Phase::GettingUp;
      step = "getting up";
    } else {
      StartWalk(a);
    }
  }

  Status Tick(Actor& a, float dt) override {
    switch (phase) {
      case Phase::GettingUp:
        if (!a.Moving()) StartWalk(a);
        break;
      case Phase::Walking:
        if (!a.Moving()) {
          if (LegLeft(a) > 0.35f && retries++ < 3) {
            Walk(a);
            break;
          }
          if (halfway) {
            halfway = false;
            phase = Phase::Teasing;
            timer = Rng::Range(1.0f, 1.6f);
            step = "teasing";
            a.LookAtPlayer(timer + 0.5f);
            a.Face(Expression::Joy, 0.9f, timer + 0.3f);
            a.HeadTilt(-2, Rng::Chance(0.5f) ? 12.0f : -12.0f, timer);
            static char const* const lines[] = {"hmm~?", "should I?", "hehe~"};
            a.Say(Pick(lines));
          } else if (Far(a) < 1.0f) {
            Arrive(a);
          } else {
            return Status::Done;
          }
        }
        break;
      case Phase::Teasing:
        if ((timer -= dt) <= 0) {
          retries = 0;
          Walk(a);
        }
        break;
      case Phase::There:
        if ((timer -= dt) <= 0) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override { a.SetWalkSpeed(0.85f); }

 private:
  enum class Phase { GettingUp, Walking, Teasing, There };

  void StartWalk(Actor& a) {
    V3 player = flat(a.PlayerHead());
    V3 dir = flat(sub(a.Position(), player));
    dir = len(dir) > 0.05f ? norm(dir) : v3(0, 0, 1);
    spot = add(player, mul(dir, Rng::Range(0.6f, 0.8f)));
    yaw = FaceTowards(spot, player);
    halfway = teasing && Far(a) > 1.2f;
    retries = 0;
    Walk(a);
  }
  void Walk(Actor& a) {
    V3 to = halfway ? lerp(a.Position(), spot, 0.5f) : spot;
    legTo = v3(to.x, 0, to.z);
    a.WalkTo(legTo, yaw);
    if (slow) a.SetWalkSpeed(0.45f);
    phase = Phase::Walking;
    step = halfway ? "coming (halfway)" : slow ? "coming, slowly" : "coming";
  }
  void Stay(Actor& a) {
    phase = Phase::There;
    timer = Rng::Range(11.0f, 16.0f);
    step = "here";
    a.LookAtPlayer(timer);
  }
  void Arrive(Actor& a) {
    Stay(a);
    a.Face(Expression::Joy, 0.8f, 2.5f);
    a.HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.5f);
    static char const* const lines[] = {"yes?", "here I am!", "hm? what is it?"};
    a.Say(Pick(lines));
    a.Feel().On(Feel::CameWhenCalled, CurrentPersonality().mood);
  }
  float Far(Actor const& a) const { return len(flat(sub(spot, a.Position()))); }
  float LegLeft(Actor const& a) const { return len(flat(sub(legTo, a.Position()))); }

  Phase phase = Phase::Walking;
  V3 spot{0, 0, 0.7f}, legTo{0, 0, 0.7f};
  float yaw = 0, timer = 0;
  bool slow = false, teasing = false, halfway = false;
  int retries = 0;
};
PALSABER_INTENTION(ComeHere);
}
