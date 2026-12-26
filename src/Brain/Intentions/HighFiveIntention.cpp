#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Core/Song.hpp"
#include "Npc/HandOver.hpp"
#include "Brain/SongEndHandBack.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/Rivalry.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace Drv = SaberPlayDriver;

constexpr float kHandReach = 1.15f;
constexpr float kDistance = 0.85f;

template <size_t N>
char const* Pick(char const* const (&lines)[N]) { return lines[Rng::RangeInt(0, (int)N - 1)]; }

class HighFiveIntention : public Intention {
 public:
  char const* Id() const override { return "high-five"; }
  float Utility(Actor const& a) const override {
    auto& w = a.Now();
    if (w.busyMoving) return 0;
    if (SongEndHandBack::Pending()) return 0;
    return HighFive::WantedInMenu(a) || HighFive::WantedInMap(a) || Rivalry::Waiting(a) ? 6.0f : 0.0f;
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return phase == Phase::Compare ? LeaveIt::Soon : LeaveIt::Now; }
  void WrapUp(Actor&) override { five = false; }
  float Cooldown() const override { return 0; }

  void Begin(Actor& a) override {
    asked = HighFive::TakeAsk(askHand) && a.Now().context == GameContext::Menu;
    inMap = a.Now().context == GameContext::Song;
    mapId = a.Now().songEndCount;
    walker = dynamic_cast<Drv::Walker*>(&a);
    t = 0;
    tries = 0;
    phase = Phase::Walk;
    compare = compared = false;
    five = true;
    more = both = false;
    if (walker && asked) return BeginAsked(a);
    if (walker && Rivalry::Waiting(a) && Rivalry::Take(scores)) {
      compare = true;
      five = scores.outcome == Rivalry::Outcome::Draw || HighFive::WantedInMenu(a);
    }
    if (!walker || !(compare || HighFive::WantedInMenu(a) || HighFive::WantedInMap(a))) {
      phase = Phase::GiveUp;
      return;
    }
    a.Face(Expression::Joy, 0.7f, 3);
    a.LookAtPlayer(1.5f);
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      phase = Phase::GettingUp;
      step = "getting up for a high five";
    } else if (!Walk(a)) {
      phase = Phase::GiveUp;
    }
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (inMap != (a.Now().context == GameContext::Song)) return Status::Done;
    if (inMap && Song::Current().paused) return phase == Phase::Pose ? Status::Done : Status::Running;
    if (asked && phase < Phase::Pose && phase != Phase::GiveUp && HighFive::AskDownFor() > 0.45f) {
      NeverMind(a);
      return Status::Running;
    }
    if (inMap && phase < Phase::Pose && (a.Now().songEndCount != mapId || Song::TimeToNextObject(Song::Current().time) < 1e5f))
      return GiveUp("map state changed");
    switch (phase) {
      case Phase::GiveUp: return NoWay(a, "start failed");
      case Phase::GettingUp:
        if (!a.Moving() && !Walk(a)) return NoWay(a, "no clear way to player");
        return t < 8 ? Status::Running : compare ? NoWay(a, "getting up took too long") : Status::Done;
      case Phase::Walk: {
        if (a.Moving()) return t < 10 ? Status::Running : NoWay(a, "the walk took too long");
        float d = Distance(a);
        if (d > 1.15f || d < (asked ? 0.35f : 0.5f)) {
          if (tries++ >= 2 || !Walk(a)) return NoWay(a, "player not reached");
          return Status::Running;
        }
        a.Loop("Idle_Loop", 0.3f);
        a.LookAtPlayer(3);
        if (compare) return CompareScores(a);
        phase = Phase::Ready;
        t = 0;
        step = "about to hold a palm up";
        return Status::Running;
      }
      case Phase::Compare: {
        if (t - dt < 1.5f && t >= 1.5f) React(a);
        if (t < (five ? 4.2f : 5.5f)) return Status::Running;
        if (!five) return Status::Done;
        a.Loop("Idle_Loop", 0.3f);
        phase = Phase::Ready;
        t = 0;
        step = "about to hold a palm up";
        return Status::Running;
      }
      case Phase::Ready: {
        if (t < (asked ? 0.1f : 0.3f)) return Status::Running;
        if (inMap && HighFive::SongTimeLeft() < 5.5f) return GiveUp("the song is nearly over");
        bool busy = Drv::ArmBusy() || HandOver::ArmBusy() || HandOver::HasPending();
        if (inMap)
          for (int s = 0; s < 2; s++) {
            auto o = SaberControl::State(s);
            busy |= o != SaberControl::Owner::None && o != SaberControl::Owner::Player;
          }
        if (busy) return t < 7 ? Status::Running : GiveUp("a saber is in use");
        static bool thumbBefore = false;
        bool thumb = !asked && !debug && !Confetti::JointNow() && !thumbBefore && a.Now().posture == Posture::Standing &&
                     !a.Moving() && a.HasAnim("Yes") && Rng::Chance(0.1f + 0.15f * a.Feel().valence);
        if (!asked) thumbBefore = thumb;
        if (thumb) return ThumbsUp(a);
        if (!asked) HighFive::Offered();
        static bool tenBefore = false;
        both = !asked && Confetti::JointNow() ? true : !asked && !tenBefore &&
               Rng::Chance(0.08f + 0.22f * a.Feel().arousal + (HighFive::PlayedTogether() ? 0.12f : 0.0f) + (compared && scores.outcome == Rivalry::Outcome::Draw ? 0.2f : 0.0f));
        if (!asked) tenBefore = both;
        HighFive::Raise(asked ? askHand == 0 : Rng::Chance(0.7f), false, both);
        wait = Rng::Range(5.5f, 8.0f);
        if (inMap) wait = std::min(wait, HighFive::SongTimeLeft());
        a.Face(Expression::Joy, 0.9f, wait + 1);
        a.LookAtPlayer(wait + 1);
        static char const* const together[] = {"we did it! high five!", "high five, partner!", "up here~!"};
        static char const* const clear[] = {"high five!", "up top!", "nice one! high five?"};
        static char const* const answer[] = {"high five!", "yay, high five!", "up here~!"};
        static char const* const even[] = {"a draw! high five!", "even! up top~"};
        static char const* const after[] = {"good game! high five!", "up here, partner~!"};
        static char const* const tens[] = {"high ten!", "both hands! high ten~!", "high ten, come on!"};
        if (both && !asked && Confetti::JointNow()) a.Say("we did it! high ten!");
        else if (both) a.Say(Pick(tens));
        else if (compared) a.Say(scores.outcome == Rivalry::Outcome::Draw ? Pick(even) : Pick(after));
        else a.Say(asked ? (shy ? "h-high five..." : Pick(answer)) : HighFive::PlayedTogether() && !debug ? Pick(together) : Pick(clear));
        phase = Phase::Pose;
        t = 0;
        nudged = false;
        step = "waiting for the high five";
        return Status::Running;
      }
      case Phase::Pose: {
        float strength;
        bool ten = false;
        if (HighFive::TakeHit(strength, &ten)) {
          Hit(a, strength, ten);
          return Status::Running;
        }
        if (!HighFive::Up()) return Status::Done;
        if (!nudged && t > 3.5f) {
          nudged = true;
          a.FaceMicro(MicroKind::BrowFlash);
          a.HeadTilt(0, Rng::Chance(0.5f) ? 9.0f : -9.0f, 1.5f);
        }
        if (t >= wait && !HighFive::Deciding()) Ignored(a);
        return Status::Running;
      }
      case Phase::After:
        if (more && t > 0.5f && !HighFive::ArmBusy()) {
          more = false;
          wait = std::max(wait, t + MoreJoy(a));
        }
        return t < wait ? Status::Running : Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    HighFive::Cancel();
    a.Face(Expression::Neutral);
    if (walker) walker->KeepOutRadius(a.Now().context == GameContext::Song ? 2.0f : 0.5f);
  }

