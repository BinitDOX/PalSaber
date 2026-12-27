#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/HardParts.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Brain/SongShow.hpp"
#include "Config.hpp"
#include "Core/Song.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/SpectatorSpot.hpp"
#include "Npc/Spectator.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

constexpr float kMinCalm = 5.0f;
constexpr float kEdgeMargin = 10.0f;
constexpr float kEdgeX = 2.0f;
constexpr float kLaneX = 1.3f;
constexpr float kLeadMargin = 0.5f;
constexpr float kSafety = 0.4f;
constexpr float kNormalSpeed = 0.85f;
constexpr float kStrollSpeed = 1.1f;
constexpr float kMaxSpeed = 2.6f;
constexpr float kMaxAnimSpeed = 3.0f;
constexpr float kDepthMin = 2.8f, kDepthMax = 3.5f;
constexpr float kReadTime = 0.8f;
constexpr float kFarDepthMin = 6.0f, kFarDepthMax = 12.0f;
constexpr float kFarWalkSpeed = 1.5f;
constexpr float kFarSpread = 3.0f;
constexpr float kWaitBehind = 12.0f;
constexpr float kBusyFloor = 5.0f, kBusyCeiling = 11.0f;

float FaceTowards(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

bool MapAllows(Song::Now const& s) {
  return s.active && !s.paused && !s.multiplayer && !s.replay && !s.rotating && !s.customGeometry;
}

float LaneDeadline(Song::Now const& s) {
  float songSeconds = Song::TimeToNextObject(s.time) - (Song::NoteLeadTime() + kLeadMargin);
  return songSeconds / std::max(0.5f, s.songSpeed);
}

float FarDepth(Song::Now const& s) {
  float njs = s.njs > 1 ? s.njs : 12.0f;
  return std::clamp(njs * s.songSpeed * kReadTime, kFarDepthMin, kFarDepthMax);
}

V3 RestSpot(float side) { return SpectatorSpot::Pick(side).pos; }

class WalkPast : public Intention {
 public:
  char const* Id() const override { return "walk-past"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || Spectator::Tense() || Spectator::CloseCall()) return 0;
    if (HardParts::Part p; HardParts::Next(p) && p.start - Song::Current().time < 20) return 0;
    auto s = Song::Current();
    if (!s.active || s.paused) return 0;
    if (SongShow::Planned(a) != SongShow::Show::WalkPast) return 0;
    bool near = false;
    std::string why = s.time < SongShow::StartAfter() ? "start delay" : WhyNot(a, s, near);
    if (!why.empty()) SongShow::Waiting(SongShow::Show::WalkPast, why);
    if (!why.empty()) return 0;
    return SongShow::Now(SongShow::Show::WalkPast);
  }

 private:
  std::string WhyNot(Actor const& a, Song::Now const& s, bool& near) const {
    auto const& w = a.Now();
    if (w.stayPut || !MapAllows(s)) return "not on this kind of map";
    if (w.busyMoving || w.posture != Posture::Standing) return "moving or sitting";
    if (SaberPlayDriver::PeekOffer().kind != SaberPlayDriver::OfferKind::None) return "waiting for the offered saber";
    if (s.time < kEdgeMargin || s.length - s.time < kEdgeMargin) return "the start or end of the map";
    if (std::abs(a.Position().x) < kEdgeX - 0.3f) return "not standing at the side";
    near = NearFits(a, s);
    if (near) return "";
    return WhyNotFar(a, s);
  }

  static bool NearFits(Actor const& a, Song::Now const& s) {
    if (Song::TimeToNextObject(s.time) < kMinCalm) return false;
    V3 p = a.Position();
    float side = p.x >= 0 ? 1.0f : -1.0f;
    float approach = len(flat(sub(v3(side * kEdgeX, 0, kDepthMax), p))) / kNormalSpeed;
    float crossing = (kEdgeX + kLaneX) / kStrollSpeed;
    return LaneDeadline(s) >= approach + crossing + kSafety;
  }

  static std::string WhyNotFar(Actor const& a, Song::Now const& s) {
    V3 p = a.Position();
    float speed = std::max(0.5f, s.songSpeed), d = FarDepth(s);
    float spread = std::min(kFarDepthMax, d + kFarSpread) - d;
    float out = len(flat(sub(v3(p.x >= 0 ? kEdgeX : -kEdgeX, 0, d), p))) / kFarWalkSpeed;
    float across = 2 * kEdgeX / kStrollSpeed;
    float t0 = s.time + out * speed, t1 = s.time + (out + spread / kFarWalkSpeed + across + kReadTime) * speed;
    if (t1 > s.length - kEdgeMargin) return "the start or end of the map";
    float limit = std::clamp(1.5f * Song::Density(0, s.length) * speed, kBusyFloor, kBusyCeiling);
    if (Song::Density(t0, t1) * speed > limit) return fmt::format("too many notes (limit {:.1f} per second)", limit);
    return "";
  }

 public:
  void Begin(Actor& a) override {
    phase = Phase::Done;
    cheeky = hurried = turnedBack = escapeRest = false;
    far = false;
    speed = kNormalSpeed;
    if (a.Now().context != GameContext::Song) {
      step = "not in a map";
      return;
    }
    V3 p = a.Position();
    if (std::abs(p.x) < kEdgeX - 0.3f || a.Moving()) {
      step = "wrong position";
      return;
    }
    auto s = Song::Current();
    lastSongTime = s.time;
    far = !NearFits(a, s);
    SongShow::Happened(a, SongShow::Show::WalkPast, "walks past");
    way = PickWay(a, s);
    side = p.x >= 0 ? 1.0f : -1.0f;
    if (way == Way::Behind) {
      side = -side;
      behindTo = RestSpot(side);
      a.WalkTo(behindTo, FaceTowards(behindTo, v3(0, 0, 0.5f)));
      a.SetWalkSpeed(kFarWalkSpeed);
      a.AnimSpeed(kFarWalkSpeed / kNormalSpeed);
      phase = Phase::Behind;
      waited = 0;
      step = "walking round behind player";
    } else {
      GoOut(a, s);
    }
    static char const* const kWays[] = {"straight", "slanting", "round behind player first"};
  }

  Status Tick(Actor& a, float dt) override {
    if (phase == Phase::Done) return Status::Done;
    V3 p = a.Position();
    auto s = Song::Current();
    bool restarted = s.time < lastSongTime - 0.5f;
    lastSongTime = s.time;
    if (a.Now().context != GameContext::Song || !s.active || restarted) {
      if (phase == Phase::Behind) return phase = Phase::Done, Status::Done;
      if (phase != Phase::Return) Escape(a, p);
      return a.Moving() ? Status::Running : Status::Done;
    }
    switch (phase) {
      case Phase::Behind: {
        if (a.Moving()) return Status::Running;
        if (len(flat(sub(p, behindTo))) > 0.8f) {
          phase = Phase::Done;
          return Status::Done;
        }
        if (waited <= 0) a.AnimSpeed(1), a.Loop("Idle_Loop", 0.3f), a.LookAtPlayer(2);
        waited += dt;
        if (waited < 0.8f) return Status::Running;
        bool near = NearFits(a, s);
        if (!near && !WhyNotFar(a, s).empty()) {
          if (waited < kWaitBehind) return Status::Running;
          phase = Phase::Done;
          return Status::Done;
        }
        far = !near;
        GoOut(a, s);
        return Status::Running;
      }

      case Phase::Approach: {
        if (a.Moving()) return Status::Running;
        bool there = len(flat(sub(p, from))) < 0.6f;
        if (!there || (!far && LaneDeadline(s) < (kEdgeX + kLaneX) / kStrollSpeed + kSafety)) {
          Walk(a, RestSpot(side), FaceTowards(from, v3(0, 0, 0.5f)), far ? kFarWalkSpeed : kNormalSpeed);
          phase = Phase::Return;
          step = "cancelled";
          return Status::Running;
        }
        a.WalkStraightTo(to, FaceTowards(to, rest), kStrollSpeed);
        speed = kStrollSpeed;
        a.AnimSpeed(kStrollSpeed / kNormalSpeed);
        a.Face(Expression::Joy, 0.4f, 2);
        phase = Phase::Cross;
        step = "walking across in front of player";
        return Status::Running;
      }

      case Phase::Cross: {
        if (std::abs(p.x) < 0.5f && !cheeky && !turnedBack) {
          cheeky = true;
          Cheek(a);
        }
        if (!far && std::abs(p.x) < kLaneX) Pace(a, p, LaneDeadline(s));
        if (a.Moving()) return Status::Running;
        Walk(a, rest, FaceTowards(rest, v3(0, 0, 0.5f)), far ? kFarWalkSpeed : kNormalSpeed);
        phase = Phase::Return;
        step = "back to the side";
        return Status::Running;
      }

      case Phase::Return:
        if (a.Moving()) return Status::Running;
        if (escapeRest) {
          escapeRest = false;
          a.AnimSpeed(1);
          a.WalkStraightTo(rest, FaceTowards(rest, v3(0, 0, 0.5f)), kNormalSpeed);
          return Status::Running;
        }
        phase = Phase::Done;
        return Status::Done;

      case Phase::Done:
        return Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    if (phase == Phase::Approach || phase == Phase::Cross) {
      V3 p = a.Position();
      if (std::abs(p.x) < kLaneX + 0.3f) Escape(a, p);
    }
    if (phase == Phase::Done) a.Feel().On(Feel::WalkedPast, CurrentPersonality().mood);
    a.AnimSpeed(1);
    phase = Phase::Done;
  }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 120; }

 private:
  enum class Phase { Behind, Approach, Cross, Return, Done };
  enum class Way { Straight, Slanting, Behind, Count };

  Way PickWay(Actor const& a, Song::Now const& s) const {
    float m = a.Feel().mischief;
    float w[(int)Way::Count] = {1.0f, 1.0f, 0.4f + m};
    if (!far) w[(int)Way::Behind] = 0;
    if (s.length - s.time < 60 * std::max(0.5f, s.songSpeed)) w[(int)Way::Behind] = 0;
    if (lastWay != Way::Count) w[(int)lastWay] = 0;
    float sum = 0;
    for (float x : w) sum += x;
    float r = Rng::Range(0, sum);
    int got = 0;
    for (int i = 0; i < (int)Way::Count; i++)
      if (w[i] > 0 && (got = i, (r -= w[i]) <= 0)) break;
    return lastWay = (Way)got;
  }

  void GoOut(Actor& a, Song::Now const& s) {
    float least = far ? FarDepth(s) : kDepthMin, most = far ? std::min(kFarDepthMax, least + kFarSpread) : kDepthMax;
    float z0 = Rng::Range(least, most), z1 = way == Way::Slanting ? (z0 < (least + most) / 2 ? most : least) : z0;
    exitX = -side * kLaneX;
    from = v3(side * kEdgeX, 0, z0);
    to = v3(-side * kEdgeX, 0, z1);
    rest = RestSpot(-side);
    Walk(a, from, FaceTowards(from, to), far ? kFarWalkSpeed : kNormalSpeed);
    phase = Phase::Approach;
    step = "walking round to the front";
  }

  static void Walk(Actor& a, V3 pos, float yaw, float v) {
    a.WalkStraightTo(pos, yaw, v);
    a.AnimSpeed(v / kNormalSpeed);
  }

  void Cheek(Actor& a) {
    float r = Rng::Range(0, 1);
    if (r < 0.75f) {
      a.LookAtPlayer(1.4f);
      a.Face(r < 0.3f ? Expression::Wink : r < 0.45f ? Expression::Smug : r < 0.6f ? Expression::Joy : Expression::Shy, 0.9f, 1.4f);
      a.Line(r < 0.4f ? "past.sorry" : r < 0.6f ? "past.giggle" : "past.quiet");
      a.HeadTilt(0, r < 0.4f ? 10.0f : -8.0f, 1.2f);
    }
  }

  void Escape(Actor& a, V3 p) {
    float out = p.x >= 0 ? 1.0f : -1.0f;
    V3 edge = v3(out * kEdgeX, 0, std::max(p.z, kDepthMin));
    rest = RestSpot(out);
    escapeRest = true;
    a.WalkStraightTo(edge, FaceTowards(edge, rest), kMaxSpeed);
    speed = kMaxSpeed;
    a.AnimSpeed(std::min(kMaxAnimSpeed, kMaxSpeed / kNormalSpeed));
    phase = Phase::Return;
    step = "leaving the lanes";
  }

  void Pace(Actor& a, V3 p, float deadline) {
    deadline -= 0.2f;
    float farLeft = std::abs(p.x - exitX);
    float nearLeft = std::abs(p.x + exitX);
    if (deadline > 0 && farLeft / speed <= deadline) return;
    if (deadline > 0.1f && farLeft / kMaxSpeed <= deadline) {
      Hurry(a, farLeft / deadline);
      return;
    }
    if (!turnedBack && nearLeft < farLeft) {
      turnedBack = true;
      exitX = -exitX;
      to = from;
      rest = RestSpot(side);
      a.WalkStraightTo(to, FaceTowards(to, rest), kMaxSpeed);
      speed = kMaxSpeed;
      a.AnimSpeed(std::min(kMaxAnimSpeed, kMaxSpeed / kNormalSpeed));
      a.Face(Expression::Surprised, 0.7f, 1);
      a.Line("past.eep");
      step = "turning back";
      return;
    }
    Hurry(a, kMaxSpeed);
  }

  void Hurry(Actor& a, float v) {
    v = std::clamp(v, speed, kMaxSpeed);
    if (v <= speed + 0.05f) return;
    speed = v;
    a.SetWalkSpeed(v);
    a.AnimSpeed(std::min(kMaxAnimSpeed, v / kNormalSpeed));
    if (!hurried) {
      hurried = true;
      a.Face(Expression::Surprised, 0.6f, 1);
      step = "hurrying out of the lanes";
    }
  }

  Phase phase = Phase::Done;
  float side = 1, speed = kNormalSpeed, lastSongTime = 0;
  float exitX = 0;
  V3 from, to, rest, behindTo;
  Way way = Way::Straight;
  mutable Way lastWay = Way::Count;
  float waited = 0;
  bool cheeky = false, hurried = false, turnedBack = false, escapeRest = false;
  bool far = false;
};
PALSABER_INTENTION(WalkPast);
}
}
