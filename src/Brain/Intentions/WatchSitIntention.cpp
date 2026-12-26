#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

#include "Core/PrivateLog.hpp"
#include "Brain/BreakWish.hpp"
#include "Brain/CloseCall.hpp"
#include "Brain/HardParts.hpp"
#include "Brain/Intention.hpp"
#include "Brain/WatchSit.hpp"
#include "Core/Song.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Singing.hpp"
#include "Npc/Spectator.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Math.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using FloorSit::Way;

constexpr float kEvery = 360;
constexpr float kReach = 0.8f;
constexpr float kFromYou = 1.25f;
constexpr float kLaneHalf = 1.3f;
constexpr float kEnterLen = 1.3f, kExitLen = 1.03f;
constexpr float kCalmNps = 2.6f;
constexpr float kExciting = 4.2f;
constexpr float kChairReach = 0.6f;
constexpr float kFetchFor = 14;

struct SongRoll {
  int which = -1;
  bool may = false, sat = false;
};
SongRoll roll;
float lastSat = -1e9f;
V3 chairHome{0, 0, 0};
float chairHomeYaw = 0;
float chairLeftAt = -1e9f;
float Clock() {
  static auto const start = std::chrono::steady_clock::now();
  return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
}

class WatchSitIntention : public Intention {
 public:
  char const* Id() const override { return "watch-sit"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || w.posture != Posture::Standing || w.busyMoving || a.Moving() || a.Lying()) return 0;
    if (w.stayPut || !a.HasAnim("Sitting_Enter") || !a.HasAnim("Sitting_Exit") || !a.HasAnim("Sitting_Idle_Loop")) return 0;
    auto s = Song::Current();
    if (!s.active || s.length <= 0) return 0;
    Roll(a, s);
    if (WatchSit::force && WatchSit::forceSong != Song::Which()) WatchSit::force = false;
    bool forced = WatchSit::force, again = a.ChairInSong() && Clock() - chairLeftAt > 25;
    if (!forced && !again && (!roll.may || roll.sat || Clock() - lastSat < kEvery)) return 0;
    if (s.time < 15 || s.length - s.time < 40 || w.lastSongFailed || !w.musicPlaying) return 0;
    if (SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy() || Singing::Now() || Spectator::CloseCall()) return 0;
    if (w.densityAhead > kCalmNps || s.energy < 0.4f) return 0;
    if (HardParts::Part p; HardParts::Next(p) && p.start - s.time < p.lead + 25) return 0;
    if (!forced && a.Feel().arousal > 0.75f) return 0;
    if (!again && !FloorOk(a) && !ChairOk(a, s)) return 0;
    return forced ? 1.2f : 0.95f;
  }
  static void Roll(Actor const& a, Song::Now const& s) {
    if (Song::Which() == roll.which) return;
    roll.which = Song::Which();
    roll.sat = false;
    auto const& m = a.Feel();
    float nps = Song::Density(0, s.length), calm = std::clamp((5.0f - nps) / 3.5f, 0.0f, 1.0f);
    float p = std::clamp(0.08f + 0.22f * (1 - m.energy) + 0.12f * m.valence - 0.18f * m.arousal, 0.0f, 0.45f) * calm;
    roll.may = Rng::Chance(p);
  }
  static bool Spot(Actor const& a, V3& at, float& yaw, float reach, float behind) {
    V3 root = flat(a.Position()), you = flat(a.PlayerHead());
    float toYou = std::atan2(you.x - root.x, you.z - root.z) * RAD;
    auto clear = [&](V3 p) { return len(sub(p, you)) >= kFromYou && std::abs(p.x) >= kLaneHalf; };
    if (!clear(root)) return false;
    for (float off : {0.0f, 35.0f, -35.0f, 70.0f, -70.0f, 110.0f, -110.0f, 180.0f}) {
      float y = toYou + off;
      V3 f = v3(std::sin(y * DEG), 0, std::cos(y * DEG)), r = v3(f.z, 0, -f.x);
      for (float u : {0.5f, 1.0f})
        for (float side : {-0.2f, 0.0f, 0.2f})
          if (!clear(add(root, add(mul(f, reach * u), mul(r, side * u)))) || !clear(add(root, add(mul(f, -behind), mul(r, side))))) goto next;
      at = v3(root.x, a.Position().y, root.z), yaw = y;
      return true;
    next:;
    }
    return false;
  }

  static bool FloorOk(Actor const& a) {
    if (WatchSit::forceWay == 2 && WatchSit::force) return false;
    V3 at;
    float yaw;
    return Spot(a, at, yaw, kReach + 0.15f, 0);
  }
  static bool ChairOk(Actor const& a, Song::Now const& s) {
    if (WatchSit::forceWay == 1 && WatchSit::force) return false;
    V3 c, at, from;
    float y, yaw;
    if (!a.ChairSpot(c, y) || Song::Density(s.time, s.time + kFetchFor) > kCalmNps) return false;
    return Spot(a, at, yaw, kChairReach + 0.15f, 0.3f) && FetchFrom(a, at, from);
  }
  static bool FetchFrom(Actor const& a, V3 to, V3& from) {
    V3 you = a.PlayerHead();
    float side = to.x >= 0 ? 1.0f : -1.0f, r = std::max(2.6f, len(flat(to)) + 0.5f), ang = side * 112 * DEG;
    from = v3(r * std::sin(ang), to.y, r * std::cos(ang));
    return std::abs(from.x) >= kLaneHalf && BreakWish::ClosestPass(you.x, you.z, from.x, from.z, to.x, to.z) >= kFromYou;
  }

  void Begin(Actor& a) override {
    phase = Phase::Done;
    auto s = Song::Current();
    bool canFloor = FloorOk(a), canChair = !a.ChairInSong() && ChairOk(a, s);
    float pChair = std::clamp(1.15f - 1.2f * a.Feel().energy, 0.15f, 0.85f);
    if (WatchSit::force && WatchSit::forceWay) pChair = WatchSit::forceWay == 2 ? 1.0f : 0.0f;
    if (WatchSit::force) ((void)0);
    if (a.ChairInSong()) return BeginChair(a, true);
    if (canChair && (!canFloor || Rng::Chance(pChair))) return BeginChair(a, false);
    if (!canFloor) return;
    onChair = false;
    if (!Spot(a, spot, yaw, kReach + 0.15f, 0)) return;
    WatchSit::force = false, roll.sat = true, lastSat = Clock();
    sat = 0, swing = 0, swingOn = false, swingFor = Rng::Range(4, 9), hum = Rng::Range(8, 20), next = Rng::Range(2, 5);
    sitFor = Rng::Range(35, 100) * (1.3f - 0.5f * a.Feel().energy);
    a.WalkTo(spot, yaw);
    Enter(Phase::Turn, "turning to sit down");
  }
  bool Interruptible() const override { return phase == Phase::Turn; }
  float Cooldown() const override { return 30; }

  Status Tick(Actor& a, float dt) override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song) return Status::Done;
    if (dt <= 0) {
      if (!onChair && phase != Phase::Turn && phase != Phase::Done) FloorSit::Want(last);
      return Status::Running;
    }
    t += dt;
    switch (phase) {
      case Phase::Turn:
        if (a.Moving() && t < 4) return Status::Running;
        if (a.Moving() || len(flat(sub(a.Position(), spot))) > 0.3f) return ((void)0), Status::Done;
        if (char const* why = WhyUp(a)) return ((void)0), Status::Done;
        a.AnimSpeed(FloorSit::kDownSpeed);
        a.Loop("Sitting_Enter", 0.25f);
        downLen = kEnterLen / FloorSit::kDownSpeed;
        Enter(Phase::Down, "getting down onto the floor");
        break;
      case Phase::Down:
        Want(FloorSit::Down(std::min(1.0f, t / downLen), Way::Back));
        if (t >= downLen) a.AnimSpeed(1), a.Loop("Sitting_Idle_Loop", 0.3f), Enter(Phase::Settle, "sitting, legs extended");
        break;
      case Phase::Settle:
        Want(FloorSit::Settle(std::min(1.0f, t / FloorSit::kSettle), Way::Back));
        if (t >= FloorSit::kSettle) Enter(Phase::Sit, "watching player, swinging legs");
        else if (GetUpNow(a, FloorSit::Settle(std::min(1.0f, t / FloorSit::kSettle), Way::Back).settle)) break;
        break;
      case Phase::Sit: {
        sat += dt;
        FloorSit::Pose pose = FloorSit::Settle(1, Way::Back);
        Swing(a, dt, pose);
        Want(pose);
        if ((next -= dt) <= 0) Life(a);
        if (GetUpNow(a, 1)) break;
        break;
      }
      case Phase::Gather:
        {
          float u = std::min(1.0f, t / FloorSit::kGather);
          FloorSit::Pose pose = FloorSit::Gather(u, Way::Back);
          pose.swing = 0.85f * swing * (1 - smoothstep(std::min(1.0f, u * 1.6f))), pose.swingPhase = phase_;
          Want(pose);
        }
        if (t >= FloorSit::kGather) {
          a.AnimSpeed(FloorSit::kUpSpeed);
          a.Loop("Sitting_Exit", 0.2f);
          upLen = kExitLen / FloorSit::kUpSpeed;
          Enter(Phase::Up, "standing up");
        }
        break;
      case Phase::Up:
        Want(FloorSit::Up(std::min(1.0f, t / upLen), Way::Back));
        if (t >= upLen) {
          a.AnimSpeed(1);
          a.Loop("Idle_Loop", 0.4f);
          FloorSit::Release();
          phase = Phase::Done;
          return Status::Done;
        }
        break;
      case Phase::Fetch: {
        bool seated = w.posture == Posture::Seated && !a.Moving();
        if (!fetchUp)
          if (char const* why = WhyUp(a)) ((void)0), fetchUp = true, step = std::string("not sitting down: ") + why;
        if (seated) {
          if (fetchUp) return a.StandUp(), Enter(Phase::Rise, "standing up again"), Status::Running;
          a.LookAtPlayer(2.5f);
          if (Rng::Chance(0.4f)) Voice::Play(Voice::Sound::Hm);
          Enter(Phase::Seat, "on the chair, watching player");
          next = Rng::Range(2, 5);
        } else if (!a.Moving() && (t > 30 || (fetchUp && w.posture == Posture::Standing))) {
          return ((void)0), chairLeftAt = Clock(), Status::Done;
        } else if (!a.Moving() && w.posture == Posture::Standing && !fetchUp && (retry -= dt) <= 0) {
          retry = 1.5f, a.WalkToSeatAndSit();
        }
        break;
      }
      case Phase::Seat:
        sat += dt;
        if ((next -= dt) <= 0) Life(a);
        if (w.posture != Posture::Seated) return chairLeftAt = Clock(), Status::Done;
        if (char const* why = WhyUp(a)) {
          if (std::string(why) == "a close call" || std::string(why) == "an exciting part") a.LookAtPlayer(3);
          a.StandUp();
          Enter(Phase::Rise, std::string("standing up: ") + why);
        }
        break;
      case Phase::Rise:
        if ((w.posture == Posture::Standing && !a.Moving()) || t > 5) return chairLeftAt = Clock(), Status::Done;
        break;
      case Phase::Done: return Status::Done;
    }
    return Status::Running;
  }
  void BeginChair(Actor& a, bool there) {
    onChair = true, fetchUp = false, retry = 1.5f;
    WatchSit::force = false, roll.sat = true, lastSat = Clock();
    sat = 0, hum = Rng::Range(8, 20), next = Rng::Range(2, 5);
    sitFor = Rng::Range(40, 110) * (1.3f - 0.5f * a.Feel().energy);
    if (there) {
      a.WalkToSeatAndSit();
    } else {
      V3 at, from;
      float y;
      if (!Spot(a, at, y, kChairReach + 0.15f, 0.3f) || !FetchFrom(a, at, from) || !a.ChairIntoSong(from, y)) return void(onChair = false);
      chairHome = from, chairHomeYaw = y;
      a.MoveSeatTo(at, y);
    }
    Enter(Phase::Fetch, there ? "back to the chair" : "fetching the chair");
  }
  void End(Actor& a) override {
    if (!onChair && phase != Phase::Turn && phase != Phase::Done) a.AnimSpeed(1), a.Loop("Idle_Loop", 0.3f);
    if (onChair && phase != Phase::Done) {
      chairLeftAt = Clock();
      a.NoSitAfterDrag();
      if (a.Now().context == GameContext::Song && a.Now().posture == Posture::Seated) a.StandUp();
    }
    FloorSit::Release();
    phase = Phase::Done;
  }

 private:
  enum class Phase { Turn, Down, Settle, Sit, Gather, Up, Fetch, Seat, Rise, Done };
  void Enter(Phase p, std::string const& what) { phase = p, t = 0, step = what; }
  void Want(FloorSit::Pose const& p) { last = p, FloorSit::Want(p); }
  char const* WhyUp(Actor const& a) const {
    auto const& w = a.Now();
    auto s = Song::Current();
    if (char const* asked = FloorSit::TakeAskUp()) return asked;
    if (Spectator::CloseCall()) return "a close call";
    if (w.lastSongFailed || !s.active) return "the song is over";
    if (s.length - s.time < 8) return "the song's end";
    if (w.densityAhead > kExciting) return "an exciting part";
    if (HardParts::Part p; HardParts::Next(p) && p.start - s.time < p.lead + 6) return "a hard part coming";
    if (SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy()) return "hands are needed";
    if (sat > sitFor) return "time is up";
    return nullptr;
  }
  bool GetUpNow(Actor& a, float settled) {
    char const* why = WhyUp(a);
    if (!why) return false;
    if (std::string(why) == "a close call" || std::string(why) == "an exciting part") a.LookAtPlayer(3);
    Enter(Phase::Gather, std::string("getting up: ") + why);
    float y = 1 - std::clamp(settled, 0.0f, 1.0f);
    t = (0.5f - std::sin(std::asin(1 - 2 * y) / 3)) * FloorSit::kGather;
    return true;
  }
  void Swing(Actor& a, float dt, FloorSit::Pose& pose) {
    auto const& w = a.Now();
    if ((swingFor -= dt) <= 0) {
      swingOn = !swingOn;
      swingFor = swingOn ? Rng::Range(4, 14) : Rng::Range(2, 8);
      onBeat = swingOn && w.bpm > 20 && Rng::Chance(0.7f);
      if (swingOn && !onBeat) lazy = Rng::Range(0.45f, 0.75f);
    }
    swing += ((swingOn ? 1.0f : 0.0f) - swing) * damp(swingOn ? 1.2f : 2.0f, dt);
    auto s = Song::Current();
    if (onBeat && w.bpm > 20) {
      float beats = s.beat / (w.bpm > 125 ? 2 : 1);
      phase_ = PI * beats;
    } else {
      phase_ += PI * 2 * lazy * dt;
    }
    pose.swing = 0.85f * swing, pose.swingPhase = phase_;
  }
  void Life(Actor& a) {
    next = Rng::Range(2, 6);
    if (Rng::Chance(0.7f)) a.LookAtPlayer(Rng::Range(2, 5));
    if ((hum -= next) <= 0) {
      hum = Rng::Range(12, 30);
      if (a.Feel().valence > 0.45f && Rng::Chance(0.6f)) Voice::Play(Voice::Sound::Hum), a.Face(Expression::Relaxed, 0.4f, 3);
    }
  }

  Phase phase = Phase::Done;
  V3 spot{0, 0, 0};
  float yaw = 0, t = 0, sat = 0, sitFor = 60, next = 3, hum = 10, downLen = 2, upLen = 2;
  float swing = 0, swingFor = 5, phase_ = 0, lazy = 0.6f;
  bool swingOn = false, onBeat = true;
  FloorSit::Pose last;
  bool onChair = false, fetchUp = false;
  float retry = 1.5f;
};
PALSABER_INTENTION(WatchSitIntention);