 private:
  enum class Phase { GiveUp, GettingUp, Walk, Compare, Ready, Pose, After };
  bool more = false, both = false;
  float slapped = 0;

  Status NoWay(Actor& a, char const* why) {
    if (!compare || (a.Moving() && a.Now().posture != Posture::Standing)) return GiveUp(why);
    if (a.Moving()) StopHere(a);
    if (five) HighFive::Offered();
    five = false;
    a.LookAtPlayer(3);
    return CompareScores(a);
  }
  static void StopHere(Actor& a) {
    V3 to = flat(sub(a.PlayerHead(), a.Position()));
    float yaw = std::atan2(to.x, to.z) * RAD;
    a.WalkStraightTo(add(flat(a.Position()), mul(norm(to), 0.1f)), yaw, 0.6f);
  }
  Status CompareScores(Actor& a) {
    compare = false;
    compared = true;
    Rivalry::ShowCard(scores, a.PlayerHead(), a.Position());
    a.LookAt(Rivalry::CardPosition(), 1.1f);
    a.Face(Expression::Relaxed, 0.5f, 1.5f);
    a.Say("so, how did we do?");
    phase = Phase::Compare;
    t = 0;
    step = "comparing scores";
    return Status::Running;
  }
  void React(Actor& a) {
    auto& m = a.Feel();
    a.LookAtPlayer(3);
    if (scores.outcome == Rivalry::Outcome::Draw) {
      a.Face(Expression::Joy, 1, 3);
      a.FaceMicro(MicroKind::BrowFlash, 1.0f);
      a.Say("yay, a draw!");
      step = "draw";
    } else if (scores.outcome == Rivalry::Outcome::Her) {
      Voice::Play(Voice::Sound::Win);
      m.On(Feel::HighFiveOffered, CurrentPersonality().mood);
      a.Face(Rng::Chance(0.4f) ? Expression::Joy : Expression::Smug, 0.9f, 3);
      if (a.Now().posture == Posture::Standing && a.HasAnim("Yes") && Rng::Chance(0.5f)) a.Once("Yes", 0.2f);
      else a.HeadTilt(-6, Rng::Chance(0.5f) ? 9.0f : -9.0f, 1.8f);
      a.Say("hehe, I win~!");
      step = "won";
    } else {
      Voice::Play(Voice::Sound::Lose);
      if (Rng::Chance(std::clamp(0.25f + 0.5f * m.mischief + 0.6f * (0.5f - m.valence), 0.1f, 0.8f))) {
        a.Face(Expression::Angry, 0.45f, 1.8f);
        a.LookAt(add(a.Position(), v3(0, 0.9f, 2)), 1.3f);
        a.Say("mou... so close");
        step = "sulking";
      } else {
        a.Face(Expression::Surprised, 0.5f, 0.9f);
        a.FaceMicro(MicroKind::BrowFlash, 1.0f);
        a.HeadTilt(6, 0, 1.2f);
        a.Say("whoa, you're good!");
        step = "impressed";
      }
    }
  }

