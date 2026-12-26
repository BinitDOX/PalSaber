#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"

#ifdef PALSABER_ACTOR_POINTING
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "Config.hpp"
#include "Core/LevelPicker.hpp"
#include "Npc/Duel.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

constexpr float kCountdown = 5.0f;
constexpr float kBrowseTimeout = 30.0f;
constexpr float kRepeatSeconds = 600;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }

bool UiFree(bool strict) {
  bool menu = LevelPicker::InMainMenu(), solo = !menu && LevelPicker::SoloOpen();
  if (!menu && !solo) return false;
  if (MenuLaser::ModalOpen()) return false;
  return !strict || MenuLaser::SincePlayerInput() > (menu ? 20 : 45);
}

struct SelectResult {
  bool done = false, ok = false;
  std::string why;
};

class PickSong : public Intention {
 public:
  char const* Id() const override { return "pick-song"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving) return 0;
    if (Clock() - lastBeganAt < kRepeatSeconds) return 0;
    if (HandOver::Claimed()) return 0;
    if (Duel::Armed() && Duel::Challenger() == Duel::Who::You) return 0;
    if (w.sinceSongEnded < 30) return 0;
    auto const& m = a.Feel();
    if (m.affection < 0.3f) return 0;
    float u = 0.02f + 0.45f * m.mischief * m.boredom + 0.2f * (m.affection - 0.5f) + 0.1f * m.arousal -
              0.3f * Tiredness(m.energy);
    if (u <= 0) return 0;
    return UiFree(true) ? u : 0;
  }

  void Begin(Actor& a) override {
    lastBeganAt = beganAt = Clock();
    t = 0;
    picks.clear();
    next = 0;
    waited = 0;
    result.reset();
    started = aimValid = false;
    forSaber = SaberPlayDriver::PeekOffer().kind == SaberPlayDriver::OfferKind::Hand;
    holds = forSaber && HandOver::InHerHand() >= 0 && MenuHandles::Hers(HandOver::InHerHand());
    pointRight = !(holds && HandOver::InHerHand() == 0);
    cancelBase = LevelPicker::CancelCount();
    MenuLaser::CancelPressed();
    if (a.Now().context != GameContext::Menu || !UiFree(false)) {
      a.Say("...later");
      return Enter(Step::Finish, 0.5f);
    }
    a.Face(Rng::Chance(0.5f) ? Expression::Joy : Expression::Smug, 0.7f, 2);
    a.Say(Rng::Chance(0.5f) ? "my turn~" : "ooh, let me pick!");
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      Enter(Step::GetUp);
    } else {
      StartWalk(a);
    }
  }

  Status Tick(Actor& a, float dt) override {
    if (step_ == Step::Countdown && !forSaber && HandOver::HeldOut(0.1f) && waited < 5) waited += dt;
    else t += dt;
    bool cancel = MenuLaser::CancelPressed() || LevelPicker::CancelCount() != cancelBase ||
                  (holds && !started && SaberPlayDriver::PeekOffer().kind == SaberPlayDriver::OfferKind::None);
    if (cancel) holds = false;
    bool beforeTake = step_ == Step::GetUp || step_ == Step::Walk || step_ == Step::Ask;
    if (cancel && beforeTake) {
      NeverMind(a);
    } else if (cancel && step_ != Step::Pout && step_ != Step::GiveUp && step_ != Step::Started &&
               step_ != Step::Finish) {
      StartPout(a);
    }

    switch (step_) {
      case Step::GetUp:
        if (!StillFree(a, dt)) break;
        if (!a.Moving()) StartWalk(a);
        else if (t > 8) NeverMind(a);
        break;

      case Step::Walk:
        if (StillFree(a, dt) && holds && (!a.Moving() || t > 12)) {
          TakeOver(a);
        } else if (step_ == Step::Walk && StillFree(a, dt) && (!a.Moving() || t > 12)) {
          Enter(Step::Ask, 0);
          if (!MenuLaser::PlayerController(true, askHand)) askHand = add(a.PlayerHead(), v3(0.15f, -0.45f, 0.2f));
          a.LookAtPlayer(1.5f);
          a.Face(Expression::Joy, 0.8f, 1.5f);
          a.Say("gimme~");
        }
        break;

      case Step::Ask: {
        if (!StillFree(a, dt)) break;
        a.PointAt(false, askHand, std::min(1.0f, t / 0.4f));
        if (MenuHandles::AnyHers() && !holds) {
          if (t > 6) NeverMind(a);
        } else if (t > 1.3f) {
          checkTimer = 0;
          if (StillFree(a, dt)) TakeOver(a);
        }
        break;
      }

      case Step::Browse: {
        MenuLaser::TakePointers();
        AimAtFocus(a, dt);
        if (result && result->done) {
          bool ok = result->ok;
          std::string why = result->why;
          result.reset();
          if (!ok && (why == "a level started" || !UiFree(false))) {
            MenuLaser::Reset();
            Enter(Step::Finish, 0);
          } else if (ok) {
            StartCountdown(a);
          } else if (!TryNext(a)) {
            StartGiveUp(a, "can't decide...");
          }
        } else if (t > kBrowseTimeout) {
          StartGiveUp(a, "hmm...");
        }
        break;
      }

      case Step::Countdown: {
        MenuLaser::TakePointers();
        AimAtFocus(a, dt);
        int n = 3 - (int)std::floor(t - (kCountdown - 3));
        if (t < kCountdown - 3) MenuLaser::ShowText(nameLabel);
        else MenuLaser::ShowText(n >= 3 ? "3" : n == 2 ? "2" : "1");
        if (n != lastCount) {
          lastCount = n;
          float excited = std::clamp(t / kCountdown, 0.0f, 1.0f);
          a.Face(excited > 0.75f ? Expression::Surprised : Expression::Joy, 0.6f + 0.4f * excited, 0);
          if (t > kCountdown - 3 && Rng::Chance(0.5f)) a.LookAtPlayer(0.6f);
        }
        if ((checkTimer -= dt) <= 0 || t >= kCountdown) {
          checkTimer = 0.25f;
          if (!LevelPicker::Selected(pick)) {
            StartGiveUp(a, "eh?");
            break;
          }
        }
        if (t >= kCountdown) {
          MenuLaser::HideText();
          if (LevelPicker::StartSelected(pick)) {
            started = true;
            MenuLaser::ResetForMap();
            a.Face(Expression::Joy, 1, 3);
            a.Say("let's go!");
            a.Feel().mischief = std::max(0.0f, a.Feel().mischief - 0.2f);
            a.Feel().On(Feel::PickedASong, {});
            Enter(Step::Started);
          } else {
            StartGiveUp(a, "huh, it won't start");
          }
        }
        break;
      }

      case Step::Started:
        if (t > 4) Enter(Step::Finish, 0);
        break;

      case Step::Pout:
      case Step::GiveUp:
        if (t > 1.8f) Enter(Step::Finish, 0);
        break;

      case Step::Finish:
        if (t >= finishAfter) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (!started && (result || step_ == Step::Countdown || step_ == Step::Browse)) OwnCancel();
    result.reset();
    MenuLaser::Reset();
    started = false;
    step_ = Step::Finish;
  }

  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return forSaber || holds || step_ == Step::Started ? LeaveIt::Busy : LeaveIt::Now; }
  float Cooldown() const override { return kRepeatSeconds; }

 private:
  enum class Step { GetUp, Walk, Ask, Browse, Countdown, Started, Pout, GiveUp, Finish };

  void Enter(Step s, float finishDelay = 0) {
    step_ = s;
    t = 0;
    lastCount = -1;
    finishAfter = finishDelay;
    static char const* names[] = {"getting up", "walking over", "asking for the pointers", "browsing", "countdown",
                                  "starting",   "pouting",      "giving up",                "done"};
    step = names[(int)s];
  }

  bool StillFree(Actor& a, float dt) {
    if (!forSaber && HandOver::HeldOut()) {
      a.StopHere();
      a.LookAtPlayer(2);
      a.Face(Expression::Joy, 0.6f, 1.5f);
      a.Say(Rng::Chance(0.5f) ? "oh! for me?" : "ooh, what is it~?");
      Enter(Step::Finish, 0.3f);
      return false;
    }
    if ((checkTimer -= dt) > 0) return true;
    checkTimer = 0.25f;
    if (UiFree(false) && MenuLaser::SincePlayerInput() > Clock() - beganAt - 0.25f) return true;
    NeverMind(a);
    return false;
  }

  void NeverMind(Actor& a) {
    a.Say("oh, never mind");
    a.Face(Expression::Relaxed, 0.5f, 1.5f);
    Enter(Step::Finish, 0.8f);
  }

  void StartWalk(Actor& a) {
    V3 head = a.PlayerHead();
    V3 spot = v3(head.x + 0.75f, 0, head.z + 0.35f);
    V3 screens = a.MenuScreens();
    float yaw = std::atan2(screens.x - spot.x, screens.z - spot.z) * RAD;
    a.WalkTo(spot, yaw);
    Enter(Step::Walk);
  }

  void TakeOver(Actor& a) {
    bool openOne = holds && LevelPicker::OpenNow(pick) && LevelPicker::CanStart(pick) && !LevelPicker::CantJoin(pick);
    picks = openOne ? std::vector<LevelPicker::Pick>{} : LevelPicker::Candidates(forSaber || Duel::Armed() ? 12 : 4);
    next = 0;
    if (!holds && MenuHandles::InHerRightHand() < 0)
      for (int hand : {1, 0})
        if (MenuHandles::Take(hand, 1)) break;
    MenuLaser::TakePointers();
    MenuLaser::SetLaser(true);
    LevelPicker::Begin();
    a.Face(Expression::Joy, 0.9f, 1.5f);
    a.Say(holds ? "then I'll pick!" : "hehe, mine now");
    if (openOne) {
      return StartCountdown(a);
    }
    if (!TryNext(a)) StartGiveUp(a, "hmm, nothing to pick?");
  }

  void StartCountdown(Actor& a) {
    Enter(Step::Countdown);
    nameLabel = "<size=60%><noparse>" + SongName::NoTags(pick.songName) + "</noparse></size>";
    checkTimer = 0;
    a.LookAtPlayer(1.2f);
    a.Face(Expression::Joy, 0.6f, 0);
    a.Say(pick.reason.empty() ? "this one!" : pick.reason + "!");
  }

  bool TryNext(Actor& a) {
    while (next < picks.size()) {
      pick = picks[next++];
      if ((forSaber || Duel::Armed()) && LevelPicker::CantJoin(pick)) {
        continue;
      }
      auto r = std::make_shared<SelectResult>();
      auto name = pick.Describe();
      bool ok = LevelPicker::RunSelect(
          pick,
          [r, name](bool ok, std::string const& why) {
            r->done = true;
            r->ok = ok;
            r->why = why;
            if (!ok) ((void)0);
          },
          true);
      if (ok) {
        result = r;
        Enter(Step::Browse);
        a.Say("hmm...");
        return true;
      }
    }
    return false;
  }

  void AimAtFocus(Actor& a, float dt) {
    V3 target;
    if (!LevelPicker::Focus(target)) target = a.MenuScreens();
    if (!aimValid) aim = target;
    aimValid = true;
    aim = lerp(aim, target, damp(7, dt));
    a.PointAt(pointRight, aim, 1);
    gazeTimer -= dt;
    if (gazeTimer <= 0) {
      gazeTimer = 0.3f;
      a.LookAt(aim, 0.5f);
    }
  }

  void StartPout(Actor& a) {
    OwnCancel();
    MenuLaser::Reset();
    a.Face(Expression::Angry, 0.6f, 2.2f);
    a.Say(Rng::Chance(0.5f) ? "hmph..." : "fine, fine");
    a.LookAtPlayer(2);
    a.Feel().On(Feel::SongPickFight, {});
    Enter(Step::Pout);
  }

  void StartGiveUp(Actor& a, char const* line) {
    OwnCancel();
    MenuLaser::Reset();
    a.Face(Expression::Sad, 0.5f, 2);
    a.Say(line);
    a.LookAtPlayer(1.5f);
    Enter(Step::GiveUp);
  }

  void OwnCancel() {
    result.reset();
    LevelPicker::CancelPending();
    cancelBase = LevelPicker::CancelCount();
  }

  static inline float lastBeganAt = -1e9f;
  Step step_ = Step::Finish;
  float waited = 0;
  float t = 0, finishAfter = 0, gazeTimer = 0, beganAt = 0, checkTimer = 0;
  V3 askHand{0, 1.2f, 0.3f};
  std::string nameLabel;
  int cancelBase = 0, lastCount = -1;
  std::vector<LevelPicker::Pick> picks;
  size_t next = 0;
  LevelPicker::Pick pick;
  std::shared_ptr<SelectResult> result;
  bool started = false, forSaber = false, holds = false, pointRight = true;
  V3 aim{0, 1.4f, 3};
  bool aimValid = false;
};
PALSABER_INTENTION(PickSong);
}
}
#endif
