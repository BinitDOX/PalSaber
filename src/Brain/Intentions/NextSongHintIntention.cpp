#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/MenuUi.hpp"
#include "Npc/Companion.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/NextSongHint.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace Drv = SaberPlayDriver;

constexpr char const* kId = "next-song-hint";
constexpr float kRepeatAfter = 20.0f;
constexpr float kNods = 1.3f;
constexpr float kAimFor = 2.0f, kShowFor = 4.4f;

int left = 0;
float dueAt = 0;
int askedAt = 0;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float Wrap(float a) { return std::remainder(a, 360.0f); }
float YawFrom(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

bool Wanted(Actor const& a) {
  if (left <= 0) return false;
  auto const& w = a.Now();
  if (w.context == GameContext::Menu && w.songEndCount == askedAt && Drv::PeekOffer().kind == Drv::OfferKind::Hand)
    return true;
  left = 0;
  return false;
}

class NextSong : public Intention {
 public:
  char const* Id() const override { return kId; }

  float Utility(Actor const& a) const override {
    if (!Wanted(a) || Clock() < dueAt || a.Now().busyMoving || MenuLaser::PointersTaken()) return 0;
    V3 p;
    return LevelPicker::NextSongSpot(p) ? 3.0f : 0.0f;
  }

  void Begin(Actor& a) override {
    asked = left > 0;
    shown = lookedBack = moved = false;
    t = 0;
    aimTimer = 0;
    wait = std::max(0.0f, asked ? std::min(dueAt - Clock(), kNods) : 0.0f);
    step = "about to point at the next song";
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().context != GameContext::Menu || (asked && !Wanted(a)) || MenuLaser::PointersTaken()) return Status::Done;
    if ((aimTimer -= dt) <= 0) {
      aimTimer = 0.25f;
      if (!LevelPicker::NextSongSpot(target, &what)) return Status::Done;
    }
    if (!shown) {
      if (t < wait || (a.Moving() && t < 10)) return Status::Running;
      if (a.Moving()) return Status::Done;
      if (!moved) {
        moved = true;
        if (Place(a)) return Status::Running;
      }
      shown = true;
      t = 0;
      aim = target;
      V3 to = sub(target, a.Position());
      float yaw = Yaw() * DEG;
      right = to.x * std::cos(yaw) - to.z * std::sin(yaw) >= 0;
      a.LookAt(target, kAimFor);
      a.Face(Expression::Joy, 0.7f, kShowFor);
      a.Line("song.next");
      MenuLaser::SetLaser(true);
      step = "pointing at the next song";
    }
    if (t >= kShowFor) return Status::Done;
    aim = lerp(aim, target, damp(8, dt));
    a.PointAt(right, aim, std::clamp(std::min(t / 0.35f, (kShowFor - t) / 0.4f), 0.0f, 1.0f));
    if (t >= kAimFor && !lookedBack) {
      lookedBack = true;
      a.LookAtPlayer(kShowFor - kAimFor + 1.5f);
      a.FaceMicro(MicroKind::BrowFlash);
      a.HeadTilt(0, Rng::Chance(0.5f) ? 8.0f : -8.0f, 1.6f);
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    MenuLaser::SetLaser(false);
    if (!asked || left <= 0) return;
    if (lookedBack) left--, dueAt = Clock() + kRepeatAfter;
    else dueAt = Clock() + 5;
  }

  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 1; }

 private:
  static float Yaw() {
    auto c = Companion::Instance();
    return c ? c->get_transform()->get_eulerAngles().y : 0.0f;
  }

  bool Place(Actor& a) {
    if (a.Now().posture != Posture::Standing) return false;
    V3 pos = a.Position(), head, fwd, spot = pos;
    float ignored;
    if (!MenuUi::PlayerView(head, fwd)) return false;
    bool step = MenuUi::Covering(pos, head) && MenuUi::RestSpot(pos, head, fwd, nullptr, spot, ignored);
    float toTarget = YawFrom(spot, target), toYou = Wrap(YawFrom(spot, head) - toTarget);
    if (!step && std::abs(Wrap(Yaw() - toTarget)) < 70) return false;
    a.WalkTo(spot, toTarget + std::clamp(toYou, -45.0f, 45.0f));
    return true;
  }

  V3 target{0, 1.4f, 3}, aim{0, 1.4f, 3};
  char const* what = "?";
  float t = 0, wait = 0, aimTimer = 0;
  bool asked = false, shown = false, lookedBack = false, moved = false, right = true;
};
PALSABER_INTENTION(NextSong);
}

void NextSongHint::Ask(int songEndCount, bool again) {
  left = 2;
  askedAt = songEndCount;
  dueAt = Clock() + (again ? kNods : 0);
  if (!again) return;
  auto comp = Companion::Instance();
  if (comp && comp->CurrentIntention() != kId) comp->ForceIntention(kId);
}
}