  Status GiveUp(char const* why) {
    if (asked) return Status::Done;
    if (inMap) HighFive::MapMissed();
    else HighFive::Offered();
    return Status::Done;
  }
  static float Distance(Actor& a) { return len(flat(sub(a.Position(), a.PlayerHead()))); }

  bool Walk(Actor& a) {
    if (asked) return WalkToYou(a);
    if (compare) t = 0;
    V3 you = flat(a.PlayerHead());
    float side = a.Position().x >= you.x ? 1.0f : -1.0f;
    float angle = side * Rng::Range(62, 74) * DEG;
    V3 spot = add(you, v3(std::sin(angle) * kDistance, 0, std::cos(angle) * kDistance));
    V3 back = sub(you, spot);
    float yaw = std::atan2(back.x, back.z) * RAD;
    V3 here = flat(a.Position());
    if (here.x * spot.x < 0) {
      V3 d = sub(spot, here);
      float k = len(d) > 0.01f ? clamp01(dot(sub(you, here), d) / dot(d, d)) : 0;
      if (len(sub(you, add(here, mul(d, k)))) < 0.5f) return false;
      a.WalkStraightTo(spot, yaw, 0.85f);
    } else {
      walker->WalkToSpot(spot, yaw, 0.45f);
    }
    phase = Phase::Walk;
    step = "coming over for a high five";
    return true;
  }

