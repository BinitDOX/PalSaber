#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HideSeek.hpp"
#include "Npc/NodShake.hpp"
#include "Npc/Photos.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
constexpr float kLookedBack = 120;
constexpr float kFacingMenu = 50;
constexpr float kGiveUp = 100;
float lastPlayed = -1e9f;
char wish = 0;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
template <size_t N>
char const* Pick(char const* const (&lines)[N]) {
  return lines[Rng::RangeInt(0, (int)N - 1)];
}
bool Sofa(V3& at, Q& turn) {
  auto go = UnityEngine::GameObject::Find("PalSaberSofa");
  if (!go || !go->get_activeInHierarchy()) return false;
  auto t = go->get_transform();
  at = t->get_position(), turn = t->get_rotation();
  return true;
}

class HideSeekGame : public Intention {
 public:
  char const* Id() const override { return phase == Phase::Done ? "hide-seek" : kIds[(int)phase]; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || w.sinceSongEnded < 20) return 0;
    if (wish) return 5;
    if (Now() - lastPlayed < 480 || w.sinceLookedAt > 60) return 0;
    auto const& m = a.Feel();
    return std::max(0.0f, 0.04f + 0.12f * m.boredom + 0.3f * m.mischief * (0.5f + 0.5f * m.energy) + 0.08f * m.arousal +
                              0.06f * m.affection - 0.08f * Tiredness(m.energy));
  }
  void Begin(Actor& a) override {
    phase = Phase::Done;
    if (a.Now().context != GameContext::Menu || a.Moving()) return;
    started = Now(), lastPlayed = started, t = 0, total = 0;
    lookedBack = false, ducked = false, front = 0, leg = 0;
    nodShake.Reset();
    auto const& m = a.Feel();
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    bool watching = HideSeek::OffView(head, fwd, add(a.Position(), v3(0, 1.3f, 0))) < 40;
    sneaky = wish == 0 && !watching && Rng::Chance(0.3f + 0.4f * m.mischief);
    if (a.Now().posture != Posture::Standing) {
      a.StandUp();
      Go(Phase::Rise, "getting up");
      return;
    }
    Open(a);
  }
  Status Tick(Actor& a, float dt) override {
    t += dt, total += dt;
    if (a.Now().context != GameContext::Menu) return Status::Done;
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    V3 toMenu = sub(a.MenuScreens(), head), her = add(a.Position(), v3(0, 1.3f, 0));
    float away = HideSeek::AwayFromMenu(fwd, toMenu), off = HideSeek::OffView(head, fwd, her);
    if (away > kLookedBack) lookedBack = true;
    front = away < kFacingMenu ? front + dt : 0;
    if (total > kGiveUp && phase != Phase::Out && phase != Phase::Scare) return Bored(a);
    switch (phase) {
      case Phase::Rise:
        if (t > 0.3f && !a.Moving() && a.Now().posture == Posture::Standing) Open(a);
        return t > 8 ? Status::Done : Status::Running;
      case Phase::Ask: return TickAsk(a, head, fwd, her, dt);
      case Phase::Run:
        if (behindYou) a.LookAt(add(head, v3(0, -0.2f, 0)), 0.3f);
        if (a.Moving() && t < 12) return Status::Running;
        if (leg == 1) {
          leg = 2;
          a.WalkStraightTo(spot, YawTo(spot, flat(sofa)), 1.1f);
          return Status::Running;
        }
        Go(Phase::Hide, "hiding");
        lookedBack = false, front = 0;
        peek = Rng::Range(3, 6), wait = Rng::Range(9, 18);
        return Status::Running;
      case Phase::Hide: return TickHide(a, head, fwd, toMenu, away, off, dt);
      case Phase::Sneak: return TickSneak(a, head, toMenu, away, off, dt);
      case Phase::Innocent:
        HideSeek::Pose(0, v3(0, 0, 0), 0);
        a.LookAt(add(a.Position(), v3(innocentSide * 2, 2.6f, 0.5f)), 0.4f);
        if (t > 3.2f) return Out(a, 2);
        return Status::Running;
      case Phase::Scare: {
        float hug = t < 1.4f ? 1.0f : 0.0f;
        HideSeek::Pose(0.06f, v3(0, 0, 0), hug);
        a.LookAt(add(head, mul(flat(fwd), 0.4f)), 0.3f);
        if (t > 1.4f && t - dt <= 1.4f) {
          a.Face(Expression::Joy, 1, 2.5f);
          a.Say(Pick(kAfterScare));
        }
        return t > 2.6f ? Out(a, 2) : Status::Running;
      }
      case Phase::Found:
        HideSeek::Pose(0, v3(0, 0, 0), 0);
        a.LookAtPlayer(0.5f);
        return t > 1.2f ? Out(a, 1.6f) : Status::Running;
      case Phase::Out:
        if (t < outFor) return Status::Running;
        phase = Phase::Done;
        return Status::Done;
      case Phase::Done: break;
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    a.AnimSpeed(1);
    if ((phase == Phase::Run || phase == Phase::Sneak) && a.Moving()) a.WalkTo(a.Position(), YawTo(a.Position(), a.PlayerHead()));
    if (phase != Phase::Done && phase != Phase::Out) ((void)0);
    phase = Phase::Done;
    wish = 0;
  }
  bool Interruptible() const override { return phase == Phase::Done || phase == Phase::Out; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 20; }

 private:
  enum class Phase { Rise, Ask, Run, Hide, Sneak, Innocent, Scare, Found, Out, Done };
  static constexpr char const* kIds[] = {"hide-seek", "hide-seek", "hide-seek-run", "hide-seek-hiding", "hide-seek-sneak",
                                         "hide-seek-innocent", "hide-seek-boo", "hide-seek-found", "hide-seek", "hide-seek"};
  static constexpr char const* kAfterScare[] = {"hehe, got you!", "haha, did you jump?", "ehehe~ gotcha"};

  void Go(Phase p, char const* what) { phase = p, t = 0, step = what; }

  void Open(Actor& a) {
    if (sneaky) {
      Voice::Play(Voice::Sound::Giggle);
      RunToHide(a);
      return;
    }
    a.LookAtPlayer(3);
    a.Face(Expression::Joy, 0.7f, 2);
    a.HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.5f);
    a.Say(Pick(kAsk));
    awayFor = 0;
    Go(Phase::Ask, "suggesting hide and seek");
  }
  static constexpr char const* kAsk[] = {"hide and seek? hehe", "let's play hide and seek!", "hide and seek~? you count!"};
  Status TickAsk(Actor& a, V3 head, V3 fwd, V3 her, float dt) {
    a.LookAtPlayer(0.4f);
    auto answer = t > 0.6f ? nodShake.Update(fwd, sub(her, head), dt) : NodShake::Answer::None;
    V3 toHer = flat(sub(her, head)), look = flat(fwd);
    bool away = len(toHer) > 0.05f && len(look) > 0.05f && dot(norm(toHer), norm(look)) < std::cos(65.0f * DEG);
    awayFor = t > 0.8f && away ? awayFor + dt : 0;
    if (answer == NodShake::Answer::Yes || wish || awayFor > 1.2f) {
      static char const* const lines[] = {"okay! no peeking~", "yay! close your eyes~", "hehe, find me!"};
      a.Say(Pick(lines));
      return RunToHide(a);
    }
    if (answer == NodShake::Answer::No) {
      a.Face(Expression::Sad, 0.4f, 1.8f);
      a.Say("aww... okay");
      return Out(a, 1.5f);
    }
    if (t < 8) return Status::Running;
    if (Rng::Chance(0.3f + 0.5f * a.Feel().mischief)) {
      a.Say("hehe, ready or not~");
      return RunToHide(a);
    }
    a.Face(Expression::Relaxed, 0.4f, 1.5f);
    return Out(a, 1);
  }

  Status RunToHide(Actor& a) {
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    V3 toMenu = sub(a.MenuScreens(), head);
    bool hasSofa = Sofa(sofa, sofaTurn) && wish != 'y';
    behindYou = !hasSofa || wish == 'y' || (wish != 's' && Rng::Chance(0.45f));
    if (behindYou) {
      spot = HideSeek::BehindYou(head, toMenu, 0.8f);
      a.WalkTo(spot, YawTo(spot, flat(head)));
    } else {
      auto round = [&](float e) { return flat(add(sofa, rot(sofaTurn, v3(e * 1.35f, 0, -0.87f)))); };
      float end = Rng::Chance(0.5f) ? 1.0f : -1.0f;
      if (a.SeatNear(round(end), 0.3f)) end = -end;
      spot = flat(add(sofa, rot(sofaTurn, v3(end * Rng::Range(0.15f, 0.45f), 0, -0.87f))));
      V3 corner = round(end);
      a.WalkTo(corner, YawTo(corner, spot));
      leg = 1;
    }
    a.SetWalkSpeed(1.45f);
    a.Face(Expression::Joy, 0.6f, 2);
    Go(Phase::Run, "running to hide");
    return Status::Running;
  }

  Status TickHide(Actor& a, V3 head, V3 fwd, V3 toMenu, float away, float off, float dt) {
    if (behindYou) {
      HideSeek::Pose(0.1f, v3(0, 0, 0), 0);
      a.LookAt(add(head, v3(0, -0.15f, 0)), 0.3f);
      if (lookedBack || off < 35) return FoundMe(a);
      if ((peek -= dt) <= 0) {
        peek = Rng::Range(4, 8);
        if (Rng::Chance(0.35f)) Voice::Play(Voice::Sound::Giggle);
      }
      if (t > wait && front > 1.0f) return BeginSneak(a, head, toMenu);
      return Status::Running;
    }
    bool looking = off < 30;
    if ((peek -= dt) <= 0) peek = Rng::Range(4, 7), peeking = 0.8f;
    peeking -= dt;
    float low = looking || peeking <= 0 ? 0.5f : 0.32f;
    V3 to = sub(flat(sofa), flat(a.Position()));
    V3 lean = len(to) > 0.05f ? mul(norm(to), 0.16f) : v3(0, 0, 0);
    HideSeek::Pose(low, lean, 0);
    if (peeking > 0 && !looking) a.LookAt(add(head, v3(0, -0.1f, 0)), 0.3f);
    else a.LookAt(add(a.Position(), add(mul(lean, 4), v3(0, 0.6f, 0))), 0.3f);
    if (looking && !ducked) ducked = true, ((void)0);
    if (front > 1.2f && (lookedBack || t > wait)) return BeginSneak(a, head, toMenu);
    return Status::Running;
  }

  Status BeginSneak(Actor& a, V3 head, V3 toMenu) {
    target = HideSeek::BehindYou(head, toMenu, 0.42f);
    a.WalkTo(target, YawTo(a.Position(), flat(head)));
    a.SetWalkSpeed(0.5f);
    a.AnimSpeed(0.75f);
    Go(Phase::Sneak, "sneaking up on player");
    return Status::Running;
  }
  Status TickSneak(Actor& a, V3 head, V3 toMenu, float away, float off, float dt) {
    HideSeek::Pose(0.14f, v3(0, 0, 0), 0);
    a.LookAt(add(head, v3(0, -0.15f, 0)), 0.3f);
    float d = len(flat(sub(a.Position(), head)));
    if (t > 0.4f && (away > 100 || (off < 40 && d < 4))) {
      a.WalkTo(a.Position(), YawTo(a.Position(), flat(head)) + (innocentSide = Rng::Chance(0.5f) ? 1.0f : -1.0f) * 70);
      a.AnimSpeed(1);
      a.Face(Expression::Relaxed, 0.6f, 3);
      a.Say(Rng::Chance(0.6f) ? "mmm~ hm hm~" : "hm~ hmm, nothing~");
      Go(Phase::Innocent, "acting innocent");
      return Status::Running;
    }
    V3 now = HideSeek::BehindYou(head, toMenu, 0.42f);
    if (len(sub(now, target)) > 0.3f) target = now, a.WalkTo(target, YawTo(a.Position(), flat(head))), a.SetWalkSpeed(0.5f);
    if (a.Moving() && t < 25) return Status::Running;
    if (d > 0.8f) return Out(a, 1);
    a.AnimSpeed(1);
    a.WalkTo(a.Position(), YawTo(a.Position(), add(flat(head), mul(norm(flat(toMenu)), 1.0f))));
    if (!Voice::Play(Voice::Sound::Boo)) Voice::Play(Voice::Sound::Gasp);
    a.Say("boo!");
    a.Face(Expression::Joy, 1, 2);
    HandHaptics::Tap(0, true), HandHaptics::Tap(1, true);
    a.Feel().valence = clamp01(a.Feel().valence + 0.04f), a.Feel().affection = clamp01(a.Feel().affection + 0.004f);
    Go(Phase::Scare, "boo!");
    return Status::Running;
  }

  Status FoundMe(Actor& a) {
    static char const* const lines[] = {"ehehe, found me~", "aww, you found me!", "hehe! how did you know?"};
    a.Say(Pick(lines));
    a.Face(Expression::Joy, 0.9f, 2.5f);
    a.Feel().valence = clamp01(a.Feel().valence + 0.03f);
    Go(Phase::Found, "found");
    return Status::Running;
  }
  Status Bored(Actor& a) {
    a.AnimSpeed(1);
    a.Face(Expression::Angry, 0.3f, 2);
    a.Say(Rng::Chance(0.5f) ? "mou... you forgot me" : "hmph. no fun");
    return Out(a, 2);
  }
  Status Out(Actor& a, float seconds) {
    outFor = seconds;
    Go(Phase::Out, "");
    return Status::Running;
  }

  Phase phase = Phase::Done;
  float awayFor = 0;
  float t = 0, total = 0, started = 0, peek = 0, peeking = 0, wait = 0, front = 0, outFor = 0, innocentSide = 1;
  bool sneaky = false, behindYou = false, lookedBack = false, ducked = false;
  V3 spot{0, 0, 0}, target{0, 0, 0}, sofa{0, 0, 0};
  Q sofaTurn{0, 0, 0, 1};
  int leg = 0;
  NodShake nodShake;
};
PALSABER_INTENTION(HideSeekGame);
}

namespace HideSeek {
}
}
