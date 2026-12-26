#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/Journal.hpp"
#include "Npc/PhotoWall.hpp"
#include "Npc/Content.hpp"
#include "Npc/PhotoWho.hpp"
#include "Npc/Photos.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

constexpr float kShowOut = 0.65f, kShowSide = 0.5f;
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

class PhotoWallVisit : public Intention {
 public:
  char const* Id() const override { return "photo-wall"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.posture != Posture::Standing || w.busyMoving) return 0;
    V3 middle, facing;
    if (!PhotoWall::Where(middle, facing)) return 0;
    if (PhotoWall::Pictures() <= 0) {
      PhotoWall::Prepare();
      return 0;
    }
    auto& m = a.Feel();
    int wait = PhotoWall::Waiting();
    if (wait) PhotoWall::Prepare();
    float swap = wait == 2 ? 0.22f : wait == 1 ? 0.14f : 0.0f;
    return std::max(0.0f, 0.06f + swap + 0.22f * m.boredom + 0.12f * m.affection + 0.06f * m.valence - 0.15f * Tiredness(m.energy));
  }
  void Begin(Actor& a) override {
    PhotoWall::Where(middle, facing);
    V3 you = flat(a.PlayerHead());
    V3 side = v3(facing.z, 0, -facing.x);
    float s = dot(sub(you, flat(middle)), side) > 0 ? 1.0f : -1.0f;
    swapping = PhotoWall::Waiting() > 0, swapped = false;
    stand = add(flat(middle), add(mul(facing, swapping ? 0.52f : 0.75f), mul(side, (swapping ? 0.12f : 0.22f) * s)));
    a.WalkTo(stand, YawTo(stand, flat(middle)));
    phase = Phase::Walk, t = 0, looked = 0;
    pick = Rng::RangeInt(0, std::max(0, PhotoWall::Pictures() - 1));
    step = "going to the photos";
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().context != GameContext::Menu) return Status::Done;
    switch (phase) {
      case Phase::Walk:
        if (a.Moving() && t < 15) return Status::Running;
        if (t >= 15) return Status::Done;
        phase = Phase::Browse, t = 0, step = "looking at the photos";
        next = 0;
        return Status::Running;
      case Phase::Browse: {
        int n = PhotoWall::Pictures();
        if (n <= 0) return Status::Done;
        if (t >= next) {
          V3 at;
          int i = looked < 3 ? Rng::RangeInt(0, n - 1) : std::min(pick, n - 1);
          if (PhotoWall::Picture(i, at)) a.LookAt(at, Rng::Range(0.8f, 1.4f));
          next = t + Rng::Range(0.9f, 1.5f);
          int sw;
          if (looked >= 2 && swapping && !swapped && PhotoWall::SwapReady(sw) && PhotoWall::StartSwap(kSwapSeconds)) {
            phase = Phase::Swap, t = 0, pick = sw, swapped = true, step = "putting up a new photo";
            return Status::Running;
          }
          if (++looked > 3) {
            phase = Phase::Smile, t = 0;
            a.Face(Rng::Chance(0.25f) ? Expression::Shy : Expression::Joy, 0.7f, 2.5f);
            if (Rng::Chance(0.4f)) a.CloseEyes(0.6f);
          }
        }
        return Status::Running;
      }
      case Phase::Swap: {
        V3 at;
        if (PhotoWall::Picture(pick, at)) {
          V3 her = a.Position();
          V3 f = norm(flat(sub(middle, her)));
          bool right = dot(flat(sub(at, her)), v3(f.z, 0, -f.x)) >= 0;
          float w = smoothstep(std::min(1.0f, t / 0.35f)) * (t > kSwapSeconds - 0.1f ? smoothstep((kSwapSeconds + 0.3f - t) / 0.4f) : 1);
          a.PointAt(right, add(at, mul(facing, 0.07f)), w);
          if (t <= dt) a.LookAt(at, kSwapSeconds);
        }
        if (t < kSwapSeconds + 0.3f) return Status::Running;
        phase = Phase::Smile, t = 0;
        a.Face(Expression::Joy, 0.8f, 2.5f);
        Journal::Event("photowall_swap", {Journal::F("photo", PhotoWall::PictureId(pick))});
        return Status::Running;
      }
      case Phase::Smile: {
        if (t < 1.4f) return Status::Running;
        int n = PhotoWall::Pictures();
        pick = std::min(pick, n - 1);
        bool show = a.Now().sinceLookedAt < 3 && pick >= 0 && Rng::Chance(0.75f);
        int id = PhotoWall::PictureId(pick);
        Journal::Event("photowall", {Journal::F("photo", id), Journal::F("pointed", show)});
        if (!show) {
          return Status::Done;
        }
        std::string const& now = getPluginConfig().Character.GetValue();
        tag = Photos::Store().Who(id);
        whose = PhotoWho::Of(tag, now);
        bool other = whose == PhotoWho::Whose::Other || whose == PhotoWho::Whose::OtherWithYou;
        special = other && Rng::Chance(PhotoWho::kChance);
        dry = Characters::For(now).manner == Characters::Manner::Dry;
        line = PhotoWho::Line(tag, now, Content::Characters(), special, Rng::RangeInt(0, 99));
        V3 side = v3(facing.z, 0, -facing.x);
        float s = dot(sub(flat(a.PlayerHead()), flat(middle)), side) >= 0 ? 1.0f : -1.0f;
        V3 showAt = add(flat(middle), add(mul(facing, kShowOut), mul(side, kShowSide * s)));
        if (len(flat(sub(a.Position(), showAt))) > 0.12f) {
          a.WalkTo(showAt, YawTo(showAt, flat(middle)));
          phase = Phase::StepBack, t = 0, step = "stepping aside to show";
          return Status::Running;
        }
        return StartShowing(a);
      }
      case Phase::StepBack:
        if (a.Moving() && t < 3) return Status::Running;
        return StartShowing(a);
      case Phase::Look: {
        if (t < kLook) return ShowBody(a, t), Status::Running;
        return StartPoint(a);
      }
      case Phase::Point: {
        V3 at;
        if (special) return TickSpecialPoint(a, dt);
        if (t < 2.6f && PhotoWall::Picture(pick, at)) {
          V3 her = a.Position();
          V3 f = norm(flat(sub(middle, her)));
          bool right = dot(flat(sub(at, her)), v3(f.z, 0, -f.x)) >= 0;
          a.PointAt(right, at, smoothstep(std::min(1.0f, t / 0.4f)) * (t > 2.2f ? smoothstep((2.6f - t) / 0.4f) : 1));
          if (t > 1.3f && t - dt <= 1.3f) a.LookAt(at, 0.8f);
          if (t > 2.1f && t - dt <= 2.1f) a.LookAtPlayer(1.5f), a.Face(Expression::Joy, 0.85f, 2);
          return Status::Running;
        }
        return t < 3.6f ? Status::Running : Status::Done;
      }
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    if ((phase == Phase::Walk || phase == Phase::StepBack) && a.Moving()) a.WalkTo(a.Position(), YawTo(a.Position(), a.PlayerHead()));
  }
  float Cooldown() const override { return 420; }

 private:
  static constexpr float kLook = 1.4f;
  Status StartShowing(Actor& a) {
    V3 at;
    if (special && PhotoWall::Picture(pick, at)) {
      phase = Phase::Look, t = 0, step = "looking at another character's photo";
      a.LookAt(at, kLook + 1.4f);
      a.HeadTilt(dry ? -3.0f : -5.0f, Rng::Chance(0.5f) ? 10.0f : -10.0f, kLook + 0.6f);
      a.Face(dry ? Expression::Relaxed : Expression::Surprised, dry ? 0.35f : 0.5f, kLook);
      return Status::Running;
    }
    phase = Phase::Point, t = 0, step = whose == PhotoWho::Whose::Ours ? "a shared photo" : "showing a photo";
    PhotoWall::Point(pick, 3.2f);
    a.LookAtPlayer(1.2f);
    line.sound != PhotoWho::S::Count ? a.SayWithSound(line.text, (int)line.sound) : a.Say(line.text);
    return Status::Running;
  }
  Status StartPoint(Actor& a) {
    phase = Phase::Point, t = 0, step = "pointing at the other photo";
    PhotoWall::Point(pick, 3.6f);
    line.sound != PhotoWho::S::Count ? a.SayWithSound(line.text, (int)line.sound) : a.Say(line.text);
    return Status::Running;
  }
  Status TickSpecialPoint(Actor& a, float dt) {
    V3 at;
    if (t < 3.0f) ShowBody(a, kLook + t);
    if (t < 3.0f && PhotoWall::Picture(pick, at)) {
      V3 her = a.Position();
      V3 f = norm(flat(sub(middle, her)));
      bool right = dot(flat(sub(at, her)), v3(f.z, 0, -f.x)) >= 0;
      a.PointAt(right, at, smoothstep(std::min(1.0f, t / 0.45f)) * (t > 2.5f ? smoothstep((3.0f - t) / 0.5f) : 1));
      if (t > 1.5f && t - dt <= 1.5f) {
        a.LookAtPlayer(1.8f);
        bool withYou = whose == PhotoWho::Whose::OtherWithYou;
        a.Face(withYou ? (dry ? Expression::Shy : Expression::Pout) : (dry ? Expression::Smug : Expression::Joy), withYou ? 0.6f : 0.7f, 2.0f);
        if (withYou && dry) a.HeadTilt(3, 0, 1.2f);
      }
      return Status::Running;
    }
    return t < 4.0f ? Status::Running : Status::Done;
  }

  static constexpr float kChinBelow = 0.065f, kChinAhead = 0.035f;
  void ShowBody(Actor& a, float T) {
    V3 at;
    if (!PhotoWall::Picture(pick, at)) return;
    V3 her = a.Position(), f = norm(flat(sub(middle, her))), r = v3(f.z, 0, -f.x);
    float s = dot(flat(sub(at, her)), r) >= 0 ? 1.0f : -1.0f;
    float P = T - kLook;
    float out = P > 2.5f ? smoothstep((3.0f - P) / 0.5f) : 1;
    float look = smoothstep(std::min(1.0f, T / 0.8f)) * (1 - 0.6f * smoothstep(std::clamp(P / 0.6f, 0.0f, 1.0f)));
    float arm = smoothstep(std::clamp(P / 0.55f, 0.0f, 1.0f));
    V3 you = flat(sub(a.PlayerHead(), her));
    float toYou = std::atan2(dot(you, r), dot(you, f)) * 57.29578f;
    float glance = smoothstep(std::clamp((P - 1.5f) / 0.4f, 0.0f, 1.0f));
    Actor::UpperMove u;
    u.bow = 7 * look * out;
    u.pitch = 3 * look * out;
    u.hips = (0.012f * look + 0.022f * arm) * s * out;
    u.twist = ((5 * s * arm) * (1 - glance) + std::clamp(0.3f * toYou, -14.0f, 14.0f) * glance) * out;
    u.side = 2.5f * s * arm * (1 - glance) * out;
    u.lift[s > 0 ? 1 : 0] = 5 * arm * out;
    a.Upper(u);
    float other = smoothstep(std::clamp((T - 0.3f) / 0.6f, 0.0f, 1.0f)) * out;
    V3 chin;
    Q faceQ;
    if (other <= 0.01f) return;
    if (!dry && a.OwnChin(chin, faceQ)) a.HandAt(s < 0, add(chin, rot(faceQ, v3(0, -kChinBelow, kChinAhead))), other, -0.7f);
    else a.MoveHand(s < 0, dry ? v3(-s * 0.21f, -0.40f, -0.01f) : v3(-s * 0.035f, 0.03f, 0.19f), other, -0.5f);
  }

  enum class Phase { Walk, Browse, Swap, Smile, StepBack, Look, Point };
  PhotoWho::Tag tag;
  PhotoWho::Whose whose = PhotoWho::Whose::Unknown;
  bool special = false, dry = false;
  PhotoWho::Said line;
  static constexpr float kSwapSeconds = 1.5f;
  bool swapping = false, swapped = false;
  Phase phase = Phase::Walk;
  float t = 0, next = 0;
  int looked = 0, pick = 0;
  V3 middle{0, 0, 0}, facing{0, 0, 1}, stand{0, 0, 0};
};
PALSABER_INTENTION(PhotoWallVisit);
}
}