class SongChairHome : public Intention {
 public:
  char const* Id() const override { return "song-chair-home"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || !a.ChairInSong() || w.posture != Posture::Standing || w.busyMoving || a.Moving()) return 0;
    auto s = Song::Current();
    if (!s.active || Spectator::CloseCall() || SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy()) return 0;
    bool late = s.length - s.time < 16, long_ = Clock() - chairLeftAt > 90 && w.densityAhead < kCalmNps;
    if ((!late && !long_) || !ClearDrag(a)) return 0;
    return 0.9f;
  }
  static bool ClearDrag(Actor const& a) {
    V3 c, you = a.PlayerHead();
    float y;
    if (!a.ChairSpot(c, y)) return false;
    V3 d = sub(flat(chairHome), flat(c));
    if (len(d) < 0.1f) return true;
    V3 pushAt = sub(c, mul(norm(d), 0.55f)), pushEnd = add(pushAt, d);
    auto clear = [&](V3 p) { return std::abs(p.x) >= kLaneHalf && len(flat(sub(p, you))) >= kFromYou; };
    return clear(c) && clear(pushAt) && clear(pushEnd) && (pushAt.x > 0) == (a.Position().x > 0) &&
           BreakWish::ClosestPass(you.x, you.z, c.x, c.z, chairHome.x, chairHome.z) >= kFromYou &&
           BreakWish::ClosestPass(you.x, you.z, pushAt.x, pushAt.z, pushEnd.x, pushEnd.z) >= kFromYou;
  }
  void Begin(Actor& a) override {
    t = 0, done = false, stood = false;
    step = "taking the chair back";
    a.DragSeatTo(chairHome, chairHomeYaw);
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().context != GameContext::Song) return Status::Done;
    V3 c;
    float y;
    if (!done && !a.Moving() && t > 0.5f && a.ChairSpot(c, y) && len(flat(sub(c, chairHome))) < 0.05f) {
      a.ChairOutOfSong();
      done = true;
    }
    if (a.Now().posture == Posture::Seated && !stood) a.StandUp(), stood = true;
    if (done || t > 25) return Status::Done;
    return Status::Running;
  }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 20; }

 private:
  float t = 0;
  bool done = false, stood = false;
};
PALSABER_INTENTION(SongChairHome);
}
}
