#include <algorithm>
#include <cmath>

#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Tired.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Duel.hpp"
#include "Npc/DuelHud.hpp"
#include "Npc/DuelPlay.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/HeadNo.hpp"
#include "Npc/HideSeek.hpp"
#include "Npc/Photos.hpp"
#include "Npc/Tips.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Time.hpp"
#include "Npc/NoGesture.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float lastChallenge = -1e9f;
float challengeOpenUntil = -1e9f;
bool HerChallengeOpen() { return Now() < challengeOpenUntil; }
float laterAt = -1e9f;
bool laterOwed = false;

void Bow(Actor& a, float t, float length, bool deep) {
  float k = std::clamp(std::min(t / 0.6f, (length - t) / 0.6f), 0.0f, 1.0f);
  k = k * k * (3 - 2 * k);
  V3 to = flat(sub(a.PlayerHead(), a.Position()));
  to = len(to) > 0.05f ? norm(to) : v3(0, 0, 1);
  HideSeek::Pose(0.03f * k, mul(to, (deep ? 0.24f : 0.14f) * k), 0);
  if (t < 0.1f) a.HeadTilt(deep ? 34.0f : 22.0f, 0, length - 0.5f);
}

bool CanDuel(Actor const& a) {
  auto const& w = a.Now();
  return w.context == GameContext::Menu && !w.busyMoving && !a.Lying() && w.posture == Posture::Standing;
}

class DuelAnswer : public Intention {
 public:
  char const* Id() const override { return "duel-answer"; }
  float Utility(Actor const&) const override { return 0; }
  LeaveIt ForYou(Actor const&) const override {
    if (accept) return HandOver::OfferWaits() ? LeaveIt::Soon : LeaveIt::Own;
    return t > 1.2f ? LeaveIt::Now : LeaveIt::Soon;
  }
  void Begin(Actor& a) override {
    t = 0, bowAt = -1, rose = turned = false;
    a.Nudge("a bow");
    Duel::YouBowed(99);
    auto const& m = a.Feel();
    bool again = laterOwed && Now() - laterAt > 60;
    herOpen = HerChallengeOpen();
    if (herOpen) Duel::AnswerWindow(0), challengeOpenUntil = -1e9f, Tired::Agreed("duel");
    float yes = herOpen || Tired::MustSayYes("duel", m.energy) ? 1.0f : 1 - Tired::MoodNo(1 - std::clamp(0.72f + 0.15f * m.energy + 0.1f * m.mischief + 0.05f * m.affection + (again ? 0.15f : 0), 0.35f, 0.95f), m.energy);
    accept = Rng::Chance(yes);
    auto tired = accept && !herOpen ? Tired::Ask(a, "duel") : Tired::Answer::Fine;
    if (tired == Tired::Answer::TooTired) accept = false;
    grudging = tired == Tired::Answer::Rested;
    seated = a.Now().posture != Posture::Standing;
    a.LookAtPlayer(4);
    if (!seated && (a.Moving() || !a.FacesPlayer())) TurnToYou(a);
    if (tired == Tired::Answer::TooTired) {
      Later(a, true);
    } else if (tired != Tired::Answer::Fine) {
    } else if (accept) {
      a.Face(Expression::Joy, 0.6f, 1.2f);
      a.FaceMicro(MicroKind::BrowFlash);
      if (again) a.Line("duel.promised.yes");
    } else {
      Later(a, false, Tired::Refused("duel") >= 2);
    }
    if (accept && seated) {
      a.StandUp(), rose = true;
    }
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (!accept) return t > 2.8f ? Status::Done : Status::Running;
    if (bowAt < 0) {
      bool up = a.Now().posture == Posture::Standing && !a.Moving();
      if (!up && !a.Moving() && !rose) return rose = true, turned = false, a.StandUp(), Status::Running;
      if (up && !turned && !a.FacesPlayer()) return TurnToYou(a), Status::Running;
      if (!up && t < 5) return Status::Running;
      if (!up) {
        a.Lean(16);
      }
      bowAt = t + 0.2f;
    }
    float b = t - bowAt;
    if (b < 0) return Status::Running;
    if (b > 0.4f && b < 2.6f) Bow(a, b - 0.4f, 2.2f, true);
    if (b > 2.6f && !said) {
      said = true;
      laterOwed = false;
      if (herOpen) {
        a.Line("duel.pick"), a.Face(Expression::Joy, 0.8f, 2);
        Duel::Arm(Duel::Who::Her);
      } else {
        if (!grudging) a.Line("duel.yes"), a.Face(Expression::Smug, 0.6f, 2.5f);
        Duel::Arm(Duel::Who::You);
      }
    }
    if (b > 4 && herOpen)
      if (auto c = Companion::Instance()) c->ForceIntention("pick-song");
    return b > 4 ? Status::Done : Status::Running;
  }
  void End(Actor&) override { said = false; }
  float Cooldown() const override { return 5; }
  bool Interruptible() const override { return false; }

