#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/PlayUrge.hpp"
#include "Brain/SongShow.hpp"
#include "Npc/BodyFollow.hpp"
#include "Npc/Liveliness.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SwingEcho.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"

namespace PalSaber {
namespace {
using namespace M;

float Wants(Actor const& a) { return std::clamp((a.Feel().play - PlayUrge::kShows) / (PlayUrge::kMust - PlayUrge::kShows), 0.0f, 1.0f); }

class Tell : public WatchMove {
 public:
  float Cooldown() const override { return 50; }
  float Urge(Actor const& a) const override { return 0.7f * Wants(a); }

 protected:
  float t = 0, length = 3;
  static bool YourSaber(Actor const& a, V3& at) { return SaberControl::PlayerHandPose(SongShow::SaberOnHerSide(a), &at, nullptr); }
};

class EyesOnSaber : public Tell {
 public:
  char const* Id() const override { return "watching the saber"; }
  float Weight(Actor const& a, float) const override { return 2.2f * Wants(a); }
  void Begin(Actor& a) override {
    t = 0, length = Rng::Range(3.5f, 5.5f), asked = false, next = 0;
    a.Face(Expression::Surprised, 0.25f, length - 1);
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (t < length - 1.4f) {
      V3 at;
      if ((next -= dt) <= 0 && YourSaber(a, at)) next = 0.3f, a.LookAt(at, 0.6f);
    } else if (!asked) {
      asked = true;
      a.LookAtPlayer(1.8f);
      a.Face(Expression::Shy, 0.35f, 1.6f);
      if (Rng::Chance(0.4f)) Voice::Play(Rng::Chance(0.5f) ? Voice::Sound::Hm : Voice::Sound::Sigh);
    }
    return t < length ? Status::Running : Status::Done;
  }

 private:
  bool asked = false;
  float next = 0;
};

class Fidget : public Tell {
 public:
  char const* Id() const override { return "fidgeting"; }
  float Weight(Actor const& a, float) const override { return 1.5f * Wants(a); }
  void Begin(Actor& a) override {
    t = 0, length = Rng::Range(4, 6), next = 0, down = true, beat = Rng::Range(5, 7);
    a.Face(Expression::Relaxed, 0.4f, length);
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    float w = smoothstep(t / 0.6f) * (1 - smoothstep((t - length + 0.7f) / 0.6f));
    for (bool right : {false, true}) {
      float s = right ? 1.0f : -1.0f, rub = std::sin(t * beat + (right ? 0 : 1.6f));
      a.MoveHand(right, v3(s * 0.045f + 0.012f * rub, -0.36f + 0.018f * rub, 0.21f + 0.012f * s * std::cos(t * beat)), w, 0);
    }
    if ((next -= dt) <= 0) {
      V3 at;
      next = Rng::Range(1.0f, 1.8f);
      if (down) a.LookAt(add(a.Position(), add(v3(0, 0.75f, 0), mul(norm(flat(sub(a.PlayerHead(), a.Position()))), 0.6f))), next);
      else if (YourSaber(a, at)) a.LookAt(at, next);
      down = !down;
    }
    return t < length ? Status::Running : Status::Done;
  }

 private:
  bool down = true;
  float next = 0, beat = 6;
};

class CopyYou : public Tell {
 public:
  Size Kind() const override { return Size::Medium; }
  float Cooldown() const override { return 80; }

 protected:
  float lazy = 0;
  bool both = false, one = true;
  SwingEcho echo[2];
  float next = 0, sighAt = -1;

  static bool SomethingToCopy(Actor const& a) { return a.Now().densityAhead > 0.7f && a.Now().densityAhead < 6.5f; }
  void Start(Actor& a, float lazyNow) {
    t = 0, lazy = lazyNow, next = 0.8f;
    length = lazy > 0.5f ? Rng::Range(4.0f, 6.5f) : Rng::Range(5.0f, 8.0f);
    both = !lazy && Rng::Chance(0.35f);
    one = SongShow::SaberOnHerSide(a) == 1;
    for (auto& e : echo) {
      e.Clear();
      e.delay = Rng::Range(0.22f, 0.34f) + 0.18f * lazy;
      e.scale = Rng::Range(0.68f, 0.8f) - 0.25f * lazy;
      e.ease = 14 - 7 * lazy;
    }
    sighAt = lazy > 0.5f && Rng::Chance(0.35f) ? Rng::Range(1.5f, length - 1) : -1;
    a.LookAt(v3(0, 1.1f, 4), 1.5f);
    a.Face(lazy > 0.5f ? Expression::Relaxed : Expression::Joy, lazy > 0.5f ? 0.3f : 0.4f, length);
  }
  Status Step(Actor& a, float dt) {
    t += dt;
    float w = smoothstep(t / 0.5f) * (1 - smoothstep((t - length + 0.6f) / 0.5f));
    w *= 1 - 0.35f * lazy;
    V3 you = a.PlayerHead();
    BodyFollow::Arms body;
    for (int s : {0, 1}) {
      int hand = SaberControl::HeldInHand(s);
      V3 at, mine;
      if (hand < 0 || (!both && (hand == 1) != one) || !SaberControl::PlayerHandPose(s, &at, nullptr)) continue;
      echo[s].Push(t, sub(at, you));
      if (echo[s].At(t, dt, mine)) {
        float hw = w * smoothstep((t - echo[s].delay) / 0.3f);
        a.MoveHand(hand == 1, mine, hw, 1);
        body.Add(mine, hw * (1 - 0.6f * lazy));
      }
    }
    body.Apply(a.Yaw());
    if (sighAt > 0 && t > sighAt) sighAt = -1, Voice::Play(Voice::Sound::Sigh);
    if ((next -= dt) <= 0) {
      next = Rng::Range(1.2f, 2.2f);
      V3 at;
      float r = Rng::Range(0.0f, 1.0f);
      if (r < 0.55f && YourSaber(a, at)) a.LookAt(at, next);
      else if (r < 0.55f + 0.3f * lazy) a.LookAt(add(a.Position(), v3(Rng::Jitter(2.0f), 1.2f + Rng::Jitter(0.3f), 3)), next);
      else a.LookAt(v3(0, 1.1f, 4), next);
    }
    return t < length ? Status::Running : Status::Done;
  }
};

class AirSaber : public CopyYou {
 public:
  char const* Id() const override { return "swinging along"; }
  float Weight(Actor const& a, float level) const override { return SomethingToCopy(a) ? Wants(a) * (0.8f + 1.4f * level) : 0; }
  void Begin(Actor& a) override { Start(a, 0); }
  Status Tick(Actor& a, float dt) override { return Step(a, dt); }
};

class BoredCopy : public CopyYou {
 public:
  char const* Id() const override { return "copying moves"; }
  float Cooldown() const override { return 70; }
  float Weight(Actor const& a, float level) const override {
    float bored = std::clamp((a.Feel().boredom - 0.5f) / 0.4f, 0.0f, 1.0f);
    return SomethingToCopy(a) ? 1.6f * bored * (1.2f - 0.8f * level) : 0;
  }
  float Urge(Actor const& a) const override { return 0.4f * std::clamp((a.Feel().boredom - 0.6f) / 0.35f, 0.0f, 1.0f); }
  void Begin(Actor& a) override { Start(a, Rng::Range(0.7f, 1.0f)); }
  Status Tick(Actor& a, float dt) override { return Step(a, dt); }
};
PALSABER_WATCH_MOVE(EyesOnSaber);
PALSABER_WATCH_MOVE(Fidget);
PALSABER_WATCH_MOVE(AirSaber);
PALSABER_WATCH_MOVE(BoredCopy);
}
}
