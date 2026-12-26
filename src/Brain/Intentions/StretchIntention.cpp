#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"
#include "Brain/StretchWish.hpp"
#include "Core/Exertion.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/Stretch.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

struct Wishes {
  float stiff = 0;
  int seenSong = 0;
  bool wish = false;
  float wishAt = -1e9f, lastAt = -1e9f, lastIdleRoll = -1e9f, lastTick = -1;
  int force = 0;
} w;

void Refresh(Actor const& a) {
  float now = Now();
  float dt = w.lastTick < 0 ? 0 : std::min(600.0f, now - w.lastTick);
  w.lastTick = now;
  float yours, hers;
  Stretch::TakePlayed(yours, hers);
  w.stiff = StretchWish::Eased(w.stiff, std::max(0.0f, dt - yours - hers), Exertion::Resting()) + StretchWish::FromPlay(yours, hers);
  auto const& e = Exertion::LastSong();
  if (e.id != w.seenSong) {
    w.seenSong = e.id;
    float p = StretchWish::Chance(w.stiff, a.Feel().energy, e.levelAfter);
    bool may = now - w.lastAt >= StretchWish::kMinGap;
    bool roll = may && p > 0 && Rng::Chance(p);
    if (p > 0)
      ((void)0);
    if (roll) w.wish = true, w.wishAt = now;
  }
  if (!w.wish && a.Now().context == GameContext::Menu && Exertion::SinceSongEnd() > 120 && now - w.lastIdleRoll >= 60) {
    w.lastIdleRoll = now;
    float p = StretchWish::PerMinuteIdle(w.stiff, a.Feel().energy, Exertion::Level());
    if (p > 0 && now - w.lastAt >= StretchWish::kMinGap && Rng::Chance(p)) {
      w.wish = true, w.wishAt = now;
    }
  }
  if (w.wish && now - w.wishAt > StretchWish::kWishLasts) w.wish = false, w.force = 0, ((void)0);
}

enum class Cue { None, Mmh, Sigh };
struct Key {
  float dur = 1;
  Stretch::Pose pose;
  float roll = 0;
  Cue cue = Cue::None;
  char const* what = "";
};