 private:
  void TurnToYou(Actor& a) {
    turned = true;
    V3 here = a.Position(), you = a.PlayerHead();
    a.WalkStraightTo(here, std::atan2(you.x - here.x, you.z - here.z) * RAD, 1);
  }
  void Later(Actor& a, bool tiredShown, bool again = false) {
    float night = a.Now().nightFactor;
    bool tomorrow = night > 0.5f && Rng::Chance(0.7f);
    laterAt = Now(), laterOwed = true;
    if (!tiredShown) {
      a.Face(night > 0.5f ? Expression::Sleepy : Expression::Shy, 0.5f, 2.5f);
      a.SayNo(night > 0.5f ? NoGesture::Mood::Tired : NoGesture::Mood::Playful);
    }
    a.Line(again ? "tired.still" : tomorrow ? "duel.no.tomorrow" : "duel.no", {}, !tiredShown);
  }
  float bowAt = -1;
  bool seated = false, rose = false, turned = false;
  float t = 0;
  bool accept = false, said = false, grudging = false, herOpen = false;
};
PALSABER_INTENTION(DuelAnswer);

class DuelChallenge : public Intention {
 public:
  char const* Id() const override { return "duel-challenge"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    bool owed = laterOwed && Now() - laterAt > 180;
    if (!CanDuel(a) || HandOver::Claimed() || Duel::Armed() || (Now() - lastChallenge < 900 && !owed) || w.sinceSongEnded < 30 || w.sinceLookedAt > 3) return 0;
    auto const& m = a.Feel();
    return std::max(0.0f, -0.12f + 0.3f * m.mischief * m.energy + 0.1f * m.arousal - 0.3f * Tiredness(m.energy) + (owed ? 0.3f + 0.2f * m.energy : 0));
  }
  void Begin(Actor& a) override {
    t = 0, answered = false, lastChallenge = Now();
    headNo.Reset();
    wait = 9.5f + Tips::ExtraWaitFor("ask:duel");
    challengeOpenUntil = Now() + wait;
    Duel::AnswerWindow(wait);
    Duel::YouBowed(99);
    a.LookAtPlayer(8);
    a.Face(Expression::Smug, 0.5f, 3);
    if (laterOwed) a.Line("duel.promised");
    laterOwed = false;
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (t < 2.4f) Bow(a, t, 2.4f, false);
    if (t > 0.8f && t < 2.6f && !said) {
      said = true;
      a.Line("duel.ask");
    }
    if (!answered && t > 1.0f && Duel::YouBowed(t)) {
      answered = true, at = t;
      a.Face(Expression::Joy, 0.8f, 2);
      a.Line("duel.pick");
      Duel::Arm(Duel::Who::Her);
      challengeOpenUntil = -1e9f, Duel::AnswerWindow(0);
    }
    if (!answered && said && SaidNo(a, dt)) {
      challengeOpenUntil = -1e9f, Duel::AnswerWindow(0);
      a.Face(Expression::Relaxed, 0.4f, 1.8f);
      a.Line("seek.no");
      return Status::Done;
    }
    if (answered && t - at > 1.6f) {
      if (auto c = Companion::Instance()) c->ForceIntention("pick-song");
      return Status::Done;
    }
    if (!answered && t > wait - 0.5f) {
      a.Face(Expression::Relaxed, 0.4f, 1.5f);
      a.Line("duel.scared");
      return Status::Done;
    }
    return Status::Running;
  }
  void End(Actor&) override { said = false; }
  float Cooldown() const override { return 60; }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override {
    return HandOver::OfferWaits() ? LeaveIt::Now : LeaveIt::Own;
  }

 private:
  bool SaidNo(Actor& a, float dt) {
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    return headNo.Said(head, fwd, add(a.Position(), v3(0, 1.3f, 0)), dt);
  }
  HeadNo headNo;
  float t = 0, at = 0, wait = 9.5f;
  bool answered = false, said = false;
};
PALSABER_INTENTION(DuelChallenge);

