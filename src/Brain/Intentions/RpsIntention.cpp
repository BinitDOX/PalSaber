#include "Core/Characters.hpp"
#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/Intention.hpp"
#include "Npc/HeadNo.hpp"
#include "Npc/Photos.hpp"
#include "Npc/PlayerInput.hpp"
#include "Brain/Tired.hpp"
#include "Config.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "Npc/RpsHand.hpp"
#include "Npc/RpsPump.hpp"
#include "Npc/Tips.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using GlobalNamespace::OVRInput;

constexpr float kInviteWait = 9, kAgainWait = 7;
constexpr float kNear = 1.7f;
constexpr float kLead = 0.6f;
constexpr float kHandUp = 0.35f;

struct Asked {
  float at = -99;
  int fist = 1;
  float interval = 0.6f;
  bool waits = false;
} asked;
int matchesYou = 0, matchesHer = 0;
float askingUntil = -99;
float seenAt = -99;
float quietUntil = -99;
constexpr float kQuietFor = 600;
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

constexpr float kCallWaits = 12;
bool FreshPump() { return UnityEngine::Time::get_realtimeSinceStartup() - asked.at < (asked.waits ? kCallWaits : 2.5f); }

int Habit() {
  static_assert((int)Rps::Rock == 0 && (int)Rps::Paper == 1 && (int)Rps::Scissors == 2);
  return Characters::For(getPluginConfig().Character.GetValue()).favouriteThrow;
}

