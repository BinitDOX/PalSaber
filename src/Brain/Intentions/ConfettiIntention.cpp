#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/Photos.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
constexpr float kWithin = 15;
constexpr float kFar = 2.4f;
constexpr float kAim = 0.8f;
constexpr float kSeen = 0.45f, kSeenCone = 32, kCall = 2.5f, kShowLongest = 9;
enum class Phase { Walk, Aim, Lower, React, Away, Go, Out, Snap, Offer, Lent, In, Celebrate, Expect, Hit, Count, Over };
constexpr float kInPocketOut = 0.60f, kInPocketIn = 0.80f;
constexpr float kBehindYou = 1.5f;
enum Reaction { Bounce, Giggle, Shout, Watch, kReactions };
char const* const kReactionNames[] = {"bounces", "giggles", "cheers", "watches it fall"};
int lastReaction = -1;

class Popper : public Intention {
 public:
  char const* Id() const override { return "popper"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu) return 0;
    if (phase != Phase::Over) return moment == Confetti::Moment::JointFC || moment == Confetti::Moment::DuelTie ? 7.0f : 0.95f;
    auto m = Confetti::Waiting(kWithin);
    if ((m == Confetti::Moment::None || m == Confetti::Moment::HerFail) && Confetti::YourPopWaiting()) return 0.9f;
    if (m == Confetti::Moment::None || m == Confetti::Moment::HerFail) return 0;
    if (m == Confetti::Moment::JointFC || m == Confetti::Moment::DuelTie) return 7.0f;
    if ((m == Confetti::Moment::YourFC || m == Confetti::Moment::Milestone) && (HandProps::Active() != HandProps::Kind::None || MenuHandles::Hers(1)))
      return 0;
    return 0.95f;
    return 0.95f;
  }
  float Cooldown() const override { return 5; }
  bool Interruptible() const override { return phase == Phase::Walk || phase == Phase::Over; }
  LeaveIt ForYou(Actor const&) const override {
    switch (phase) {
      case Phase::Count: case Phase::Lent: return LeaveIt::Busy;
      case Phase::Aim: case Phase::Lower: case Phase::React: case Phase::Away: case Phase::Out: case Phase::Snap: case Phase::In: return LeaveIt::Soon;
      case Phase::Offer: return Photos::Holder() >= 0 ? LeaveIt::Busy : LeaveIt::Soon;
      default: return LeaveIt::Now;
    }
  }
  void WrapUp(Actor& a) override {
    calledAway = true;
    if (phase == Phase::Aim && !aiming) Enter(Phase::Lower);
    else if (phase == Phase::Snap || phase == Phase::Offer) StartIn(a);
  }

  void Begin(Actor& a) override {
    t = 0, popped = shot = gotYours = calledAway = false;
    moment = Confetti::Take(kWithin);
    hers = moment == Confetti::Moment::HerFC || moment == Confetti::Moment::HerClear;
    bool youPopped = false;
    if ((moment == Confetti::Moment::None || moment == Confetti::Moment::HerFail) && Confetti::TakeYourPop(youPopped)) return StartHit(a, youPopped);
    if (moment == Confetti::Moment::HerFail || moment == Confetti::Moment::None) return Enter(Phase::Over);
    if (moment == Confetti::Moment::JointFC || moment == Confetti::Moment::DuelTie) return StartCount(a);
    if (hers) return StartCelebrate(a);
    reaction = PickReaction(a);
    auto const& m = a.Feel();
    float chance = std::clamp(0.2f + 0.25f * m.affection + 0.2f * m.mischief - (photoLast ? 0.15f : 0.0f), 0.05f, 0.6f);
    photo = moment != Confetti::Moment::Milestone && HandProps::Available(HandProps::Kind::Phone)
            && a.HasAnim("Phone_Out") && a.HasAnim("Phone_In") && Photos::CanTake() &&
            a.Now().posture == Posture::Standing && Rng::Chance(chance);
    if (moment != Confetti::Moment::Milestone) photoLast = photo;
    if (len(flat(sub(a.Position(), a.PlayerHead()))) > kFar && a.Now().posture == Posture::Standing) {
      a.WalkNearPlayer();
      return Enter(Phase::Walk);
    }
    StartAim(a);
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    if (phase == Phase::Celebrate || phase == Phase::Expect || phase == Phase::Hit || phase == Phase::Count) return TickTheirs(a, dt);
    bool phonePhase = phase == Phase::Out || phase == Phase::Snap || phase == Phase::Offer || phase == Phase::Lent || phase == Phase::In;
    if (HandProps::Active() != (phonePhase ? HandProps::Kind::Phone : HandProps::Kind::None)) return Status::Done;
    if (!popped && MenuHandles::Hers(1)) return Status::Done;
    t += dt;
    switch (phase) {
      case Phase::Walk:
        if (a.Moving() && t < 7) break;
        StartAim(a);
        break;
      case Phase::Aim: {
        Confetti::HoldPopper();
        aim = Aim(a);
        if (!aiming) {
          V3 head = add(a.Position(), v3(0, 1.5f, 0)), toYou = flat(sub(a.PlayerHead(), head));
          toYou = len(toYou) > 0.05f ? norm(toYou) : v3(0, 0, 1);
          V3 up = add(add(head, v3(0, 0.22f + 0.015f * std::sin(t * 17), 0)), mul(toYou, 0.35f));
          Point(a, up, std::min(1.0f, t / 0.4f), dt, 9);
          V3 you, fwd;
          Photos::YourHead(you, fwd);
          V3 toHer = norm(sub(head, you));
          seen = dot(norm(fwd), toHer) > std::cos(kSeenCone * PI / 180) ? seen + dt : 0;
          if (!called && t > kCall && seen <= 0) {
            called = true;
            Voice::Play(Voice::Sound::Giggle);
            a.Say(Rng::Chance(0.5f) ? "hey~! look!" : "over here~!");
          }
          if (seen >= kSeen || t > kShowLongest) {
            aiming = true, t = 0;
            a.Say(Rng::Chance(0.5f) ? "ready~?" : "hehe, ready?");
          }
          break;
        }
        Point(a, aim, 1, dt, 5.5f);
        if (t > kAim - 0.4f) {
          float u = std::min(1.0f, (t - (kAim - 0.4f)) / 0.3f);
          float yank = std::clamp((t - (kAim - 0.12f)) / 0.12f, 0.0f, 1.0f);
          a.MoveHand(false, v3(0.1f - 0.04f * yank, 0.04f - 0.14f * yank, 0.34f - 0.08f * yank), u * u * (3 - 2 * u), 1);
        }
        if (t >= kAim) {
          Confetti::Pop(aim);
          popped = true;
          Voice::Play(Voice::Sound::Yay);
          a.Say(Rng::Chance(0.5f) ? "yay~!" : "hehe, got you~!");
          a.Face(Expression::Joy, 1, 3);
          if (photo && !calledAway) return StartGo(a), Status::Running;
          Enter(Phase::React);
          StartReaction(a);
        }
        break;
      }
      case Phase::Lower:
        if (t < 0.4f) Confetti::HoldPopper();
        Point(a, pointed, std::max(0.0f, 1 - t / 0.5f), dt, 9);
        a.LookAtPlayer(0.5f);
        return t > 0.65f ? Status::Done : Status::Running;
      case Phase::React:
        if (t < 0.7f) {
          float kick = t < 0.1f ? t / 0.1f : std::max(0.0f, 1 - (t - 0.1f) / 0.5f);
          Confetti::HoldPopper(), Point(a, add(aim, v3(0, 0.2f * kick * kick, 0)), 1 - t / 0.7f, dt, 14);
          if (t < 0.4f) a.MoveHand(false, v3(0.06f, -0.1f - 0.1f * t, 0.26f), 1 - t / 0.4f, 1);
        } else if (t < 0.9f)
          Confetti::HoldPopper();
        if (reaction == Watch && t > 0.4f && t < 2.6f) a.LookAt(add(a.PlayerHead(), v3(0, 0.4f - 0.25f * t, 0)), 0.3f);
        if (t > (calledAway ? 0.9f : 2.8f)) {
          if (danced) a.Loop("Idle_Loop", 0.4f), danced = false;
          Enter(Phase::Away);
        }
        break;
      case Phase::Away:
        return t > 0.4f ? Status::Done : Status::Running;
      case Phase::Go:
        if (t < 0.5f) Confetti::HoldPopper();
        if (a.Moving() && t < 3.5f) break;
        HandProps::Reserve(HandProps::Kind::Phone);
        a.Loop("Idle_Loop", 0.25f);
        a.Once("Phone_Out", 0.25f);
        a.LookAtPlayer(3);
        Enter(Phase::Out);
        break;
      case Phase::Out: {
        float was = t - dt;
        if (was < kInPocketOut && t >= kInPocketOut) HandProps::Show(HandProps::Kind::Phone);
        if (t > 1.0f) HandProps::HoldPhone(HandProps::Hold::Aim, You());
        if (a.OnceDone()) calledAway ? StartIn(a) : Enter(Phase::Snap);
        break;
      }
      case Phase::Snap:
        HandProps::HoldPhone(HandProps::Hold::Aim, You());
        a.LookAtPlayer(0.4f);
        if (!shot && t > 0.35f && Photos::CanTake() && !Photos::Shooting() && Photos::Shoot()) {
          shot = true, t = 0;
          a.Face(Expression::Joy, 0.8f, 2);
          a.Say("got it~!");
        } else if (shot && t > 0.6f) {
          a.Say(Rng::Chance(0.5f) ? "a selfie with the score?" : "your turn! together?");
          Enter(Phase::Offer);
        } else if (!shot && t > 4) {
          StartIn(a);
        }
        break;
      case Phase::Offer:
        Photos::Offer();
        HandProps::HoldPhone(HandProps::Hold::Show, a.PlayerHead());
        if (Photos::Holder() >= 0) {
          pose = Rng::RangeInt(0, HandProps::kPoses - 1);
          a.Face(Expression::Joy, 1, 3);
          Enter(Phase::Lent);
        } else if (t > 6) {
          StartIn(a);
        }
        break;
      case Phase::Lent: {
        Photos::Offer();
        V3 at;
        Q turn;
        if (Photos::HeldPose(at, turn)) HandProps::Pose(pose, at), a.LookAt(at, 0.3f);
        if (Photos::Holder() < 0) {
          a.Say(Photos::Shots() > 0 ? "let me see~!" : "hehe");
          StartIn(a);
        } else if (t > 25) {
          Photos::TakeBack();
          StartIn(a);
        }
        break;
      }
      case Phase::In:
        if (t - dt < kInPocketIn && t >= kInPocketIn) HandProps::PutAway();
        if (a.OnceDone() || t > 2.5f) return Status::Done;
        break;
      case Phase::Over:
        return Status::Done;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (Photos::Holder() >= 0) Photos::TakeBack();
    if (HandProps::Active() == HandProps::Kind::Phone) HandProps::Drop();
    Photos::Close();
    if (danced) a.Loop("Idle_Loop", 0.4f);
    danced = false;
    if (!popped && (moment == Confetti::Moment::YourFC || moment == Confetti::Moment::Milestone || moment == Confetti::Moment::JointFC ||
                    moment == Confetti::Moment::DuelTie))
      ((void)0);
    phase = Phase::Over;
  }

 private:
  void Enter(Phase p) { phase = p, t = 0; }

  void StartCelebrate(Actor& a) {
    bool fc = moment == Confetti::Moment::HerFC;
    Confetti::OfferYours(fc ? 11 : 9);
    a.LookAtPlayer(3);
    if (fc) {
      a.Face(Expression::Joy, 1, 4);
      Voice::Play(Voice::Sound::FullCombo);
      a.Say("full combo!!");
      if (a.Now().posture == Posture::Seated) a.HeadTilt(-6, Rng::Chance(0.5f) ? 9.0f : -9.0f, 1.4f);
      else if (a.HasAnim("Groove_Bounce_Loop")) a.Loop("Groove_Bounce_Loop", 0.25f), danced = true;
    } else {
      a.Face(Expression::Joy, 0.6f, 3);
      a.HeadTilt(10, Rng::Chance(0.5f) ? 8.0f : -8.0f, 1.5f);
      a.Say(Rng::Chance(0.5f) ? "cleared it~" : "hehe, I did it");
      Voice::Play(Voice::Sound::Giggle);
    }
    Enter(Phase::Celebrate);
  }

  void StartCount(Actor& a) {
    Confetti::OfferYours(10);
    if (len(flat(sub(a.Position(), a.PlayerHead()))) > kFar && a.Now().posture == Posture::Standing) a.WalkNearPlayer();
    a.LookAtPlayer(6);
    a.Face(Expression::Joy, 1, 6);
    a.Say(moment == Confetti::Moment::JointFC ? "we both full combo'd!! poppers out!" : "a tie! poppers out!");
    count = -1, since = -1;
    Enter(Phase::Count);
  }

  void StartHit(Actor& a, bool atHer) {
    Enter(Phase::Hit);
    gotYours = true;
    auto last = Confetti::LastHers(60);
    a.LookAtPlayer(2.5f);
    if (!atHer) {
      a.Face(Expression::Joy, 0.6f, 2);
      a.Say("hehe, pretty~");
      return;
    }
    if (last == Confetti::Moment::HerFC || moment == Confetti::Moment::JointFC || moment == Confetti::Moment::DuelTie) {
      Voice::Play(Voice::Sound::Squeal);
      a.Face(Expression::Joy, 1, 3);
      a.Say(Rng::Chance(0.5f) ? "kyaa~! hahaha!" : "eek! hehe~!");
      a.HeadTilt(16, Rng::Chance(0.5f) ? 14.0f : -14.0f, 1.8f);
    } else if (last == Confetti::Moment::HerFail) {
      Voice::Play(Voice::Sound::Laugh);
      a.Face(Expression::Joy, 0.7f, 2.5f);
      a.Say(Rng::Chance(0.5f) ? "pfft, for THAT? thanks..." : "hehe... okay, I feel better");
      a.Feel().valence = std::min(1.0f, a.Feel().valence + 0.15f);
    } else {
      Voice::Play(Voice::Sound::ForMe);
      a.Face(Expression::Shy, 0.8f, 2.5f);
      a.Say(Rng::Chance(0.5f) ? "f-for me?!" : "aww... for me?");
    }
    a.Feel().affection = std::min(1.0f, a.Feel().affection + 0.05f);
  }

  Status TickTheirs(Actor& a, float dt) {
    t += dt;
    bool atHer = false;
    bool yours = !gotYours && Confetti::TakeYourPop(atHer);
    switch (phase) {
      case Phase::Celebrate: {
        bool fc = moment == Confetti::Moment::HerFC;
        if (fc && t < 1.6f && a.Now().posture == Posture::Standing) {
          float w = std::sin(std::min(1.0f, t / 1.6f) * PI);
          a.MoveHand(true, v3(0.22f, 0.5f, 0.08f), w, 1);
          a.MoveHand(false, v3(-0.22f, 0.5f, 0.08f), w, 1);
        }
        if (yours) return StartHit(a, atHer), Status::Running;
        if (t > (fc ? 1.8f : 1.0f)) {
          if (danced) a.Loop("Idle_Loop", 0.4f), danced = false;
          a.LookAtPlayer(8);
          a.FaceMicro(MicroKind::BrowFlash);
          if (fc) a.Say(Rng::Chance(0.5f) ? "well? well?" : "hehe~");
          Enter(Phase::Expect);
        }
        break;
      }
      case Phase::Expect:
        if (yours) return StartHit(a, atHer), Status::Running;
        if (t > (moment == Confetti::Moment::HerFC ? 8.0f : 6.0f)) return Status::Done;
        break;
      case Phase::Hit:
        if (t > 2.8f) return Status::Done;
        break;
      case Phase::Count: {
        if (a.Moving() && t < 5) break;
        if (since < 0) since = t;
        float c = t - since;
        int n = c < 0.8f ? -1 : c < 1.6f ? 3 : c < 2.4f ? 2 : c < 3.2f ? 1 : 0;
        if (n != count) {
          count = n;
          if (n == 3) a.Say("3..."), Voice::Play(Voice::Sound::Countdown);
          if (n == 2) a.Say("2...");
          if (n == 1) a.Say("1...");
          if (n == 0) {
            Confetti::Pop(Aim(a), true);
            popped = true, popT = t;
            a.Say("pop!");
          }
        }
        if (n >= 1 || (n == 0 && t - popT < 0.4f)) {
          Confetti::HoldPopper();
          a.PointAt(true, Aim(a), std::min(1.0f, std::max(0.0f, c - 0.8f) / 0.5f));
        }
        if (yours) {
          gotYours = true;
          a.Face(Expression::Joy, 1, 3);
          if (atHer) Voice::Play(Voice::Sound::Squeal);
        }
        if (popped && (gotYours ? t - popT > 1.5f : t - popT > 4.0f)) {
          Voice::Play(moment == Confetti::Moment::JointFC ? Voice::Sound::WeDidIt : Voice::Sound::Laugh);
          a.Say(moment == Confetti::Moment::JointFC ? "we did it!!" : "a tie! good game!");
          Enter(Phase::Hit);
        }
        break;
      }
      default: break;
    }
    return Status::Running;
  }

  static V3 You() {
    V3 at, fwd;
    Photos::YourHead(at, fwd);
    return add(at, v3(0, -0.3f, 0));
  }

  void StartGo(Actor& a) {
    V3 you = a.PlayerHead(), away = flat(sub(you, a.MenuScreens()));
    away = len(away) > 0.1f ? norm(away) : v3(0, 0, -1);
    V3 spot = add(v3(you.x, a.Position().y, you.z), mul(away, kBehindYou));
    float yaw = std::atan2(you.x - spot.x, you.z - spot.z) * RAD;
    a.WalkStraightTo(spot, yaw, 1.6f);
    Photos::WarmUp(add(spot, v3(0, 1.35f, 0)));
    a.Face(Expression::Joy, 1, 2);
    a.Say(Rng::Chance(0.5f) ? "wait, hold still~!" : "picture! picture!");
    Voice::Play(Voice::Sound::Giggle);
    Enter(Phase::Go);
  }

  void StartIn(Actor& a) {
    if (Photos::Holder() >= 0) Photos::TakeBack();
    Photos::Close();
    a.Once("Phone_In", 0.3f);
    Enter(Phase::In);
  }

  V3 Aim(Actor& a) const { return add(a.PlayerHead(), v3(0, 0.55f, 0)); }

  V3 pointed{0, 0, 0};
  bool calledAway = false;
  bool pointing = false;
  void Point(Actor& a, V3 want, float weight, float dt, float rate) {
    pointed = pointing ? lerp(pointed, want, 1 - std::exp(-rate * dt)) : want;
    pointing = true;
    a.PointAt(true, pointed, weight);
  }

  void StartAim(Actor& a) {
    Enter(Phase::Aim);
    aiming = called = pointing = false, seen = 0;
    a.LookAtPlayer(kShowLongest + kAim + 1);
    a.Face(Expression::Joy, 0.8f, 2);
    static char const* const yours[] = {"full combo~!", "you did it!", "ready? hehe", "perfect run!"};
    static char const* const mine[] = {"I did it~!", "full combo! for you~", "hehe, perfect!"};
    a.Say(hers ? mine[Rng::RangeInt(0, 2)] : yours[Rng::RangeInt(0, 3)]);
  }

  int PickReaction(Actor& a) const {
    auto const& m = a.Feel();
    float w[kReactions] = {a.HasAnim("Groove_Bounce_Loop") && a.Now().posture == Posture::Standing ? 0.4f + 0.8f * m.energy : 0, 0.4f + 0.6f * m.mischief,
                           0.3f + 0.7f * m.arousal, 0.3f + 0.4f * (1 - m.energy)};
    if (lastReaction >= 0) w[lastReaction] = 0;
    float sum = 0;
    for (float x : w) sum += x;
    float r = Rng::Range(0.0f, std::max(1e-3f, sum));
    int k = 0;
    while (k < kReactions - 1 && (r -= w[k]) > 0) k++;
    if (w[k] <= 0) k = lastReaction == Shout ? Giggle : Shout;
    lastReaction = k;
    return k;
  }

  void StartReaction(Actor& a) {
    switch (reaction) {
      case Bounce:
        a.Loop("Groove_Bounce_Loop", 0.25f), danced = true;
        a.Say("yay yay~!");
        break;
      case Giggle:
        a.HeadTilt(12, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.5f);
        a.Say("hehe~ surprise!");
        Voice::Play(Voice::Sound::Giggle);
        break;
      case Shout:
        a.Face(Expression::Surprised, 0.7f, 0.6f);
        a.Say(hers ? "woohoo!" : "amazing!!");
        break;
      case Watch:
        a.Say("so pretty...");
        a.Face(Expression::Relaxed, 0.8f, 3);
        break;
    }
  }

  Phase phase = Phase::Over;
  float t = 0;
  V3 aim{0, 0, 0};
  Confetti::Moment moment = Confetti::Moment::None;
  int reaction = 0, pose = 0, count = -1;
  float popT = 0, since = -1, seen = 0;
  bool aiming = false, called = false;
  bool gotYours = false;
  bool hers = false, popped = false, danced = false, photo = false, shot = false;
  static inline bool photoLast = false;
};
PALSABER_INTENTION(Popper);
}
}
