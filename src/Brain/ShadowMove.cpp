#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Core/Song.hpp"
#include "Npc/BodyFollow.hpp"
#include "Npc/Liveliness.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/ShadowSwing.hpp"
#include "Npc/SwingEcho.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
constexpr char const* kId = "shadowing cuts";
constexpr int kPerMap = 3;
constexpr float kMapGap = 60;
constexpr float kStopHealth = 0.35f;
constexpr float kLastSeconds = 6;

float FlowAhead(Song::Now const& s) {
  float d[4], speed = std::max(0.5f, s.songSpeed);
  for (int i = 0; i < 4; i++) {
    float from = s.time + i * Shadow::kWindow * speed;
    d[i] = Song::Density(from, from + Shadow::kWindow * speed) * speed;
  }
  return Shadow::Flow(d, 4);
}

class ShadowYou : public WatchMove {
 public:
  char const* Id() const override { return kId; }
  Size Kind() const override { return Size::Medium; }
  float Cooldown() const override { return 100; }
  float Weight(Actor const& a, float level) const override {
    auto s = Song::Current();
    bool forced = Liveliness::Forced(kId);
    if (!s.active || s.rotating || s.replay || s.multiplayer || !Shadow::Room(a.Position(), a.PlayerHead(), v3(0, 0, 1))) return 0;
    if (forced) return 50;
    NewMap(s);
    if (spells >= kPerMap || (s.time - lastAt < kMapGap && s.time >= lastAt) || s.length - s.time < kLastSeconds + Shadow::kLeast) return 0;
    if (s.energy < kStopHealth + 0.1f) return 0;
    auto const& m = a.Feel();
    float keen = Shadow::Keen(m.valence, m.arousal, m.energy, m.mischief, m.boredom);
    if (keen <= 0) return 0;
    if (std::abs(s.time - flowAt) > 0.5f) flowAt = s.time, flow = FlowAhead(s);
    return flow * keen * (0.8f + 0.5f * level);
  }
  float Urge(Actor const& a) const override { return Liveliness::Forced(kId) ? 1 : 0.3f * flow * std::clamp(a.Feel().mischief, 0.0f, 1.0f); }

  void Begin(Actor& a) override {
    auto s = Song::Current();
    auto const& m = a.Feel();
    NewMap(s);
    spells++, lastAt = s.time;
    t = 0, next = 0.4f, stopping = -1;
    length = Shadow::Length(m.arousal, Rng::Range(0.0f, 1.0f));
    misses = s.misses;
    fist = Rng::Chance(0.5f) ? Rng::Range(-0.75f, -0.45f) : 0;
    both = Rng::Chance(0.75f);
    one = a.Position().x > a.PlayerHead().x ? 1 : 0;
    for (auto& e : echo) {
      e.Clear();
      e.delay = Rng::Range(0.12f, 0.2f);
      e.scale = Rng::Range(0.42f, 0.58f);
      e.ease = Rng::Range(13.0f, 17.0f);
    }
    a.Face(Expression::Joy, Rng::Range(0.35f, 0.55f) + 0.2f * m.mischief, length);
    a.LookAtPlayer(1.2f);
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    auto s = Song::Current();
    if (stopping < 0) {
      char const* why = !s.active ? "the song is over"
                        : s.misses > misses ? "player missed"
                        : s.energy < kStopHealth ? "player health is dropping"
                        : s.length - s.time < kLastSeconds ? "the song is nearly over"
                        : a.Now().densityAhead * std::max(0.5f, s.songSpeed) > Shadow::kWall ? "note density is too high"
                        : !Shadow::Room(a.Position(), a.PlayerHead(), v3(0, 0, 1)) ? "player came too close"
                                                                                   : nullptr;
      if (why || t >= length) {
        if (why) ((void)0), a.Face(Expression::Neutral);
        stopping = t;
      }
    }
    float in = smoothstep(t / 0.5f), out = stopping < 0 ? 1 : 1 - smoothstep((t - stopping) / 0.45f);
    if (out <= 0) return Status::Done;
    V3 you = a.PlayerHead(), shoulders = add(a.Position(), v3(0, 1.3f, 0));
    BodyFollow::Arms body;
    float most = 0;
    for (int sb : {0, 1}) {
      int hand = SaberControl::HeldInHand(sb);
      V3 at, mine;
      if (hand < 0 || (!both && hand != one) || !SaberControl::PlayerHandPose(sb, &at, nullptr)) continue;
      echo[sb].Push(t, sub(at, you));
      if (!echo[sb].At(t, dt, mine)) continue;
      float pulled = 0;
      mine = Shadow::Clear(mine, shoulders, a.Yaw(), you, v3(0, 0, 1), &pulled);
      most = std::max(most, pulled);
      float w = in * out * smoothstep((t - echo[sb].delay) / 0.3f);
      a.MoveHand(hand == 1, mine, w, fist);
      body.Add(mine, 0.6f * w);
    }
    body.Apply(a.Yaw());
    if (most > 0.5f && (pulledLog -= dt) <= 0) pulledLog = 5, ((void)0);
    if ((next -= dt) <= 0) {
      next = Rng::Range(1.0f, 2.2f);
      V3 at;
      if (Rng::Chance(0.65f) && SaberControl::PlayerHandPose(Rng::Chance(0.5f) ? 0 : 1, &at, nullptr)) a.LookAt(at, next);
      else a.LookAtPlayer(next);
    }
    return Status::Running;
  }

 private:
  void NewMap(Song::Now const&) const {
    if (Liveliness::MapSerial() == map) return;
    map = Liveliness::MapSerial(), spells = 0, lastAt = -1e9f;
  }
  float t = 0, length = 6, next = 0, stopping = -1, fist = 0, pulledLog = 0;
  int misses = 0, one = 1;
  bool both = true;
  SwingEcho echo[2];
  mutable float flow = 0, flowAt = -1e9f, lastAt = -1e9f;
  mutable int spells = 0, map = -1;
};
PALSABER_WATCH_MOVE(ShadowYou);
}
}