class RockPaperScissors : public Intention {
 public:
  char const* Id() const override { return "rps"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.posture != Posture::Standing || w.busyMoving || w.sinceSongEnded < 20 || w.sinceLookedAt > 8) return 0;
    if (Now() < quietUntil) return 0;
    auto const& m = a.Feel();
    if (m.energy < 0.3f) return 0;
    return 0.05f + 0.25f * m.boredom + 0.15f * m.mischief + 0.1f * m.affection;
  }
  float Cooldown() const override { return 240; }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override {
    return phase == Phase::Invite || phase == Phase::Over || (phase == Phase::Walk && invite) || (phase == Phase::Result && ended) ? LeaveIt::Now : LeaveIt::Busy;
  }

  void Begin(Actor& a) override {
    yourWins = herWins = 0, matches = 0, inARow = 0, last = -1, rounds = 0, lastResult = 1;
    ended = again = invite = danced = false;
    fromSeat = a.Now().posture == Posture::Seated;
    t = 0;
    seenAt = std::max(seenAt, Now());
    bool you = FreshPump();
    asked.waits = false;
    if (a.Now().context != GameContext::Menu) return Enter(Phase::Over, "not in the menu");
    if (you) {
      auto const& m = a.Feel();
      float yes = std::clamp(0.97f - 0.6f * std::max(0.0f, 0.3f - m.valence), 0.2f, 0.97f);
      if (!Tired::MustSayYes("rps", m.energy) && !Rng::Chance(yes)) {
        int inARow = Tired::Refused("rps");
        a.LookAtPlayer(2);
        a.ShakeHead(1.0f);
        a.Face(Expression::Relaxed, 0.6f, 2);
        a.Line(inARow >= 2 ? "tired.still" : "rps.notnow");
        return Enter(Phase::Over, "not now");
      }
      auto tired = Tired::Ask(a, "rps");
      if (tired == Tired::Answer::TooTired) return Enter(Phase::Over, "too tired");
      if (tired == Tired::Answer::Fine) {
        a.LookAtPlayer(3);
        a.HeadTilt(14, 0, 0.5f);
        a.Face(Expression::Joy, 0.9f, 2);
        a.Line("rps.yes");
      }
      tempo = asked.interval;
      if (len(flat(sub(a.Position(), a.PlayerHead()))) > kNear || a.Now().posture != Posture::Standing) {
        a.WalkNearPlayer();
        return Enter(Phase::Walk, "coming over to play");
      }
      return StartRound(a);
    }
    a.WalkNearPlayer();
    a.Face(Expression::Joy, 0.6f, 4);
    Enter(Phase::Walk, "coming over to ask");
    invite = true;
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if ((phase == Phase::Walk && invite) || phase == Phase::Invite) askingUntil = UnityEngine::Time::get_realtimeSinceStartup() + 0.25f;
    if (phase != Phase::Over && !ended && Now() - seenAt > Rps::kLookAway) {
      a.Face(Expression::Relaxed, 0.5f, 2);
      a.HeadTilt(4, 8, 0.8f);
      a.Line("rps.okay");
      quietUntil = Now() + kQuietFor;
      return Status::Done;
    }
    switch (phase) {
      case Phase::Walk:
        if (invite && FreshPump()) {
          tempo = asked.interval;
          a.Face(Expression::Joy, 1, 2);
          return StartRound(a), Status::Running;
        }
        if (a.Moving() && t < 10) return Status::Running;
        if (fromSeat && t < 10) {
          if (a.Now().posture == Posture::Standing) fromSeat = false, a.WalkNearPlayer();
          return Status::Running;
        }
        if (!invite) return StartRound(a), Status::Running;
        a.LookAtPlayer(kInviteWait);
        a.Line("rps.ask");
        Enter(Phase::Invite, "pumping fist to invite");
        return Status::Running;
      case Phase::Invite: {
        Rps::PumpPose pump = Rps::PumpLoop(t, 0.9f, 0.12f);
        a.GameHands(true, pump.lift, 0, Rps::Rock, std::min(1.0f, t / 0.4f));
        a.GamePump(0.7f * pump.dip, pump.twist);
        a.HeadTilt(11 * Rps::PumpLoop(t + 0.07f, 0.9f, 0.12f).dip, 0, 0.15f);
        if (FreshPump()) {
          tempo = asked.interval;
          a.Face(Expression::Joy, 1, 2);
          a.Line("rps.yay");
          return StartRound(a), Status::Running;
        }
        if (SaidNo(a, dt)) {
          quietUntil = Now() + kQuietFor;
          a.Face(Expression::Relaxed, 0.5f, 2);
          a.Line("rps.okay");
          return Status::Done;
        }
        if (t < (matches > 0 ? kAgainWait : kInviteWait) + Tips::ExtraWaitFor("ask:rps")) return Status::Running;
        a.Face(Expression::Relaxed, 0.6f, 2);
        a.Line(matches > 0 ? "rps.over" : "rps.another");
        return Status::Done;
      }
      case Phase::Round: return Round(a);
      case Phase::Result: return Result(a);
      case Phase::Over: return Status::Done;
    }
    return Status::Done;
  }

 private:
  enum class Phase { Walk, Invite, Round, Result, Over };
  bool SaidNo(Actor& a, float dt) {
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    return headNo.Said(head, fwd, add(a.Position(), v3(0, 1.3f, 0)), dt);
  }
  HeadNo headNo;
  void Enter(Phase p, char const* what) {
    if (p == Phase::Invite) headNo.Reset();
    phase = p, t = 0, step = std::string("rock-paper-scissors: ") + what;
  }

  void StartRound(Actor& a) {
    tempo = std::clamp(tempo, 0.45f, 0.8f);
    hers = Rps::Pick(Habit(), last, inARow, Rng::Range(0.0f, 1.0f));
    inARow = hers == last ? inARow + 1 : 1;
    last = hers;
    buttons = {};
    gripWas = triggerWas = true;
    said = 0, voiceAt = -1, clipAt = 99, waited = 0;
    count = Rps::Schedule(nullptr, 0, 0, kLead, std::clamp(1.3f * tempo, 0.5f, 0.85f));
    a.LookAtPlayer(6);
    float grow = Rng::Range(0.9f, 1.1f);
    for (int i = 0; i < 4; i++) amp[i] = (0.11f + 0.027f * i) * grow * Rng::Range(0.92f, 1.08f), dipK[i] = (0.5f + 0.17f * i) * Rng::Range(0.9f, 1.1f);
    bounce = Rng::Range(0.12f, 0.2f);
    hand = true;
    cheeky = a.Feel().mischief > 0.45f;
    squinted = smug = false;
    Enter(Phase::Round, "3, 2, 1...");
  }

  void TimeByVoice() {
    if (said == 0) {
      if (t >= kLead - kHandUp) said = 1;
      else if (Voice::Play(Voice::Sound::Countdown)) voiceAt = t, said = 1;
    }
    if (voiceAt < 0 || t >= count.at[2]) return;
    float into = Voice::Into(Voice::Sound::Countdown);
    if (into < 0) return;
    float began = t - into;
    if (count.voiced && began >= clipAt) return;
    clipAt = std::min(clipAt, began);
    float words[3];
    int n = Voice::Words(Voice::Sound::Countdown, words, 3);
    auto c = Rps::Schedule(words, n, clipAt, std::max(kLead, clipAt + 0.1f), count.beat);
    if (c.voiced || !count.voiced) {
      if (c.voiced && !count.voiced) ((void)0);
      count = c;
    }
  }

  Status Round(Actor& a) {
    if (said == 0 && waited < Voice::kHoldFor && Voice::Has(Voice::Sound::Countdown) && Voice::Busy()) waited += t, t = 0;
    TimeByVoice();
    float go = count.go, onset = t < count.at[0] ? -1 : t < count.at[1] ? count.at[0] : t < count.at[2] ? count.at[1] : count.at[2];
    Rps::PumpPose pump = Rps::PumpAt(count, t, amp, dipK, bounce);
    float lift = pump.lift;
    a.GamePump(pump.dip, pump.twist);
    float nod = Rps::PumpAt(count, t + 0.07f, amp, dipK, bounce).dip;
    a.HeadTilt(14 * nod - 4 * pump.twist, (hand ? -1.0f : 1.0f) * 4 * nod, 0.15f);
    int shown = count.Shown(t);
    if (!squinted && shown == 1) squinted = true, a.FaceMicro(cheeky ? MicroKind::Smirk : MicroKind::Squint, 0.8f);
    if (cheeky && !smug && t > 0.7f && t < go) smug = true, a.Face(Expression::Smug, 0.55f, go - t + 0.15f);
    if (shown > 0 || t >= count.at[0] - kHandUp) {
      float up = t < go ? smoothstep((t - (count.at[0] - kHandUp)) / kHandUp) : 0;
      float bob = onset < 0 ? 0 : std::max(0.0f, 1 - (t - onset) / 0.25f);
      if (t < go + 0.3f) a.GameCount(shown < 0 ? 1 : shown > 0 ? shown : 3, bob, up);
    }
    float show = std::clamp((t - go) / 0.12f, 0.0f, 1.0f), open = t - go - Rps::kLate;
    a.GameHands(true, lift, show, open >= 0 ? hers : Rps::Rock, std::min(1.0f, t / 0.3f));
    if (said < 2 && t >= go - 0.05f) {
      said = 2;
      Voice::Cut(Voice::Sound::Countdown);
      if (!Voice::Play(Voice::Sound::Shoot)) a.Line("rps.shoot");
    }
    if (t - go <= Rps::kLate + 0.05f) ReadButtons(std::min(t - go, Rps::kLate));
    if (t < go + Rps::kLate) return Status::Running;
    int yours = Rps::Yours(buttons);
    int r = Rps::Beats(hers, yours);
    rounds++;
    lastResult = r;
    if (r > 0) herWins++;
    else if (r < 0) yourWins++;
    RpsHand::Show(asked.fist, yours);
    a.Line("rps.round", {{"@hers", std::string("rps.") + Rps::Name(hers)}, {"@yours", std::string("rps.") + Rps::Name(yours)}});
    a.LookAtPlayer(2);
    if (r == 0) {
      a.Face(Expression::Joy, 0.8f, 1.5f);
      a.HeadTilt(3, 9, 0.9f);
      Voice::Play(Voice::Sound::Laugh);
    } else if (r > 0) {
      a.Face(Expression::Joy, 1, 1.5f);
      a.FaceMicro(MicroKind::BrowFlash, 1);
      a.HeadTilt(-7, -5, 0.8f);
    } else {
      a.Face(Expression::Surprised, 0.8f, 1.2f);
      a.HeadTilt(-10, 0, 0.45f);
    }
    Enter(Phase::Result, r == 0 ? "draw: again" : "round decided");
    return Status::Running;
  }

  Status Result(Actor& a) {
    float show = std::max(0.0f, 1 - t / 1.3f);
    if (show > 0) a.GameHands(true, 0, 1, hers, show);
    if (lastResult == 0) return t < 1.0f ? Status::Running : (StartRound(a), Status::Running);
    if (herWins < 2 && yourWins < 2) return t < 1.4f ? Status::Running : (StartRound(a), Status::Running);
    if (t < 0.9f) return Status::Running;
    if (!ended) End_(a);
    if (t < endFor) return Status::Running;
    if (again && matches < 4) {
      again = false;
      yourWins = herWins = 0, rounds = 0, lastResult = 1;
      ended = false;
      Enter(Phase::Invite, "rematch");
      return Status::Running;
    }
    return Status::Done;
  }

  void End_(Actor& a) {
    ended = true;
    matches++;
    bool won = herWins > yourWins;
    (won ? matchesHer : matchesYou)++;
    auto const& m = a.Feel();
    if (won) {
      a.Face(Expression::Joy, 1, 3);
      if (a.HasAnim("Groove_Bounce_Loop")) a.Loop("Groove_Bounce_Loop", 0.3f), danced = true;
      endFor = 2.6f;
    } else {
      a.Face(Expression::Angry, 0.45f, 2.5f);
      endFor = 1.8f;
    }
    float p = won ? 0.2f + 0.2f * m.mischief : 0.35f + 0.3f * m.mischief;
    again = Rng::Chance(std::clamp(p, 0.1f, 0.7f));
    a.Line(won ? again ? "rps.total.won.again" : "rps.total.won" : again ? "rps.total.lost.again" : "rps.total.lost", {{"you", std::to_string(matchesYou)}, {"her", std::to_string(matchesHer)}});
  }

  void ReadButtons(float sinceBeat) {
    bool grip = PlayerInput::Grip(asked.fist), trig = PlayerInput::Trigger(asked.fist);
    bool in = sinceBeat >= -Rps::kEarly && sinceBeat <= Rps::kLate, last = in && sinceBeat + 1.0f / 60 > Rps::kLate;
    float at = sinceBeat + Rps::kEarly;
    if (in && grip && (!gripWas || last) && buttons.grip < 0) buttons.grip = gripWas ? 0 : at;
    if (in && trig && (!triggerWas || last) && buttons.trigger < 0) buttons.trigger = triggerWas ? 0 : at;
    gripWas = grip, triggerWas = trig;
  }

  void End(Actor& a) override {
    if (danced) a.Loop("Idle_Loop", 0.4f);
    danced = ended = again = invite = false;
    phase = Phase::Over;
    askingUntil = -99;
  }

  Phase phase = Phase::Over;
  float t = 0, tempo = 0.6f, endFor = 2, voiceAt = -1, clipAt = 99, waited = 0;
  Rps::Count count;
  float amp[4] = {0.11f, 0.137f, 0.164f, 0.191f}, dipK[4] = {0.5f, 0.67f, 0.84f, 1.0f}, bounce = 0.16f;
  bool hand = true, cheeky = false, squinted = false, smug = false;
  int hers = 0, last = -1, inARow = 0, yourWins = 0, herWins = 0, rounds = 0, lastResult = 1, matches = 0, said = 0;
  Rps::Buttons buttons;
  bool gripWas = true, triggerWas = true, ended = false, again = false, invite = false, danced = false, fromSeat = false;
};
PALSABER_INTENTION(RockPaperScissors);
}

namespace Rps {
void CallOver() { asked.waits = false, asked.at = -99; }
void YouPumped(int fist, float interval, bool waits) { asked = {UnityEngine::Time::get_realtimeSinceStartup(), fist, interval, waits}; }
bool Asking() { return UnityEngine::Time::get_realtimeSinceStartup() < askingUntil; }
void YouSee(bool inView) {
  if (inView) seenAt = Now();
}
}
}