  void BeginAsked(Actor& a) {
    auto const& m = a.Feel();
    shy = Rng::Chance(0.1f + 0.35f * CurrentPersonality().shyness);
    a.LookAtPlayer(2.5f);
    a.Face(shy ? Expression::Shy : Expression::Joy, 0.85f, 2.5f);
    if (!shy && Rng::Chance(0.35f * m.mischief)) a.Say("hehe, ready~?");
    float d = Distance(a);
    if (d < kHandReach && d > 0.35f && a.FacesPlayer()) {
      phase = Phase::Ready;
      step = "about to hold a palm up";
    } else if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      phase = Phase::GettingUp;
      step = "getting up for a high five";
    } else {
      WalkToYou(a);
    }
  }
  bool WalkToYou(Actor& a) {
    V3 you = flat(a.PlayerHead()), dir = flat(sub(a.Position(), you));
    dir = len(dir) > 0.05f ? norm(dir) : v3(0, 0, 1);
    V3 spot = add(you, mul(dir, Distance(a) < kHandReach ? std::max(0.55f, Distance(a)) : 0.8f));
    V3 back = sub(you, spot);
    a.WalkStraightTo(spot, std::atan2(back.x, back.z) * RAD, 1.15f);
    phase = Phase::Walk;
    step = "answering a high five";
    return true;
  }
  void NeverMind(Actor& a) {
    if (a.Moving() && a.Now().posture != Posture::Seated) StopHere(a);
    a.LookAtPlayer(2);
    a.HeadTilt(0, Rng::Chance(0.5f) ? 11.0f : -11.0f, 1.4f);
    bool teased = Rng::Chance(0.5f);
    a.Face(teased ? Expression::Smug : Expression::Relaxed, 0.6f, 1.8f);
    a.Say(teased ? "hey, no fair~" : "oh? never mind~");
    After("not completed", 1.6f);
  }

  void Hit(Actor& a, float strength, bool ten) {
    auto const& persona = CurrentPersonality().mood;
    if (ten) {
      a.Feel().On(Feel::HighTen, persona);
      a.Feel().On(Feel::HighTenHard, persona, strength);
      a.Face(Expression::Joy, 1, 3.5f);
      a.FaceMicro(MicroKind::BrowFlash, 1.0f);
      a.LookAtPlayer(3.5f);
      static char const* const tens[] = {"HIGH TEN!!", "yeah! high ten!", "both hands! haha!"};
      Voice::Play(Voice::Sound::Five);
      a.Say(Pick(tens));
      a.HeadTilt(-10, 0, 0.8f);
      more = true, slapped = std::max(0.6f, strength);
      return After("high ten", 2.8f);
    }
    a.Feel().On(Feel::HighFive, persona);
    a.Feel().On(Feel::HighFiveHard, persona, strength);
    a.Face(Expression::Joy, 1, 2.5f);
    a.FaceMicro(MicroKind::BrowFlash, 1.0f);
    a.LookAtPlayer(2.5f);
    static char const* const light[] = {"yay~", "hehe!", "nice!"};
    static char const* const hard[] = {"YEAH!!", "whoa, strong! hehe", "that's what I'm talking about!"};
    Voice::Play(Voice::Sound::Five);
    a.Say(strength > 0.55f ? Pick(hard) : Pick(light));
    more = Rng::Chance(0.3f + 0.4f * strength + 0.3f * a.Feel().arousal), slapped = strength;
    After("high five", 2.0f);
  }

  Status ThumbsUp(Actor& a) {
    HighFive::Offered();
    a.Once("Yes", 0.2f);
    a.Face(Expression::Joy, 0.8f, 2.6f);
    a.LookAtPlayer(2.6f);
    static char const* const together[] = {"we did great!", "nice one, partner!"};
    static char const* const clear[] = {"nice one!", "good job~!", "that was great!"};
    a.Say(HighFive::PlayedTogether() ? Pick(together) : Pick(clear));
    more = false;
    After("a thumbs up", 2.4f);
    return Status::Running;
  }

  float MoreJoy(Actor& a) {
    enum { Smile, Fist, Jump, Ouch, Pat, Count };
    static int last = -1;
    static char const* const names[] = {"a smile", "a fist pump", "a small jump", "shakes off the sting", "a pat on the head"};
    auto& m = a.Feel();
    bool stands = a.Now().posture == Posture::Standing && !a.Moving();
    float w[Count] = {0.5f,
                      stands && a.HasAnim("Cheer_Fist") ? 0.3f + 0.6f * m.arousal : 0,
                      stands && a.HasAnim("Cheer_Jump") ? 1.0f * m.arousal * slapped : 0,
                      slapped > 0.7f ? 0.3f + 0.4f * m.mischief : 0,
                      stands && !inMap && Distance(a) < 0.6f ? 0.2f + 0.6f * std::max(0.0f, m.affection - 0.4f) : 0};
    if (last >= 0) w[last] = 0;
    float sum = 0;
    for (float x : w) sum += x;
    float roll = Rng::Range(0, sum);
    int pick = last == Smile ? (int)Fist : (int)Smile;
    for (int i = 0; i < Count; i++)
      if (w[i] > 0) {
        pick = i;
        if ((roll -= w[i]) <= 0) break;
      }
    if (w[pick] <= 0) return 0;
    last = pick;
    a.LookAtPlayer(2);
    switch (pick) {
      case Fist: a.Once("Cheer_Fist", 0.2f); return 1.8f;
      case Jump: a.Once("Cheer_Jump", 0.15f); return 1.8f;
      case Ouch:
        a.Face(Expression::Surprised, 0.4f, 0.5f);
        a.HeadTilt(5, Rng::Chance(0.5f) ? 7.0f : -7.0f, 1.0f);
        a.Say("ow ow~ hehe");
        return 1.4f;
      case Pat: {
        float stand = a.PrepareHeadPat();
        M::V3 to = M::flat(M::sub(a.PlayerHead(), a.Position()));
        float d = M::len(to);
        bool step = d > stand + 0.03f && d < 0.9f;
        if (step) a.WalkStraightTo(M::add(a.Position(), M::mul(M::norm(to), d - stand)), std::atan2(to.x, to.z) * M::RAD, 0.45f);
        a.PatPlayerHead(1.5f);
        return step ? 2.6f : 2.0f;
      }
      default:
        a.CloseEyes(0.9f);
        a.HeadTilt(-4, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.3f);
        return 1.4f;
    }
  }

  void Ignored(Actor& a) {
    auto& m = a.Feel();
    float self = 0.15f + 0.6f * m.mischief, pout = m.valence < 0.4f ? 0.7f : 0.15f, shrug = a.HasAnim("Shrug") ? 0.35f : 0.0f;
    float r = Rng::Range(0.0f, self + pout + shrug + 0.4f);
    if (r < self) {
      HighFive::SelfFive();
      a.Face(Expression::Smug, 0.7f, 2.5f);
      a.Say("fine, I'll do it myself~");
      return After("high-fives itself", 2.2f);
    }
    HighFive::Lower(1.3f);
    if (r < self + pout) {
      a.Face(Expression::Angry, 0.45f, 2);
      a.LookAt(add(a.Position(), v3(0, 0.9f, 2)), 1.2f);
      a.Say("mou... left me hanging");
    } else if (r < self + pout + shrug) {
      a.Once("Shrug", 0.3f);
      a.Face(Expression::Relaxed, 0.5f, 2);
      a.Say("next time, then~");
    } else {
      a.Face(Expression::Shy, 0.8f, 2);
      a.HeadTilt(8, 0, 1.2f);
      a.Say("...ahem");
    }
    After("not completed", 2.2f);
  }

  void After(char const* what, float seconds) {
    phase = Phase::After;
    t = 0;
    wait = seconds;
    step = what;
  }

  Drv::Walker* walker = nullptr;
  Phase phase = Phase::Walk;
  float t = 0, wait = 6;
  int tries = 0, mapId = -1;
  static constexpr bool debug = false;
  bool inMap = false, nudged = false, asked = false, shy = false;
  int askHand = -1;
  bool compare = false, compared = false, five = true;
  Rivalry::Result scores;
};
PALSABER_INTENTION(HighFiveIntention);
}
}