class DuelResult : public Intention {
 public:
  char const* Id() const override { return "duel-result"; }
  float Utility(Actor const& a) const override { return a.Now().context == GameContext::Menu && Duel::HasResult() && !a.Lying() ? 5 : 0; }
  void Begin(Actor& a) override {
    t = 0, step = 0, pointFor = 0, lookBack = 0;
    Duel::TakeResult(r);
    auto const& m = a.Feel();
    float d = r.her - r.you;
    if (!r.herPlayed && !r.youFailed) outcome = 2;
    else if (r.herFailed && r.youFailed)
      outcome = std::abs(r.youStoppedAt - r.herRanOutAt) < 0.5f ? 0 : r.youStoppedAt > r.herRanOutAt ? 1 : -1;
    else if (r.her < 0 && r.you < 0) outcome = 0;
    else if (r.her < 0 || r.herFailed) outcome = 1;
    else if (r.you < 0 || r.youFailed) outcome = -1;
    else outcome = std::abs(d) < 0.15f ? 0 : d > 0 ? -1 : 1;
    close = r.you >= 0 && r.her >= 0 && std::abs(d) < 2;
    teasing = Rng::Chance(0.25f + 0.5f * m.mischief), gracious = Rng::Chance(0.35f + 0.5f * m.affection);
    auto pct = [](float p, bool failed) { return failed ? std::string("failed") : p >= 0 ? fmt::format("{:.1f}%", p) : std::string("none"); };
    std::string how = teasing && gracious ? " (teasing, gracious)" : teasing ? " (teasing)" : gracious ? " (gracious)" : "";
    std::string who = DuelHud::HerName();
    std::string verdict = outcome == 2                 ? fmt::format("{} didn't get to play: it doesn't count", who)
                          : r.herFailed && r.youFailed ? (outcome > 0 ? std::string("you both failed: you got further")
                                                          : outcome < 0 ? fmt::format("you both failed: {} got further", who)
                                                                        : std::string("you both failed: a draw"))
                          : r.herFailed || (r.youFailed && r.her >= 0) ? std::string()
                          : outcome < 0                ? fmt::format("{} wins by {:.1f}%", who, d)
                          : outcome > 0                ? (r.her < 0 ? std::string("you win") : fmt::format("you win by {:.1f}%", -d))
                          : r.you < 0 && r.her < 0     ? std::string("no scores: a draw")
                                                       : std::string("a draw!");
    DuelHud::HerRanOut(r.herRanOutAt, r.herFailed);
    if (r.youFailed) DuelHud::YouFailedAt(r.youSoFar, r.youStoppedAt);
    DuelHud::ShowResult(r.you, r.youFailed, r.herPlayed ? r.her : -1, verdict);
    shownAt = t;
    a.WalkNearPlayer();
    auto side = [](std::string const& name, bool failed, float score) {
      return failed ? std::pair<std::string, std::string>{"@" + name, "duel.score.failed"} : score >= 0 ? std::pair<std::string, std::string>{name, fmt::format("{:.1f}%", score)} : std::pair<std::string, std::string>{"@" + name, "duel.score.none"};
    };
    a.Line("duel.score", {side("you", r.youFailed, r.you), side("her", r.herFailed, r.her)});
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Moving() && t < 8) return Status::Running;
    if (step == 0) {
      step = 1, at = t;
      V3 board;
      if (DuelHud::ResultShowing(&board)) pointFor = 1.6f, boardAt = board, lookBack = Rng::Range(1.0f, 1.4f), a.LookAt(board, 1.6f);
      else a.LookAtPlayer(5);
      if (outcome == 2) {
        a.Face(Expression::Surprised, 0.5f, 2);
        a.Line("duel.void");
      } else if (outcome < 0) {
        a.Face(teasing ? Expression::Smug : Expression::Joy, 0.9f, 3);
        a.Line(teasing ? "duel.won.tease" : "duel.won.kind");
      } else if (outcome > 0) {
        if (gracious) {
          a.Face(Expression::Joy, 0.6f, 3);
          a.Line("duel.lost");
        } else {
          a.Face(Expression::Angry, 0.5f, 3);
          a.Line("duel.lost.sulk");
        }
      } else {
        a.Line("duel.draw");
        a.Face(Expression::Surprised, 0.6f, 1.5f);
      }
    }
    if (pointFor > 0) {
      pointFor -= dt;
      a.PointAt(true, boardAt, std::clamp(std::min(1.6f - pointFor, pointFor) / 0.4f, 0.0f, 1.0f));
      if (lookBack > 0 && 1.6f - pointFor >= lookBack) lookBack = 0, a.LookAtPlayer(5);
    }
    if (step == 1 && t - at > 3.0f && t - shownAt > kBoardAtLeast) {
      if (outcome == 2) return Status::Done;
      step = 2, at = t;
      highTen = close && Rng::Chance(0.6f);
      if (highTen) {
        if (auto c = Companion::Instance()) c->ForceIntention("high-five");
        return Status::Done;
      }
    }
    if (step == 2) {
      Bow(a, t - at, 2.0f, false);
      return t - at > 2.2f ? Status::Done : Status::Running;
    }
    return Status::Running;
  }
  float Cooldown() const override { return 5; }

 private:
  static constexpr float kBoardAtLeast = 9;
  Duel::Result r;
  float t = 0, at = 0, shownAt = 0, pointFor = 0, lookBack = 0;
  V3 boardAt{0, 0, 0};
  int step = 0, outcome = 0;
  bool close = false, teasing = false, gracious = false, highTen = false;
};
PALSABER_INTENTION(DuelResult);

}

