#include <string>

#include "Brain/Intention.hpp"
#include "Brain/SongEndHandBack.hpp"
#include "Core/Context.hpp"
#include "Core/MenuUi.hpp"
#include "Npc/MenuHandles.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace SongEndHandBack {
namespace {
constexpr float kFresh = 12;
struct Kept {
  bool on = false, herRight = true;
  float at = -99;
};
Kept kept[2];
float placedAt = -99;
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
}
void Carry(int playerHand, bool herRight) {
  if (playerHand != 0 && playerHand != 1) return;
  kept[playerHand] = {true, herRight, Now()};
}
void Clear() { kept[0].on = kept[1].on = false, placedAt = -99; }
void Drop(int playerHand) {
  if (playerHand == 0 || playerHand == 1) kept[playerHand].on = false;
}
void PlacedBeside() { placedAt = Now(); }
bool HerRight(int hand) { return kept[hand].herRight; }
bool Carried(int hand) { return kept[hand].on && Now() - kept[hand].at < kFresh + 30; }
bool Carrying() { return Carried(0) || Carried(1); }
bool Pending() {
  return (Carried(0) || Carried(1)) && Now() - placedAt < kFresh && Context::Current() == GameContext::Menu;
}
}

namespace {
namespace S = SongEndHandBack;
constexpr float kTryFor = 1.2f;

class SongEndHandBackIntention : public Intention {
 public:
  char const* Id() const override { return "song-end-hand-back"; }
  float Utility(Actor const& a) const override { return a.Now().context == GameContext::Menu && S::Pending() ? 7.0f : 0.0f; }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 0; }

  void Begin(Actor& a) override {
    t = 0, phase = Phase::Take, views = MenuUi::NewViewCount();
    for (int h : {0, 1}) mine[h] = false, want[h] = S::Carried(h);
    Take();
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    bool left = MenuUi::NewViewCount() != views;
    switch (phase) {
      case Phase::Take:
        Take();
        if ((want[0] || want[1]) && t < kTryFor) return Status::Running;
        if (!mine[0] && !mine[1]) return Status::Done;
        a.Face(Expression::Joy, 0.9f, 3);
        a.LookAtPlayer(2.5f);
        wait = Rng::Range(0.6f, 1.1f), t = 0, phase = Phase::Hold;
        return Status::Running;
      case Phase::Hold:
        if (!Still()) return Status::Done;
        if (left) {
          MenuHandles::PutBackNow();
          return Status::Done;
        }
        if (t < wait) return Status::Running;
        a.Say(Rng::Chance(0.5f) ? "here~ thanks for lending it!" : "your saber~ that was fun!");
        a.LookAtPlayer(2);
        for (int h : {0, 1})
          if (mine[h]) MenuHandles::GiveBack(h);
        t = 0, phase = Phase::Back;
        return Status::Running;
      case Phase::Back:
        if (left && Still()) {
          MenuHandles::PutBackNow();
        }
        return Still() && t < 8 ? Status::Running : Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    if (Still()) GiveBackNow();
    S::Clear();
  }

 private:
  enum class Phase { Take, Hold, Back };
  void Take() {
    for (int h : {0, 1}) {
      if (!want[h]) continue;
      if (MenuHandles::Take(h, S::HerRight(h) ? 1 : 0, true)) {
        MenuHandles::HoldFor(h, 8);
        mine[h] = true, want[h] = false;
      } else if (MenuHandles::Hers(h)) {
        want[h] = false;
      } else if (t >= kTryFor && MenuHandles::LastWhy().find("asleep") != std::string::npos) {
        want[h] = false;
      } else if (t >= kTryFor) {
        want[h] = false;
      }
    }
  }
  bool Still() const { return (mine[0] && MenuHandles::Hers(0)) || (mine[1] && MenuHandles::Hers(1)); }
  void GiveBackNow() {
    for (int h : {0, 1})
      if (mine[h] && MenuHandles::Hers(h)) MenuHandles::GiveBack(h);
  }
  Phase phase = Phase::Take;
  float t = 0, wait = 1;
  int views = 0;
  bool mine[2] = {false, false}, want[2] = {false, false};
};
PALSABER_INTENTION(SongEndHandBackIntention);
}
}
