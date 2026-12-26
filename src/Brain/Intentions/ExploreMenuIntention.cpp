#include "Brain/Intention.hpp"

#ifdef PALSABER_ACTOR_POINTING
#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/Personality.hpp"
#include "Core/MenuUi.hpp"
#include "Npc/MenuLaser.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float YawFrom(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

char const* LineFor(std::string const& what) {
  auto pick = [](char const* a, char const* b) { return Rng::Chance(0.5f) ? a : b; };
  if (what == "the leaderboard") return pick("who's on top?", "ooh, scores");
  if (what == "the results") return pick("how'd you do?", "let me see~");
  if (what == "the song details") return pick("what's this one?", "hmm, this one?");
  if (what == "the song list") return pick("so many songs...", "ooh...");
  if (what == "the song pack") return "a new pack?";
  if (what == "the player settings") return pick("what do these do?", "so many settings");
  if (what == "the settings") return "ooh, settings";
  if (what == "the campaign map") return "ooh, a map!";
  if (what == "online play") return "online? with others?";
  if (what == "a mod's menu") return pick("ooh, what's this?", "a mod?");
  if (what == "the main menu") return "hmm~";
  return "what's this?";
}

class ExploreMenu : public Intention {
 public:
  char const* Id() const override { return "explore-menu"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving) return 0;
    if (MenuLaser::PointersTaken()) return 0;
    auto const& m = a.Feel();
    float now = Clock();
    int count = MenuUi::NewViewCount();
    if (count != seenCount) {
      seenCount = count;
      float p = 0.15f + 0.35f * m.boredom + 0.15f * m.energy + 0.1f * m.arousal - 0.25f * Tiredness(m.energy) +
                (MenuUi::NewViewFirstTime() ? 0.15f : 0);
      if (MenuUi::SinceNewView() < 6 && Rng::Chance(std::clamp(p, 0.05f, 0.75f))) curiousUntil = now + 12;
    }
    float u = 0.01f + 0.3f * m.boredom * m.energy + 0.05f * m.arousal - 0.3f * Tiredness(m.energy);
    if (now < curiousUntil) u += 0.5f;
    if (w.posture == Posture::Seated) u *= 0.5f;
    return std::max(0.0f, u);
  }

  void Begin(Actor& a) override {
    t = glanceTimer = checkTimer = nodTimer = 0;
    glanceIndex = 0;
    lookOnly = pointed = lookedBack = false;
    cooldown = Rng::Range(50, 130);
    curiousUntil = 0;
    std::string want;
    V3 head, fwd;
    if (a.Now().context != GameContext::Menu || !MenuUi::PlayerView(head, fwd) || !MenuUi::PickTarget(want, head, target)) {
      a.Say("hm?");
      return Enter(Step::Finish, 0.3f);
    }
    a.LookAt(target.center, 1.5f);
    if (target.fresh) a.Face(Expression::Surprised, target.firstTime ? 0.5f : 0.3f, 1.2f);
    if (a.Now().posture == Posture::Seated) {
      V3 spot;
      float yaw;
      if (!MenuUi::StandSpot(target, head, fwd, a.Position(), spot, yaw)) {
        lookOnly = true;
        return StartPeek(a);
      }
      a.StandUp();
      Enter(Step::GetUp);
    } else {
      StartWalk(a);
    }
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    if ((checkTimer -= dt) <= 0 && step_ != Step::Return && step_ != Step::Finish) {
      checkTimer = 0.5f;
      V3 head, fwd;
      bool view = MenuUi::PlayerView(head, fwd);
      if (!MenuUi::StillShown(target) || MenuLaser::PointersTaken()) {
        a.Say(MenuLaser::PointersTaken() || Rng::Chance(0.5f) ? "huh" : "oh, it's gone");
        a.Face(Expression::Relaxed, 0.4f, 1.2f);
        StartReturn(a, false);
        return Status::Running;
      }
      if (step_ == Step::Peek && view && MenuUi::Blocking(a.Position(), head, fwd)) {
        a.Say("oops, sorry");
        a.LookAtPlayer(1);
        StartReturn(a, true);
        return Status::Running;
      }
    }

    switch (step_) {
      case Step::GetUp:
        if (!a.Moving()) StartWalk(a);
        else if (t > 8) Enter(Step::Finish, 0);
        break;

      case Step::Walk:
        if ((glanceTimer -= dt) <= 0) {
          glanceTimer = Rng::Range(1.0f, 2.0f);
          a.LookAt(target.center, 0.8f);
        }
        if (!a.Moving() || t > 12) StartPeek(a);
        break;

      case Step::Peek:
        PeekTick(a, dt);
        break;

      case Step::Return:
        if (!a.Moving() || t > 12) Enter(Step::Finish, 0);
        break;

      case Step::Finish:
        if (t >= finishAfter) return Status::Done;
        break;
    }
    return Status::Running;
  }

  bool Interruptible() const override { return step_ == Step::Finish; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return cooldown; }

 private:
  enum class Step { GetUp, Walk, Peek, Return, Finish };

  void Enter(Step s, float finishDelay = 0) {
    step_ = s;
    t = 0;
    finishAfter = finishDelay;
    static char const* names[] = {"getting up", "walking over", "peeking", "walking back", "done"};
    step = names[(int)s];
    if (s == Step::Peek && !target.what.empty()) step += " at " + target.what;
  }

  void StartWalk(Actor& a) {
    V3 head, fwd, spot;
    float yaw = 0;
    if (!MenuUi::PlayerView(head, fwd) || !MenuUi::StandSpot(target, head, fwd, a.Position(), spot, yaw)) {
      if (MenuUi::PlayerView(head, fwd) && MenuUi::Covering(a.Position(), head)) {
        a.Say("oh, let me move");
        return StartReturn(a, false);
      }
      lookOnly = true;
      return StartPeek(a);
    }
    a.WalkTo(spot, yaw);
    Enter(Step::Walk);
  }

  void StartPeek(Actor& a) {
    Enter(Step::Peek);
    auto const& m = a.Feel();
    peekFor = Rng::Range(5, 9) + 4 * m.boredom + (target.fresh ? 2 : 0) - (lookOnly ? 2 : 0);
    leanPitch = Rng::Range(9, 15);
    leanRoll = (Rng::Chance(0.5f) ? 1 : -1) * Rng::Range(4, 9);
    a.HeadTilt(leanPitch, leanRoll, peekFor);
    a.Face(target.fresh && target.firstTime ? Expression::Surprised : Rng::Chance(0.5f) ? Expression::Smug
                                                                                         : Expression::Relaxed,
           0.45f, peekFor + 0.5f);
    if (Rng::Chance(0.6f)) a.Say(LineFor(target.what));
    float shy = CurrentPersonality().shyness;
    pointAt = Rng::Chance((0.3f + 0.3f * m.arousal) * (1 - 0.6f * shy)) ? Rng::Range(1.5f, std::max(2.0f, peekFor - 3))
                                                                          : -1;
    pointFor = Rng::Range(1.2f, 2.0f);
    lookBackAt = Rng::Chance(0.45f) ? peekFor - Rng::Range(1.2f, 2.0f) : -1;
    glanceIndex = 0;
    glanceTimer = 0;
  }

  void PeekTick(Actor& a, float dt) {
    if ((glanceTimer -= dt) <= 0) {
      if (glanceIndex >= target.glances.size()) {
        glanceIndex = 0;
        if (target.list) MenuUi::RefreshGlances(target);
      }
      glancePoint = target.glances.empty() ? target.center : target.glances[glanceIndex++];
      float dwell = target.list ? Rng::Range(0.35f, 0.7f) : Rng::Range(0.7f, 1.4f);
      if (Rng::Chance(0.15f)) {
        dwell += 0.8f;
        a.HeadTilt(leanPitch + 7, leanRoll, 0.35f);
        nodTimer = 0.35f;
      }
      glanceTimer = dwell;
      a.LookAt(glancePoint, dwell + 0.2f);
    }
    if (nodTimer > 0 && (nodTimer -= dt) <= 0) a.HeadTilt(leanPitch, leanRoll, std::max(0.5f, peekFor - t));

    if (pointAt >= 0 && t >= pointAt && t < pointAt + pointFor) {
      if (!pointed) {
        pointed = true;
        a.Say(Rng::Chance(0.5f) ? "ooh, this one?" : "look~");
        a.Face(Expression::Joy, 0.6f, pointFor + 0.5f);
        glanceTimer = pointFor;
      }
      V3 pos = a.Position(), dir = flat(sub(target.center, pos)), right = v3(dir.z, 0, -dir.x);
      bool rightHand = dot(sub(glancePoint, pos), right) >= 0;
      float k = t - pointAt, w = std::min({1.0f, k / 0.35f, (pointFor - k) / 0.35f});
      a.PointAt(rightHand, glancePoint, std::max(0.0f, w));
    }

    if (lookBackAt >= 0 && t >= lookBackAt && !lookedBack) {
      lookedBack = true;
      a.LookAtPlayer(1.3f);
      a.Face(Expression::Joy, 0.5f, 1.5f);
      glanceTimer = 1.3f;
    }

    if (t >= peekFor) {
      a.Feel().On(target.fresh ? Feel::ExploredFresh : Feel::Explored, CurrentPersonality().mood);
      a.Face(Expression::Relaxed, 0.4f, 1.5f);
      V3 head, fwd;
      bool covering = !MenuUi::PlayerView(head, fwd) || MenuUi::Covering(a.Position(), head);
      if (lookOnly && !covering) return Enter(Step::Finish, 0.3f);
      if (covering || Rng::Chance(0.6f)) StartReturn(a, false);
      else Enter(Step::Finish, 0.3f);
    }
  }

  void StartReturn(Actor& a, bool hurry) {
    a.HeadTilt(0, 0, 0);
    V3 head, fwd, spot;
    float yaw = 0;
    bool view = MenuUi::PlayerView(head, fwd);
    if (!view) head = a.PlayerHead();
    V3 pos = a.Position();
    if (a.Now().posture == Posture::Seated) return Enter(Step::Finish, 0.3f);
    bool blocking = view && MenuUi::Covering(pos, head);
    if (lookOnly && !blocking) return Enter(Step::Finish, 0.3f);
    if (!view || (!MenuUi::RestSpot(pos, head, fwd, &target, spot, yaw) &&
                  !MenuUi::RestSpot(pos, head, fwd, nullptr, spot, yaw))) {
      if (blocking) ((void)0);
      return Enter(Step::Finish, 0.3f);
    }
    a.WalkTo(spot, yaw);
    if (hurry) a.SetWalkSpeed(1.4f);
    Enter(Step::Return);
  }

 public:
  void End(Actor& a) override {
    a.Face(Expression::Neutral);
    a.HeadTilt(0, 0, 0);
    step_ = Step::Finish;
  }

 private:

  Step step_ = Step::Finish;
  MenuUi::Target target;
  float t = 0, finishAfter = 0, glanceTimer = 0, checkTimer = 0, nodTimer = 0;
  float peekFor = 6, leanPitch = 12, leanRoll = 5, pointAt = -1, pointFor = 1.5f, lookBackAt = -1;
  float cooldown = 60;
  size_t glanceIndex = 0;
  V3 glancePoint{0, 1.4f, 3};
  bool lookOnly = false, pointed = false, lookedBack = false;
  mutable int seenCount = 0;
  mutable float curiousUntil = 0;
};
PALSABER_INTENTION(ExploreMenu);
}
}
#endif