void Duel::OneThingAtATime(Actor& a, char const* busyWith) {
  YouBowed(99);
  bool phone = Photos::Holder() >= 0;
  if (phone) {
    static float saidAt = -1e9f;
    if (Now() - saidAt < 60) return ((void)0);
    saidAt = Now();
  }
  a.Nudge("a bow");
  a.LookAtPlayer(3);
  a.Face(Expression::Joy, 0.5f, 2.5f);
  a.FaceMicro(MicroKind::BrowFlash);
  std::string_view with = busyWith;
  a.Line(phone ? "duel.busy.photo" : with == "hand-saber" || with == "pick-song" || with == "solo-ask" ? "duel.busy.song" : "duel.busy");
}

namespace {
class DuelPlaying : public Intention {
 public:
  char const* Id() const override { return "duel-play"; }
  float Utility(Actor const& a) const override { return a.Now().context == GameContext::Song && Duel::SideBySideStarting() ? 8 : 0; }
  void Begin(Actor& a) override { walked = false, t = 0, offFor = 0, failedFor = -1, nextCheer = 0, nextLook = 0; }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (!Duel::SideBySideStarting()) return Status::Done;
    V3 spot = DuelPlay::Spot();
    if (len(spot) < 0.1f || !Duel::SideBySide()) return Status::Running;
    if (!walked) {
      walked = true;
      bool there = len(flat(sub(a.Position(), spot))) < 0.35f;
      if (!there) a.WalkStraightTo(spot, DuelPlay::Yaw(), 1.3f);
      a.Face(Expression::Smug, 0.5f, 2);
      a.Line("duel.start");
    }
    if (!Duel::HerFailed()) failedFor = -1;
    else {
      if (failedFor < 0) {
        failedFor = 0, nextCheer = Rng::Range(5, 9), nextLook = 0;
        a.Face(Expression::Pout, 0.7f, 3);
        a.Line("duel.out");
      }
      failedFor += dt;
      if (failedFor >= nextLook) nextLook = failedFor + 2.5f, a.LookAtPlayer(3);
      if (failedFor >= nextCheer) {
        nextCheer = failedFor + Rng::Range(8, 15);
        if (Rng::Chance(0.6f)) {
          a.Line("duel.cheer");
          a.Face(Expression::Joy, 0.6f, 2);
          DuelPlay::CheerPump();
        }
      }
    }
    bool off = len(flat(sub(a.Position(), spot))) > 0.35f;
    offFor = off && !a.Moving() ? offFor + dt : 0;
    if (offFor > 0.5f && t > 0.6f) a.WalkStraightTo(spot, DuelPlay::Yaw(), 0.8f), t = 0, offFor = 0;
    if (!off && !a.Moving() && failedFor < 0) a.LookAt(add(spot, rot(euler(0, DuelPlay::Yaw(), 0), v3(0, 1.0f, 6))), 0.5f);
    return Status::Running;
  }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 0; }

 private:
  bool walked = false;
  float t = 0, offFor = 0;
  float failedFor = -1, nextCheer = 0, nextLook = 0;
};
PALSABER_INTENTION(DuelPlaying);
}
}