class StretchOut : public Intention {
 public:
  char const* Id() const override { return "stretch"; }
  float Utility(Actor const& a) const override {
    Refresh(a);
    auto& n = a.Now();
    if (!w.wish || n.context != GameContext::Menu || n.busyMoving || n.sinceSongEnded < 4 || a.Lying() || a.HoldingHands()) return 0;
    if (n.posture != Posture::Standing && n.posture != Posture::Seated) return 0;
    return 0.55f;
  }
  float Cooldown() const override { return 300; }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return phase == Phase::StandUp ? LeaveIt::Now : LeaveIt::Soon; }
  void WrapUp(Actor&) override {
    from = last;
    keys = {Key{0.9f, Pose(0, 0.3f), 0, Cue::None, ""}, Key{0.4f, Stretch::Pose{}, 0, Cue::None, ""}};
    step = 0, joined = false, calledAway = true;
    Enter(Phase::Moves);
  }

  void Begin(Actor& a) override {
    int forced = w.force;
    w.wish = false, w.force = 0, w.lastAt = Now();
    float was = w.stiff;
    w.stiff = 0;
    cued = calledAway = false;
    t = total = 0, step = 0, joinedFor = downFor = mirrorT = 0, joined = mirrored = false;
    turned = false, yourSide = 0, last = {};
    tempo = Rng::Range(0.85f, 1.2f), size = Rng::Range(0.8f, 1.15f);
    BuildKeys();
    V3 toYou = flat(sub(a.PlayerHead(), a.Position()));
    bool there = len(toYou) < 4 && a.FacesPlayer();
    invite = forced == 1 ? there : forced >= 2 ? false : there && Rng::Chance(StretchWish::InviteChance(a.Feel().affection));
    if (forced == 3) {
      joined = true;
      a.Face(Expression::Joy, 0.7f, 2.5f);
      a.LookAtPlayer(2.5f);
    }
    bool ready = a.Now().posture == Posture::Standing && !a.Moving() && (!joined || a.FacesPlayer());
    phase = !ready ? Phase::StandUp : joined ? Phase::Mirror : invite ? Phase::Invite : Phase::Moves;
    if (a.Now().posture == Posture::Seated) a.StandUp();
    std::string list;
    for (auto& k : keys)
      if (*k.what && list.find(k.what) == std::string::npos) list += (list.empty() ? "" : ", ") + std::string(k.what);
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    total += dt, t += dt;
    if (total > 90) return Status::Done;
    WatchYou(a, dt);
    switch (phase) {
      case Phase::StandUp:
        if (a.Moving() || a.Now().posture != Posture::Standing) {
          if (t > 8) return Status::Done;
          if (!a.Moving()) a.StandUp();
          break;
        }
        if (joined && !turned && !a.FacesPlayer()) {
          V3 to = flat(sub(a.PlayerHead(), a.Position()));
          turned = true;
          a.WalkTo(a.Position(), std::atan2(to.x, to.z) * RAD);
          break;
        }
        if (joined && downFor > 1.2f) joined = false, ((void)0);
        Enter(joined ? Phase::Mirror : invite ? Phase::Invite : Phase::Moves);
        break;
      case Phase::Invite:
        if (t <= dt) {
          a.LookAtPlayer(2.5f);
          a.Face(Expression::Joy, 0.6f, 2.5f);
          a.Say(Rng::Chance(0.5f) ? "stretch with me~" : "let's stretch together~");
        }
        Want(Pose(0.6f, 0.1f));
        if (t > 2.0f) Enter(Phase::Moves);
        break;
      case Phase::Moves: {
        if (joined) {
          Enter(Phase::Mirror);
          break;
        }
        if (step >= (int)keys.size()) return Status::Done;
        auto& k = keys[step];
        float dur = k.dur * tempo;
        if (t <= dt) DoCue(a, k.cue);
        float f = smoothstep(std::min(1.0f, t / dur));
        Stretch::Pose p = Lerp(from, k.pose, f);
        if (k.roll > 0) {
          float ph = 2 * PI * k.roll * std::min(1.0f, t / dur);
          for (int i : {0, 1}) p.back.lift[i] += 12 * size * (0.5f - 0.5f * std::cos(ph)), p.back.round[i] += 10 * size * std::sin(ph);
        }
        Want(p);
        Look(a, p);
        if (t >= dur) from = k.pose, step++, t = 0;
        break;
      }
      case Phase::Mirror: {
        if (t <= dt) from = last;
        if (mirrorT <= 1 && mirrorT + dt > 1 && !cued) DoCue(a, Cue::Mmh);
        mirrorT += dt;
        float in = smoothstep(std::min(1.0f, t / 0.9f)), rise = smoothstep(std::clamp((t - 0.35f) / 1.4f, 0.0f, 1.0f));
        Stretch::Pose p = Lerp(from, Pose(1, 1), in);
        p.arms = from.arms + (1 - from.arms) * rise;
        p.back.side = yourSide * rise, p.back.back = 4 * rise;
        p.back.lift[yourSide > 0 ? 0 : 1] = std::min(12.0f, 0.5f * std::abs(p.back.side));
        Want(p);
        a.LookAtPlayer(0.5f);
        if ((downFor > 1.2f && mirrorT > 2.6f) || mirrorT > 30) {
          from = p;
          keys = {Key{1.3f, Pose(0, 0.3f), 0, Cue::Sigh, ""}, Key{0.6f, Stretch::Pose{}, 0, Cue::None, ""}};
          step = 0;
          Enter(Phase::Moves);
          joined = false, mirrored = true;
        }
        break;
      }
    }
    return Status::Running;
  }

  void End(Actor& a) override { }

 private:
  enum class Phase { StandUp, Invite, Moves, Mirror };
  static Stretch::Pose Pose(float hands, float arms) {
    Stretch::Pose p;
    p.hands = hands, p.arms = arms;
    return p;
  }
  static Stretch::Pose Lerp(Stretch::Pose const& a, Stretch::Pose const& b, float f) {
    auto L = [f](float x, float y) { return x + (y - x) * f; };
    Stretch::Pose p;
    p.hands = L(a.hands, b.hands), p.arms = L(a.arms, b.arms);
    p.back.side = L(a.back.side, b.back.side), p.back.twist = L(a.back.twist, b.back.twist), p.back.back = L(a.back.back, b.back.back);
    for (int i : {0, 1}) p.back.lift[i] = L(a.back.lift[i], b.back.lift[i]), p.back.round[i] = L(a.back.round[i], b.back.round[i]);
    return p;
  }
  void Enter(Phase p) { phase = p, t = 0; }
  void Want(Stretch::Pose const& p) { Stretch::Want(last = p); }

  void BuildKeys() {
    keys.clear();
    from = {};
    auto up = Pose(1, 1);
    up.back.back = 6 * size, up.back.lift[0] = up.back.lift[1] = 9 * size;
    keys.push_back({0.9f, Pose(1, 0.35f), 0, Cue::None, "up"});
    keys.push_back({1.1f, up, 0, Cue::Mmh, "up"});
    keys.push_back({Rng::Range(1.6f, 2.6f), up, 0, Cue::None, "up"});
    if (Rng::Chance(0.8f)) {
      float first = Rng::Chance(0.5f) ? 1.0f : -1.0f;
      for (float side : {first, -first}) {
        auto bend = Pose(1, 1);
        bend.back.side = side * Rng::Range(16, 22) * size, bend.back.back = 2;
        bend.back.lift[side > 0 ? 0 : 1] = 12 * size;
        auto mid = Pose(1, 1);
        mid.back.lift[0] = mid.back.lift[1] = 6 * size;
        keys.push_back({1.4f, bend, 0, Cue::None, "side bends"});
        keys.push_back({Rng::Range(1.0f, 1.8f), bend, 0, Cue::None, "side bends"});
        keys.push_back({1.1f, mid, 0, Cue::None, "side bends"});
      }
    }
    if (Rng::Chance(0.55f)) {
      float first = Rng::Chance(0.5f) ? 1.0f : -1.0f;
      keys.push_back({1.0f, Pose(1, 0.1f), 0, Cue::None, "a twist"});
      for (float side : {first, -first}) {
        auto turn = Pose(1, 0.1f);
        turn.back.twist = side * Rng::Range(26, 36) * size;
        keys.push_back({1.3f, turn, 0, Cue::None, "a twist"});
        keys.push_back({Rng::Range(0.6f, 1.1f), turn, 0, Cue::None, "a twist"});
      }
      keys.push_back({1.2f, Pose(1, 0.1f), 0, Cue::None, "a twist"});
    }
    if (Rng::Chance(0.4f)) {
      keys.push_back({0.8f, Pose(0, 0), 0, Cue::None, "shoulder rolls"});
      keys.push_back({Rng::Range(2.4f, 3.2f), Pose(0, 0), (float)Rng::RangeInt(2, 3), Cue::None, "shoulder rolls"});
    }
    keys.push_back({1.3f, Pose(0, 0.3f), 0, Cue::Sigh, ""});
    keys.push_back({0.6f, Stretch::Pose{}, 0, Cue::None, ""});
  }

  void DoCue(Actor& a, Cue c) {
    cued = cued || c == Cue::Mmh;
    if (c == Cue::Mmh) {
      a.CloseEyes(Rng::Range(1.8f, 2.6f));
      a.Face(Expression::Relaxed, 0.7f, 3);
      a.HeadTilt(-7, 0, 2.2f);
      Voice::Play(Voice::Sound::Stretch);
      a.SayVoiced("mmmh~", "");
    } else if (c == Cue::Sigh) {
      a.Face(Expression::Joy, 0.45f, 3);
      Voice::Play(Voice::Sound::Sigh);
      a.SayVoiced(Rng::Chance(0.5f) ? "haa~ much better" : "ahh~ that feels good", "");
      if (invite || mirrored) a.LookAtPlayer(2);
    }
  }
  void Look(Actor& a, Stretch::Pose const& p) {
    if (invite && p.arms < 0.5f) return a.LookAtPlayer(0.5f);
    float yaw = a.Yaw() * PI / 180;
    V3 ahead = v3(std::sin(yaw), 0, std::cos(yaw));
    a.LookAt(add(a.Position(), add(mul(ahead, 3), v3(0, 1.5f + 0.9f * p.arms * p.hands, 0))), 0.6f);
  }

  void WatchYou(Actor& a, float dt) {
    PlayerHands::Update();
    V3 head = a.PlayerHead(), mid{0, 0, 0};
    bool up = true;
    for (int h : {0, 1}) {
      V3 at;
      {
        auto k = PlayerHands::Get(h);
        if (!k) {
          up = false;
          break;
        }
        at = k->get_position();
        if (auto view = k->__cordl_internal_get__viewAnchorTransform()) at = view->get_position();
      }
      up = up && at.y > head.y + 0.02f;
      mid = add(mid, mul(at, 0.5f));
    }
    joinedFor = up ? joinedFor + dt : 0;
    downFor = up ? 0 : downFor + dt;
    if (up) {
      float yaw = a.Yaw() * PI / 180;
      V3 herRight = v3(std::cos(yaw), 0, -std::sin(yaw));
      V3 off = sub(mid, head);
      float want = std::clamp(std::atan2(dot(off, herRight), std::max(0.1f, off.y)) * 180 / PI * 1.3f, -26.0f, 26.0f);
      yourSide += (want - yourSide) * damp(5, dt);
    } else {
      yourSide -= yourSide * damp(2, dt);
    }
    if (!joined && !mirrored && !calledAway && phase != Phase::StandUp && joinedFor > 0.35f) {
      joined = true;
      yourSide = 0;
      a.Face(Expression::Joy, 0.9f, 2.5f);
      a.LookAtPlayer(2);
      a.Say(Rng::Chance(0.5f) ? "you too~ hehe, stretching together!" : "stretching together~ mmh!");
    }
  }

  Phase phase = Phase::Moves;
  std::vector<Key> keys;
  Stretch::Pose from, last;
  int step = 0;
  float t = 0, total = 0, tempo = 1, size = 1, joinedFor = 0, downFor = 0, mirrorT = 0, yourSide = 0;
  bool invite = false, joined = false, mirrored = false, turned = false, cued = false, calledAway = false;
};
PALSABER_INTENTION(StretchOut);
}

void StretchWish::Along() { w.wish = true, w.wishAt = Now(), w.force = 3; }
}
