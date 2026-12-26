#include "Core/PrivateLog.hpp"
#include "Npc/Catch.hpp"
#include "Npc/Snack.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

#include "Brain/Personality.hpp"
#include "Brain/Tired.hpp"
#include "Npc/BallGame.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/Content.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/Photos.hpp"
#include "Npc/RpsPump.hpp"
#include "Npc/WaterBottle.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Catch {
using namespace M;
using namespace BallGame;

namespace {
V3 Up() { return v3(0, 1, 0); }
constexpr float kLieFor = 3.0f;
constexpr float kForgotten = 12.0f;
using Rps::kLookAway;
constexpr float kAwayTold = 1.0f;
constexpr float kAtBall = 30;
constexpr float kStepMost = 0.34f, kCrouchMost = 0.2f;
constexpr float kSees = 0.14f;

enum class Where { None, Yours, Air, Hers, Floor };
Where where = Where::None;
Ball ball;
bool byHer = false;
float flown = 0, lain = 0;
float size = 0;
bool vanish = false;
V3 heldOff{0, 0, 0};
bool easeIn = false;
V3 spin{0, 0, 0};
Q turn{0, 0, 0, 1};
float clearFor = 0;
SafePtrUnity<UnityEngine::GameObject> ballGo;
float ballScale = 1;

YourHands yours;
Rally rally;
Pace pace;
float holdingFor = 0;
int yourMisses = 0;

enum class Her { Idle, TakeOut, Show, Hold, WindUp, Follow, Reach, Absorb, Rub, PickUp, Trick, Sulk, PutAway };
Her her = Her::Idle;
float t = 0;
bool playing = false, joined = false, wantsHer = false, over = false, fetch = false;
float waitingToJoin = 0;
bool herIdea = false, youLooked = false;
bool declined = false;
bool invited = false;
float lost = 0;
bool playedAlong = false;
bool youIn = false;
bool gaveWay = false;
float outFor[2] = {0, 0};
bool rightHand = true;
float wait = 1;
bool feint = false;
int feints = 0;
Plan plan;
bool willCatch = false, planned = false;
V3 missBy{0, 0, 0};
float seenFor = 0;
float away = 0, calledAt = 0;
int calls = 0;
bool musicWas = false;
V3 hurtAt{0, 0, 0};
enum class Sulk { Looks, Pouts, Sighs, Shrugs, Alone } sulk = Sulk::Looks;
int refusals = 0;
float sore = 0;
float crossFor = 0;
bool crossTold = false;
float joyGiven = 0;
float inviteAgo = 1e9f;
float trickYaw = 0;
bool hundred = false;
bool dancing = false;

struct Arm {
  V3 at{0, 0, 0}, normal{0, 0, 1}, fingers{0, 1, 0};
  float w = 0;
} arms[2];
struct Step {
  V3 shift{0, 0, 0};
  float crouch = 0, bow = 0, w = 0;
  bool on = false;
} step;

struct Spring {
  float x = 0, v = 0;
  void To(float target, float rate, float dt) {
    for (int n = std::max(1, (int)std::ceil(dt / 0.012f)), i = 0; i < n; i++) {
      v += (rate * rate * (target - x) - 1.3f * rate * v) * dt / n;
      x += v * dt / n;
    }
  }
};
struct Swing {
  Spring lean, twist, dip, side;
  float power = 0.5f, speed = 2.4f;
  bool sounded = false;
  bool Moving() const { return std::abs(lean.x) > 0.004f || std::abs(side.x) > 0.004f || std::abs(twist.x) > 0.5f || std::abs(dip.x) > 0.003f || std::abs(lean.v) > 0.03f; }
} swing;

template <size_t N>
char const* Pick(char const* const (&lines)[N]) { return lines[Rng::RangeInt(0, (int)N - 1)]; }

void Sound(char const* name, Voice::Sound otherwise) {
  Voice::Sound s;
  Voice::Play(Voice::Parse(name, s) ? s : otherwise);
}

void Set(Her h) { her = h, t = 0; }
bool Alone() { return her == Her::Trick || (her == Her::Sulk && sulk == Sulk::Alone); }

void Launch(V3 vel, bool hers, float clear) {
  ball.vel = vel, ball.bounces = 0, ball.resting = false;
  where = Where::Air;
  byHer = hers, flown = 0, clearFor = clear, planned = false, seenFor = hers ? 0 : seenFor;
}
void TakenOut(Where by) {
  where = by;
  size = 0, vanish = false, heldOff = v3(0, 0, 0), holdingFor = 0, fetch = false, declined = false;
}

UnityEngine::GameObject* Primitive(UnityEngine::PrimitiveType type, char const* name) {
  auto go = UnityEngine::GameObject::CreatePrimitive(type);
  if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
  go->set_name(name);
  UnityEngine::Object::DontDestroyOnLoad(go);
  go->SetActive(false);
  return go;
}

UnityEngine::GameObject* MakeBall() {
  if (ballGo) return ballGo.ptr();
  if (auto prefab = Content::Prop("ball")) {
    auto go = UnityEngine::Object::Instantiate(prefab);
    go->set_name("PalSaberBall");
    UnityEngine::Object::DontDestroyOnLoad(go);
    go->SetActive(false);
    ballGo = go;
    ballScale = 1;
  } else {
    ballGo = Primitive(UnityEngine::PrimitiveType::Sphere, "PalSaberBall");
    ballScale = 2 * kRadius;
  }
  return ballGo.ptr();
}

struct Flake {
  SafePtrUnity<UnityEngine::GameObject> go;
  V3 pos{0, 0, 0}, vel{0, 0, 0}, axis{0, 1, 0};
  float spin = 0, phase = 0;
};
std::vector<Flake> flakes;
float party = -1;

void Party(V3 from) {
  Guard("Catch confetti", [&] {
    auto proto = MakeBall()->GetComponentInChildren<UnityEngine::Renderer*>();
    if (flakes.empty() && proto) {
      UnityEngine::Color const colours[] = {{1, 0.35f, 0.55f, 0}, {0.2f, 0.85f, 0.85f, 0}, {1, 0.85f, 0.25f, 0}, {0.6f, 0.45f, 1, 0}, {0.45f, 0.95f, 0.45f, 0}};
      static SafePtrUnity<UnityEngine::Material> mats[5];
      int n = 0;
      for (auto& c : colours) {
        auto m = UnityEngine::Material::New_ctor(proto->get_sharedMaterial());
        m->set_color(c);
        UnityEngine::Object::DontDestroyOnLoad(m);
        mats[n++] = m;
      }
      for (int i = 0; i < 50; i++) {
        auto go = Primitive(UnityEngine::PrimitiveType::Cube, "PalSaberConfetti");
        go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(mats[i % 5].ptr());
        Flake f;
        f.go = go;
        flakes.push_back(f);
      }
    }
    for (auto& f : flakes) {
      if (!f.go) continue;
      float a = Rng::Range(0.0f, 2 * PI), out = Rng::Range(0.3f, 1.5f);
      f.pos = from;
      f.vel = v3(std::cos(a) * out, Rng::Range(2.2f, 4.2f), std::sin(a) * out);
      f.axis = norm(v3(Rng::Range(-1.0f, 1.0f), Rng::Range(-0.4f, 0.4f), Rng::Range(-1.0f, 1.0f)));
      f.spin = Rng::Range(250.0f, 700.0f), f.phase = Rng::Range(0.0f, 6.0f);
      f.go->SetActive(true);
    }
    party = 0;
  });
}
void StepParty(float floorY, float dt) {
  if (party < 0) return;
  party += dt;
  bool done = party > 6;
  for (auto& f : flakes) {
    if (!f.go) continue;
    if (done) {
      f.go->SetActive(false);
      continue;
    }
    bool lies = f.pos.y <= floorY + 0.006f;
    if (!lies) {
      f.vel = mul(f.vel, std::exp(-1.9f * dt));
      f.vel.y -= 3.2f * dt;
      f.phase += dt;
      f.pos = add(f.pos, mul(add(f.vel, v3(0.25f * std::sin(5 * f.phase), 0, 0.25f * std::cos(4 * f.phase))), dt));
      f.pos.y = std::max(f.pos.y, floorY + 0.005f);
    }
    float left = 1 - smoothstep(party - 5);
    auto tr = f.go->get_transform();
    tr->SetPositionAndRotation(f.pos, lies ? euler(0, f.spin, 0) : Q::AngleAxis(f.spin * f.phase, f.axis));
    tr->set_localScale(mul(v3(0.022f, 0.001f, 0.014f), left));
  }
  if (done) party = -1;
}

void Gone() {
  where = Where::None;
  vanish = false;
  size = 0;
  if (ballGo) ballGo->SetActive(false);
}

void Feels(Actor& a, char const* why, float mood, float affection) {
  auto& m = a.Feel();
  float k = CurrentPersonality().mood.reactivity;
  m.valence = clamp01(m.valence + mood * k);
  m.affection = clamp01(m.affection + affection * k);
}

void EndGame(char const* why) {
  if (!playing) return;
  rally.Broken();
  playing = herIdea = fetch = wantsHer = hundred = false;
  over = true;
  joyGiven = 0;
  declined = where == Where::Yours;
  if (where == Where::Hers) {
    if (joined && her != Her::PutAway) Set(Her::PutAway);
    else if (!joined) vanish = true;
  } else if (her != Her::Rub && her != Her::Sulk) {
    Set(Her::Idle);
  }
}

void TurnedDown(Actor& a, char const* how, float weight) {
  refusals++;
  auto const& m = a.Feel();
  auto const& persona = CurrentPersonality();
  weight *= 1 + 0.35f * std::min(refusals - 1, 4);
  bool hasBall = where == Where::Hers;
  EndGame(how);
  Feels(a, how, -0.07f * weight, -0.008f * weight);
  float w[5] = {0.5f + 0.7f * persona.shyness + 0.4f * m.affection,
                0.2f + 0.9f * std::max(0.0f, 0.55f - m.valence) + 0.3f * std::min(refusals - 1, 3) + (weight > 1.5f ? 0.3f : 0.0f),
                0.4f + 0.4f * (1 - m.arousal),
                a.HasAnim("Shrug") ? 0.35f * (1 - 0.5f * persona.shyness) : 0.0f,
                hasBall ? 0.2f + 0.6f * m.mischief + 0.3f * m.arousal : 0.0f};
  float r = Rng::Range(0.0f, w[0] + w[1] + w[2] + w[3] + w[4]);
  int k = 0;
  while (k < 4 && r >= w[k]) r -= w[k++];
  sulk = (Sulk)k;
  static char const* const names[] = {"looks at the ball", "pouts", "sighs", "shrugs", "plays alone"};
  switch (sulk) {
    case Sulk::Looks:
      a.Face(Expression::Sad, 0.6f, 3.2f);
      a.Say("aww... okay");
      break;
    case Sulk::Pouts:
      a.Face(Expression::Angry, 0.5f, 3.2f);
      a.Say(refusals >= 3 ? "hmph! I won't ask again" : "mou...");
      break;
    case Sulk::Sighs:
      a.Face(Expression::Sad, 0.4f, 3);
      a.CloseEyes(0.8f);
      Voice::Play(Voice::Sound::Sigh);
      a.Say("...maybe later");
      break;
    case Sulk::Shrugs:
      a.Face(Expression::Relaxed, 0.5f, 2.5f);
      a.Say("okay, another time");
      break;
    case Sulk::Alone:
      a.Face(Expression::HalfLidded, 0.5f, 4);
      a.Say("fine, I'll play by myself~");
      break;
  }
  Set(Her::Sulk);
}

void Enjoys(Actor& a, char const* why, float mood, float affection, bool log) {
  affection = std::min(affection, std::max(0.0f, 0.09f - joyGiven));
  joyGiven += affection;
  if (log) return Feels(a, why, mood, affection);
  auto& m = a.Feel();
  m.valence = clamp01(m.valence + mood), m.affection = clamp01(m.affection + affection);
}

void Missed(char const* who) {
  if (int n = rally.Broken()) ((void)0);
}

void Caught(Actor& a, bool herCatch) {
  using Mark = BallGame::Rally::Mark;
  auto mark = rally.Caught();
  int n = rally.Count();
  if (n <= 3 || n % 5 == 0) ((void)0);
  auto& m = a.Feel();
  auto const& persona = CurrentPersonality().mood;
  m.On(Feel::Caught, persona);
  Enjoys(a, "", 0.006f, 0.0006f, false);
  if (n == 5) refusals = 0;
  if (n >= 10) sore = 0;
  switch (mark) {
    case Mark::Ten:
      a.Face(Expression::Joy, 0.9f, 2.5f);
      a.Say("ten! nice~");
      Enjoys(a, "ten in a row", 0.05f, 0.008f, true);
      Voice::Play(Voice::Sound::Yay);
      break;
    case Mark::TwentyFive:
      a.Face(Expression::Joy, 1, 3);
      a.FaceMicro(MicroKind::BrowFlash, 1);
      a.Say("twenty-five!! we're good at this");
      Voice::Play(Voice::Sound::Yay);
      m.On(Feel::Rally25, persona);
      Enjoys(a, "twenty-five in a row", 0.07f, 0.012f, true);
      break;
    case Mark::Fifty:
      a.Face(Expression::Surprised, 0.7f, 1);
      a.Say("fifty?! don't drop it now!");
      Voice::Play(Voice::Sound::Laugh);
      m.On(Feel::Rally50, persona);
      Enjoys(a, "fifty in a row", 0.10f, 0.018f, true);
      break;
    case Mark::Hundred:
      ((void)0);
      hundred = true;
      m.On(Feel::Rally100, persona);
      Enjoys(a, "a hundred in a row", 0.2f, 0.035f, true);
      break;
    case Mark::Record:
      Enjoys(a, "a new record", 0.05f, 0.008f, true);
      a.Face(Expression::Joy, 1, 2.5f);
      a.Say("a new record! yay!");
      Voice::Play(Voice::Sound::Yay);
      break;
    case Mark::None:
      if (herCatch && Rng::Chance(0.12f)) {
        a.Face(Expression::Joy, Rng::Range(0.4f, 0.8f), 1.5f);
      } else if (!herCatch && Rng::Chance(0.1f)) {
        a.Face(Expression::Joy, 0.6f, 1.2f);
        a.Say(Rng::Chance(0.5f) ? "nice catch!" : "ooh!");
      }
      break;
  }
}

bool Hurt(Actor& a, V3 spot, V3 herHead, Q bodyRot, float speed, bool onHead, bool saw) {
  auto& m = a.Feel();
  bool hard = speed > 4.2f || (onHead && speed > 2.8f);
  a.Nudge("a ball");
  a.LookAtPlayer(hard ? 3.0f : 2.0f);
  if (!hard) {
    if (saw) {
      a.Face(Expression::Joy, 0.5f, 1.5f);
      a.Say(Rng::Chance(0.5f) ? "oops~" : "ah- missed it");
    } else {
      a.Face(Expression::Surprised, 0.7f, 1.0f);
      a.FaceMicro(MicroKind::BrowFlash, 1);
      a.Say("huh?!");
      sore += 0.4f;
    }
    return false;
  }
  float before = sore;
  sore += saw ? 1.0f : 1.3f;
  bool enough = sore >= 2.6f;
  bool laughs = !enough && Rng::Chance(std::clamp(0.2f + 0.6f * m.valence + 0.2f * m.mischief - 0.3f * before, 0.0f, 0.85f));
  Sound("ouch", Voice::Sound::Gasp);
  a.CloseEyes(0.35f);
  a.HeadTilt(onHead ? 9.0f : 4.0f, Rng::Chance(0.5f) ? 6.0f : -6.0f, 0.5f);
  a.Face(laughs ? Expression::Joy : enough || before > 1 ? Expression::Angry : Expression::Sad, laughs ? 0.7f : 0.6f, enough ? 5.0f : 3.0f);
  static char const* const funny[] = {"ow! haha, hey!", "ouch! hehe, just you wait"};
  static char const* const sulky[] = {"ow...", "ouch! that hurt...", "ow! gently!"};
  a.Say(enough ? "that's enough! I'm not playing with you" : before > 1 ? "mou! softer!" : laughs ? Pick(funny) : Pick(sulky));
  float worse = std::min(2.2f, 1 + before);
  Feels(a, saw ? "hit by the ball" : "hit by the ball while not looking", (laughs ? -0.02f : -0.05f) * worse, before < 0.5f ? -0.002f : -0.006f * worse);
  if (enough) {
    crossFor = Rng::Range(80.0f, 130.0f);
    crossTold = false;
    EndGame("hit too often");
  }
  if (her != Her::Idle && her != Her::Reach && her != Her::Follow) return enough;
  hurtAt = rot(inv(bodyRot), sub(spot, herHead));
  if (onHead) hurtAt = v3(std::clamp(hurtAt.x, -0.05f, 0.05f), 0.15f, 0.10f);
  else hurtAt = v3(std::clamp(hurtAt.x, -0.12f, 0.12f), std::clamp(hurtAt.y, -0.5f, -0.2f), 0.10f);
  Set(Her::Rub);
  return enough;
}

void Begins(Actor& a) {
  playing = playedAlong = youIn = true;
  over = herIdea = false;
  waitingToJoin = 0, feints = yourMisses = 0, joyGiven = 0, refusals = 0;
  if (inviteAgo > 120) Feels(a, "player wants to play", 0.07f, 0.012f);
  inviteAgo = 0;
}

struct Frame {
  V3 shoulder[2], front, side;
  float arm = 0.45f;
};

void CatchLean(Frame const& f, Plan const& plan, float w, float& lean, float& side, float& twist) {
  V3 mid = add(lerp(f.shoulder[0], f.shoulder[1], 0.5f), plan.step);
  V3 d = sub(plan.at, mid);
  float fwd = dot(d, f.front), sd = dot(d, f.side);
  lean += w * std::clamp(0.3f * (fwd - 0.22f) + (d.y < -0.35f ? 0.03f : 0.0f), -0.02f, 0.09f);
  side += w * std::clamp(0.3f * sd, -0.08f, 0.08f);
  twist += w * std::clamp(0.45f * RAD * std::atan2(sd, std::max(0.12f, fwd)), -22.0f, 22.0f);
}

bool InHand(Body& body, bool r, V3& out) {
  V3 wrist;
  Q f;
  float palm;
  if (body.HandFrame(r, wrist, f, palm)) {
    out = add(wrist, rot(f, v3((r ? -1 : 1) * (kRadius + 0.012f), 0, palm * 0.95f)));
    return true;
  }
  return body.PalmPosition(r, out);
}

void Aim(bool r, V3 at, V3 normal, V3 fingers, float weight, float rate, float dt) {
  Arm& x = arms[r ? 1 : 0];
  normal = norm(normal);
  fingers = sub(fingers, mul(normal, dot(fingers, normal)));
  fingers = len(fingers) > 0.05f ? norm(fingers) : x.fingers;
  if (x.w < 0.02f) x.at = at, x.normal = normal, x.fingers = fingers;
  float k = damp(rate, dt);
  x.at = lerp(x.at, at, k);
  x.normal = norm(lerp(x.normal, normal, k)), x.fingers = norm(lerp(x.fingers, fingers, k));
  x.w += std::clamp(weight - x.w, -3.5f * dt, 6.0f * dt);
}
void Pose(Body& body, bool r, V3 shoulder) {
  Arm& x = arms[r ? 1 : 0];
  if (x.w <= 0.001f) return;
  float w = smoothstep(x.w);
  V3 wrist = sub(sub(add(shoulder, x.at), mul(x.fingers, 0.072f)), mul(x.normal, kRadius + 0.012f));
  body.ApplyReach(r, wrist, w);
  body.FacePalm(r, x.normal, x.fingers, w);
  body.OpenHand(r, w, 1);
}

void WindsUp(Actor& a, Input const& in) {
  auto const& m = a.Feel();
  float lively = clamp01(0.45f * m.arousal + 0.3f * m.energy + 0.25f * m.valence);
  bool zippy = rally.Count() >= 4 && Rng::Chance(0.05f + 0.08f * m.mischief);
  swing.speed = std::min(4.0f, pace.Speed() * (0.94f + 0.12f * lively + Rng::Jitter(0.06f)) * (zippy ? 1.18f : 1.0f));
  float flies = std::min(swing.speed, std::max(0.3f, len(flat(sub(in.yourHead, in.herHead))) - 0.5f) / 0.55f);
  swing.power = std::clamp(0.4f + 0.3f * (flies - 1.9f) + 0.5f * (lively - 0.5f) + (zippy ? 0.3f : 0.0f) + Rng::Jitter(0.15f), 0.25f, 1.25f);
}
void ThrowSound() {
  auto next = rally;
  bool now = !swing.sounded && next.Caught() == BallGame::Rally::Mark::None && Rng::Chance(0.12f + 0.22f * swing.power);
  swing.sounded = now;
  if (now) Voice::Play(Voice::Has(Voice::Sound::Throw) ? Voice::Sound::Throw : Voice::Sound::Effort);
}

void Throw(Actor& a, Input const& in) {
  V3 to = norm(flat(sub(ball.pos, in.yourHead)));
  V3 side = v3(to.z, 0, -to.x);
  float lean = 0;
  for (auto& h : in.hand)
    if (h.found && h.pos.y > in.yourHead.y - 0.65f) lean += std::clamp(dot(sub(h.pos, in.yourHead), side), -0.2f, 0.2f) * 0.5f;
  V3 target = add(add(in.yourHead, v3(0, -0.42f, 0)), add(mul(to, 0.25f), mul(side, std::clamp(lean + Rng::Jitter(0.07f), -0.18f, 0.18f))));
  Launch(Toss(ball.pos, target, swing.speed), true, 0.35f);
  spin = mul(side, Rng::Range(250.0f, 420.0f));
}

void WatchYou(Actor& a, Input const& in, bool atHer, float dt) {
  if (!playing || !joined || (herIdea && !youLooked)) {
    away = 0;
    return;
  }
  bool plays = atHer;
  if (where != Where::None) plays |= dot(norm(in.yourForward), norm(sub(ball.pos, in.yourHead))) > std::cos(kAtBall * DEG);
  if (where == Where::Floor)
    for (auto& h : in.hand) plays |= h.found && len(sub(h.pos, ball.pos)) < 0.45f;
  static char const* const has[] = {"no ball", "player has it", "the ball is in the air", "companion has it", "the ball is on the floor"};
  if (plays) {
    if (away >= kAwayTold) ((void)0);
    away = 0;
    return;
  }
  if (where == Where::Air && byHer && !Alone()) return;
  float was = away;
  away += dt;
  if (was < kAwayTold && away >= kAwayTold) ((void)0);
  if (away < kLookAway || where == Where::Air || (her != Her::Idle && her != Her::Hold)) return;
  if (herIdea && !playedAlong) refusals++;
  auto had = where;
  EndGame("player looked away");
  if (had == Where::Yours && yours.Holding() >= 0) yours.Let(yours.Holding());
  if (had == Where::Yours || had == Where::Floor) vanish = true;
  away = 0;
  a.LookAtPlayer(1.5f);
  a.Face(Expression::Relaxed, 0.5f, 2);
  a.Say(Rng::Chance(0.6f) ? "okay, later~" : "enough? okay, later~");
}

void StepHer(Actor& a, Body& body, UnityEngine::Transform* self, Input const& in, Frame const& f, float dt) {
  t += dt;
  bool still = !a.Moving(), standing = a.Now().posture == Posture::Standing;
  V3 const up = Up(), front = f.front;
  V3 you = flat(sub(in.yourHead, in.herHead));
  V3 toYou = len(you) > 0.05f ? norm(you) : front;
  bool youLook = Rps::InView(in.yourHead, in.yourForward, in.herHead);
  bool aimed[2] = {false, false};
  auto s = [&](bool r) { return mul(f.side, r ? 1.0f : -1.0f); };
  auto aim = [&](bool r, V3 at, V3 normal, V3 fingers, float rate, float weight = 1) {
    aimed[r ? 1 : 0] = true;
    Aim(r, at, normal, fingers, weight, rate, dt);
  };
  auto hold = [&](float rate) {
    aim(rightHand, add(add(mul(front, 0.27f), mul(s(rightHand), 0.02f)), v3(0, -0.17f, 0)), add(mul(up, 0.9f), mul(front, 0.25f)), front, rate);
  };
  auto behind = [&](float rate) {
    aim(rightHand, add(add(mul(front, -0.14f), mul(s(rightHand), 0.08f)), v3(0, -0.42f, 0)), mul(s(rightHand), -1), mul(up, -1), rate);
  };
  bool bodyOn = false;
  V3 shift{0, 0, 0};
  float crouch = 0, bow = 0;
  float lean = 0, twist = 0, dip = 0, sideLean = 0;

  if (in.music && !musicWas) EndGame("a song preview started");
  musicWas = in.music;
  WatchYou(a, in, youLook, dt);

  if (where == Where::Air && !byHer) {
    bool looks = dot(norm(in.herForward), norm(sub(ball.pos, in.herHead))) > std::cos(62 * DEG);
    seenFor = looks && (joined || in.noticesYou) ? seenFor + dt : std::max(0.0f, seenFor - 2 * dt);
    if (joined && her != Her::Sulk) a.LookAt(ball.pos, 0.25f);
    bool free = her == Her::Idle || her == Her::Follow || (her == Her::Rub && t > 0.8f);
    if (free && !planned && seenFor > kSees && in.herArms && (joined || (in.canJoin && crossFor <= 0)) && ball.bounces == 0) {
      planned = true;
      bool mayStep = still && standing && joined;
      plan = PlanCatch(ball, f.shoulder, front, f.arm, self->get_position().y, mayStep ? kStepMost : 0, mayStep ? kCrouchMost : 0.04f, 0.1f);
      if (plan.ok) {
        auto const& m = a.Feel();
        V3 v = add(ball.vel, v3(0, -kGravity * plan.in, 0));
        float skill = clamp01(0.35f + 0.35f * m.energy + 0.2f * m.arousal + 0.004f * rally.Count());
        float p = Chance(len(v), skill, len(plan.step) > 0.03f);
        if (plan.in < 0.28f) p *= 0.75f;
        willCatch = Rng::Chance(p);
        missBy = willCatch ? v3(0, 0, 0)
                           : add(mul(f.side, (Rng::Chance(0.5f) ? 1.0f : -1.0f) * Rng::Range(0.07f, 0.12f)), v3(0, Rng::Range(-0.06f, 0.08f), 0));
        rightHand = plan.right;
        Set(Her::Reach);
      } else {
      }
    }
  } else {
    seenFor = 0;
  }

  switch (her) {
    case Her::Idle:
      if (joined && playing && still && (where == Where::Yours || (where == Where::Air && !byHer && !planned))) {
        float apart = 0.5f * len(sub(f.shoulder[1], f.shoulder[0]));
        for (bool r : {true, false})
          aim(r, add(add(mul(front, 0.24f), mul(s(r), 0.085f - apart)), v3(0, -0.19f + 0.008f * std::sin(2.6f * t), 0)),
              add(add(mul(front, 0.45f), mul(up, 0.45f)), mul(s(r), -0.75f)), add(add(mul(front, 0.85f), mul(up, 0.45f)), mul(s(r), -0.05f)), 7);
        lean = 0.02f, dip = 0.015f;
      }
      break;

    case Her::TakeOut:
      if (t < 0.45f) behind(11);
      else hold(9);
      if (t > 0.42f && where == Where::None) TakenOut(Where::Hers);
      if (t < 1.0f) break;
      if (where != Where::Hers) {
        Set(Her::Idle);
      } else if (herIdea && !youLooked) {
        Set(Her::Show);
        calls = 0, calledAt = -9;
      } else {
        Set(Her::Hold);
        wait = Rng::Range(0.5f, 1.0f);
      }
      break;

    case Her::Show: {
      bool r = rightHand;
      float w = std::sin(7.5f * t) * (std::fmod(t, 2.4f) < 1.5f ? 1.0f : 0.15f);
      aim(r, add(add(mul(front, 0.22f), mul(s(r), 0.12f + 0.05f * w)), v3(0, 0.16f, 0)), toYou, add(up, mul(s(r), 0.25f * w)), 12);
      a.LookAtPlayer(0.5f);
      if (t - calledAt > 3.2f && calls < 4) {
        calledAt = t;
        a.Face(Expression::Joy, 0.75f, 2.5f);
        static char const* const first[] = {"hey~! catch?", "want to play catch?", "look what I've got~"};
        static char const* const again[] = {"over here~!", "heeey~", "catch! come on~"};
        Sound("call", Voice::Sound::Hm);
        a.Say(calls == 0 ? Pick(first) : Pick(again));
        calls++;
      }
      if (youLook && t > 0.6f) {
        youLooked = true;
        Set(Her::Hold);
        wait = Rng::Range(0.7f, 1.1f);
        a.Face(Expression::Joy, 0.9f, 2);
        a.FaceMicro(MicroKind::BrowFlash, 1);
      } else if (t > 13) {
        TurnedDown(a, "player never looked", 0.8f);
      }
      break;
    }

    case Her::Hold:
      hold(10);
      if (where != Where::Hers) {
        Set(Her::Idle);
      } else if (!playing) {
        Set(Her::PutAway);
      } else if (hundred && still && standing && in.herArms) {
        hundred = false;
        trickYaw = self->get_eulerAngles().y;
        Set(Her::Trick);
        a.Face(Expression::Joy, 1, 9);
        Voice::Play(Voice::Sound::Yay);
        a.Say("A HUNDRED!! watch this!");
      } else if (t > wait && youLook && still && standing && in.herArms && !in.hand[0].busy && !in.hand[1].busy) {
        Set(Her::WindUp);
        WindsUp(a, in);
        feint = rally.Count() >= 6 && feints < 3 && Rng::Chance(0.02f + 0.07f * a.Feel().mischief);
        if (feint) feints++, a.Face(Expression::Smug, 0.5f, 1.2f);
      }
      break;

    case Her::WindUp: {
      bool r = rightHand;
      float const p = swing.power, kBack = 0.29f + 0.08f * p;
      constexpr float kSwing = 0.24f;
      V3 back = add(add(mul(front, -0.07f - 0.05f * p), mul(s(r), 0.07f)), v3(0, -0.40f, 0)), out = add(add(mul(front, 0.36f), mul(s(r), -0.02f)), v3(0, -0.10f, 0));
      float turn = r ? 1.0f : -1.0f;
      if (t < kBack) {
        lean = -0.05f * p, twist = 13 * p * turn, dip = 0.03f * p;
        aim(r, back, add(front, mul(up, 0.15f)), mul(up, -1), 13);
        break;
      }
      if (t - dt < kBack && !feint) ThrowSound();
      lean = 0.10f * p, twist = -15 * p * turn;
      float u = clamp01((t - kBack) / kSwing);
      aim(r, add(lerp(back, out, u * u), v3(0, -0.07f * std::sin(PI * u), 0)), add(mul(front, 1 - 0.6f * u), mul(up, 0.15f + 0.8f * u)),
          add(mul(up, -1 + u), mul(front, u + 0.05f)), 45);
      if (u < 1) break;
      if (feint) {
        feint = false;
        Set(Her::Hold);
        wait = Rng::Range(1.1f, 1.6f);
        a.Face(Expression::Joy, 0.9f, 1.8f);
        Voice::Play(Voice::Sound::Giggle);
        a.Say("hehe, got you~");
      } else {
        Throw(a, in);
        Set(Her::Follow);
      }
      break;
    }

    case Her::Follow:
      if (t < 0.1f) lean = 0.10f * swing.power, twist = (rightHand ? -15 : 15) * swing.power;
      if (t < 0.25f)
        aim(rightHand, add(add(mul(front, 0.38f), mul(s(rightHand), -0.03f)), v3(0, 0.02f + 0.08f * swing.power, 0)), add(mul(front, 0.5f), up), add(front, mul(up, 0.5f)), 14);
      if (t > 0.5f) Set(Her::Idle);
      break;

    case Her::Reach: {
      bool r = plan.right;
      V3 against = norm(mul(ball.vel, -1));
      float left = plan.in - t;
      bodyOn = true, shift = plan.step, crouch = plan.crouch;
      CatchLean(f, plan, smoothstep(clamp01(t / std::max(0.15f, plan.in))), lean, sideLean, twist);
      V3 at = sub(add(plan.at, missBy), f.shoulder[r ? 1 : 0]);
      bool low = at.y < -0.24f;
      V3 normal = low ? add(mul(up, 0.7f), mul(against, 0.6f)) : add(against, mul(up, 0.1f));
      V3 fingers = low ? add(front, mul(s(r), 0.3f)) : add(up, mul(s(r), at.y > -0.05f ? 0.15f : 0.8f));
      aim(r, at, normal, fingers, left < 0.2f ? 30 : 16);
      if (std::abs(dot(sub(plan.at, lerp(f.shoulder[0], f.shoulder[1], 0.5f)), f.side)) < 0.2f)
        aim(!r, add(sub(plan.at, f.shoulder[r ? 0 : 1]), add(mul(s(!r), 0.085f), v3(0, -0.03f, 0))), add(against, mul(s(!r), -0.9f)),
            add(up, mul(s(!r), 0.4f)), 15, 0.95f);
      if (where != Where::Air) {
        Set(Her::Idle);
        break;
      }
      if (left > 0) break;
      if (willCatch) {
        where = Where::Hers;
        heldOff = v3(0, 0, 0);
        easeIn = true;
        Set(Her::Absorb);
        if (!joined) wantsHer = in.canJoin;
        if (!playing) Begins(a);
        Caught(a, true);
      } else {
        BounceOff(ball, norm(add(against, mul(up, 0.6f))), 0.25f);
        spin = mul(spin, -0.5f);
        clearFor = 0.3f;
        Missed("companion");
        a.Face(Expression::Surprised, 0.6f, 0.8f);
        static char const* const lines[] = {"ah-! so close", "oops!", "eek, too fast!"};
        a.Say(Pick(lines));
        Set(Her::Idle);
      }
      break;
    }

    case Her::Absorb: {
      float k = smoothstep(t / 0.35f);
      bodyOn = t < 0.2f, shift = mul(plan.step, 1 - k), crouch = plan.crouch * (1 - k);
      CatchLean(f, plan, 1 - k, lean, sideLean, twist);
      if (t < 0.3f) {
        Arm& x = arms[rightHand ? 1 : 0];
        V3 give = mul(norm(ball.vel), 0.08f * std::sin(PI * clamp01(t / 0.3f)));
        aim(rightHand, add(sub(plan.at, f.shoulder[rightHand ? 1 : 0]), give), x.normal, x.fingers, 22);
      } else {
        hold(8);
      }
      if (t > 0.5f) {
        Set(Her::Hold);
        wait = Rng::Range(0.25f, 0.6f) + (rally.Count() < 4 ? 0.35f : 0);
      }
      break;
    }

    case Her::Rub: {
      bool r = hurtAt.x >= -0.02f, high = hurtAt.y > 0;
      constexpr float kLength = 2.0f;
      V3 spot = add(in.herHead, rot(self->get_rotation(), hurtAt));
      V3 circle = add(mul(f.side, 0.028f * std::cos(8.5f * t)), v3(0, 0.022f * std::sin(8.5f * t), 0));
      V3 off = high ? norm(add(mul(front, 0.6f), mul(up, 0.8f))) : front;
      if (t > 0.1f && t < kLength - 0.35f)
        aim(r, sub(sub(add(spot, circle), mul(off, 0.02f)), f.shoulder[r ? 1 : 0]), mul(off, -1),
            high ? add(mul(s(r), -0.8f), mul(up, 0.4f)) : add(mul(s(r), -1), mul(up, 0.3f)), 12);
      if (t > kLength) Set(Her::Idle);
      break;
    }

    case Her::PickUp: {
      float down = smoothstep(std::min(t / 0.6f, (1.5f - t) / 0.6f));
      V3 near = flat(sub(ball.pos, self->get_position()));
      bodyOn = true, crouch = 0.32f * down, bow = 62 * down;
      if (where == Where::Hers) hold(6);
      else aim(rightHand, sub(ball.pos, f.shoulder[rightHand ? 1 : 0]), add(mul(up, -1), mul(front, -0.2f)), add(front, mul(up, -0.5f)), 12);
      if (where == Where::Floor) shift = mul(near, std::min(1.0f, 0.12f / std::max(0.12f, len(near))) * down);
      if (t < 1.3f) a.LookAt(ball.pos, 0.2f);
      if (t > 0.75f && where == Where::Floor) where = Where::Hers, heldOff = v3(0, 0, 0), easeIn = true, vanish = false;
      if (t > 1.6f || where == Where::Yours || where == Where::None || where == Where::Air) {
        fetch = false;
        Set(where == Where::Hers ? Her::Hold : Her::Idle);
        wait = Rng::Range(0.5f, 0.9f);
      }
      break;
    }

    case Her::Trick: {
      bool r = rightHand;
      constexpr float kGo = 0.5f, kHigh = 1.35f;
      float const rise = std::sqrt(2 * kGravity * kHigh), air = 2 * rise / kGravity, land = kGo + air;
      if (t < kGo) {
        bodyOn = true, crouch = 0.13f * smoothstep(t / 0.35f);
        aim(r, add(add(mul(front, 0.25f), mul(s(r), -0.06f)), v3(0, t < 0.36f ? -0.34f : 0.12f, 0)), up, front, t < 0.36f ? 12 : 40);
      } else if (t < land) {
        if (where == Where::Hers) {
          Launch(v3(0, rise, 0), true, land);
          spin = v3(300, 200, 0);
        }
        float u = (t - kGo) / air;
        self->set_rotation(euler(0, trickYaw + 360 * smoothstep(u / 0.75f), 0));
        a.LookAt(u < 0.7f ? add(in.herHead, add(front, v3(0, 0.5f, 0))) : ball.pos, 0.2f);
        if (u < 0.62f) {
          for (bool x : {true, false}) aim(x, add(mul(s(x), 0.30f), v3(0, -0.22f, 0)), add(front, mul(up, 0.4f)), add(s(x), mul(up, 0.2f)), 9, 0.9f);
        } else {
          V3 at = sub(ball.pos, f.shoulder[r ? 1 : 0]);
          aim(r, v3(at.x, std::clamp(at.y, -0.15f, 0.25f), at.z), up, front, 16);
        }
      } else {
        if (where == Where::Air) {
          where = Where::Hers, heldOff = v3(0, 0, 0), easeIn = true;
          self->set_rotation(euler(0, trickYaw, 0));
          Party(add(in.herHead, v3(0, 0.35f, 0)));
          Voice::Play(Voice::Sound::Laugh);
          a.Say("yaaay!!");
        }
        if (t < land + 0.7f) aim(r, add(mul(front, 0.2f), v3(0, 0.30f, 0)), up, front, 12);
        else if (!dancing && a.HasAnim("Dance_Loop")) dancing = true, a.Loop("Dance_Loop", 0.4f);
        if (t > land + (dancing ? 6.2f : 1.2f)) {
          a.Say("okay, again!");
          Set(Her::Hold);
          wait = 1.1f;
        }
      }
      break;
    }

    case Her::Sulk: {
      bool has = where == Where::Hers;
      float length = sulk == Sulk::Alone ? 4.2f : sulk == Sulk::Shrugs ? 2.4f : 3.0f;
      auto low = [&] { aim(rightHand, add(add(mul(front, 0.24f), mul(s(rightHand), 0.0f)), v3(0, -0.29f, 0)), add(up, mul(front, 0.1f)), front, 4.5f); };
      switch (sulk) {
        case Sulk::Looks:
          if (has) low();
          if (where != Where::None && t < 2.1f) a.LookAt(ball.pos, 0.2f);
          else a.LookAtPlayer(0.3f);
          if (t < 2.1f) a.HeadTilt(9, 0, 0.3f);
          break;
        case Sulk::Pouts:
          if (has) low();
          a.LookAt(add(in.herHead, add(mul(toYou, 0.5f), add(mul(f.side, hurtAt.x >= 0 ? 1.0f : -1.0f), v3(0, -0.15f, 0)))), 0.2f);
          break;
        case Sulk::Sighs:
          if (has) low();
          a.HeadTilt(12 * smoothstep(std::min(t / 0.7f, (length - t) / 0.7f)), 0, 0.2f);
          break;
        case Sulk::Shrugs:
          if (has && t < 0.45f) behind(11);
          if (has && t > 0.4f) vanish = true;
          if (t > 0.75f && t - dt <= 0.75f && still && standing && a.HasAnim("Shrug")) a.Once("Shrug", 0.25f);
          break;
        case Sulk::Alone: {
          hold(9);
          a.LookAt(add(in.herHead, add(mul(front, 0.5f), v3(0, where == Where::Air ? 0.05f : -0.2f, 0))), 0.2f);
          if (has && t < 3.4f && std::fmod(t, 1.05f) > 0.38f && std::fmod(t, 1.05f) < 0.55f) {
            Launch(v3(0, 1.9f, 0), true, 2);
            spin = mul(f.side, 300);
          } else if (where == Where::Air && ball.vel.y < -1.85f) {
            where = Where::Hers, heldOff = v3(0, 0, 0), easeIn = true;
          }
          break;
        }
      }
      if (t > length && where != Where::Air) Set(where == Where::Hers ? Her::PutAway : Her::Idle);
      else if (t > length + 1) Set(Her::Idle);
      break;
    }

    case Her::PutAway:
      if (t < 0.6f) behind(9);
      if (t > 0.4f && where == Where::Hers) vanish = true;
      if (t > 0.8f) Set(Her::Idle);
      break;
  }

  if (dancing && her != Her::Trick) {
    dancing = false;
    if (still) a.Loop("Idle_Loop", 0.4f);
  }
  for (int i : {0, 1})
    if (!aimed[i]) arms[i].w = std::max(0.0f, arms[i].w - 2.8f * dt);

  bodyOn = bodyOn && still && standing;
  float rate = bodyOn ? 13.0f : 7.0f;
  step.shift = lerp(step.shift, bodyOn ? shift : v3(0, 0, 0), damp(rate, dt));
  step.crouch += ((bodyOn ? crouch : 0) - step.crouch) * damp(rate, dt);
  step.bow += ((bodyOn ? bow : 0) - step.bow) * damp(11, dt);
  swing.lean.To(lean, 17, dt), swing.twist.To(twist, 17, dt), swing.dip.To(dip, 14, dt), swing.side.To(sideLean, 15, dt);
  if (bodyOn && (len(shift) > 0.02f || crouch > 0.01f)) step.on = true;
  if (swing.Moving() && still && standing) step.on = true;
  if (step.on) {
    bool home = !bodyOn && !swing.Moving() && len(step.shift) < 0.02f && step.crouch < 0.01f && body.PlayFeetHome();
    step.w = !still || !standing ? 0 : std::clamp(step.w + (home ? -4.0f : 7.0f) * dt, 0.0f, 1.0f);
    Body::PlayPose p;
    p.weight = step.w, p.shift = step.shift, p.crouch = step.crouch + std::max(0.0f, swing.dip.x), p.leaving = !bodyOn;
    p.lean = add(mul(front, swing.lean.x), mul(f.side, swing.side.x)), p.twist = swing.twist.x;
    body.ApplyPlayPose(p, dt);
    if (step.w <= 0) step.on = false, step.shift = v3(0, 0, 0), step.crouch = 0, swing.lean = swing.twist = swing.dip = swing.side = {};
  }
  if (step.bow > 0.5f) body.ApplyBow(step.bow);
}

void StepYours(Actor& a, Input const& in, V3 herTorso, float dt) {
  YourHands::Input y;
  for (int h = 0; h < 2; h++) {
    auto& i = in.hand[h];
    y.hand[h].found = i.found, y.hand[h].busy = i.busy || Photos::Near(h) || Confetti::ClaimsHand(h), y.hand[h].grip = i.grip, y.hand[h].pos = i.pos;
    y.hand[h].saber = outFor[h] > 0, outFor[h] = std::max(0.0f, outFor[h] - dt);
  }
  y.head = in.yourHead, y.forward = in.yourForward;
  y.mayTake = where == Where::None || (where == Where::Floor && her != Her::PickUp) || (where == Where::Air && flown > 1.2f && !Alone());
  if ((where == Where::Floor && her != Her::PickUp) || (where == Where::Air && (byHer || flown > 0.5f) && !Alone())) y.loose = &ball;
  auto e = yours.Update(y, dt);
  if (e.what != YourHands::Do::None) youIn = true;
  auto& hand = in.hand[e.hand];
  char const* name = e.hand == 1 ? "right" : "left";
  switch (e.what) {
    case YourHands::Do::None: break;
    case YourHands::Do::Take:
      ((void)0);
      Missed("player");
      TakenOut(Where::Yours);
      if (!hand.fake) HandHaptics::Tap(e.hand, true);
      break;
    case YourHands::Do::Catch:
    case YourHands::Do::PickUp: {
      bool caught = e.what == YourHands::Do::Catch;
      heldOff = sub(ball.pos, hand.pos);
      where = Where::Yours;
      holdingFor = 0, fetch = vanish = declined = false;
      if (caught && byHer) {
        yourMisses = 0;
        pace.YouCaught();
        Caught(a, false);
      }
      if (hand.fake) break;
      if (caught) HandHaptics::Clap(e.hand, 0.45f);
      else HandHaptics::Tap(e.hand, false);
      break;
    }
    case YourHands::Do::Throw: {
      V3 vel = Helped(ball.pos, e.vel, herTorso);
      Launch(vel, false, 0);
      if (playing) playedAlong = true;
      spin = mul(norm(v3(-vel.z, 0, vel.x)), -60 * len(vel));
      if (!hand.fake) HandHaptics::Tap(e.hand, false);
      break;
    }
    case YourHands::Do::PutBack:
      ((void)0);
      vanish = true;
      if (!playing) break;
      a.LookAtPlayer(2.5f);
      if (herIdea && !playedAlong) {
        TurnedDown(a, "offered ball put away", 1);
      } else {
        a.Face(Expression::Joy, 0.6f, 2.5f);
        a.Say(playedAlong ? "that was fun! again soon~" : "okay~");
        EndGame("player put ball away");
      }
      break;
    case YourHands::Do::Drop:
      ((void)0);
      Launch(e.vel, false, 0.2f);
      planned = true;
      if (playing && herIdea && !playedAlong) {
        Missed("player");
        a.LookAt(ball.pos, 1.8f);
        TurnedDown(a, "offered ball dropped", 1.8f);
      } else {
        Missed("player");
      }
      break;
  }
  if (where == Where::Yours && yours.Holding() < 0 && !vanish) vanish = true;
  if (yours.Holding() < 0 || where != Where::Yours) return;
  holdingFor += dt;
  if (!playing && !joined && !declined && holdingFor > 0.35f && in.noticesYou && in.canJoin) {
    if (crossFor > 0) {
      if (!std::exchange(crossTold, true)) {
        a.LookAtPlayer(2);
        a.ShakeHead(1.0f);
        a.Face(Expression::Angry, 0.45f, 2.5f);
        a.Say("hmph! no");
      }
    } else if (Tired::Ask(a, "catch") == Tired::Answer::TooTired) {
      declined = true;
    } else {
      Begins(a);
      wantsHer = true;
    }
  }
  if (playing && joined && holdingFor > 30) {
    a.Say("hm... later, then~");
    EndGame("ball held > 30 s");
  }
}

void StepBall(Actor& a, UnityEngine::Transform* self, Input const& in, float dt) {
  float floorY = self->get_position().y;
  clearFor -= dt;
  if (where == Where::Air) {
    flown += dt;
    int steps = std::max(1, (int)std::ceil(len(ball.vel) * dt / 0.04f));
    for (int i = 0; i < steps; i++) {
      Fly(ball, floorY, dt / steps);
      V3 normal;
      bool onHead = false;
      if (clearFor - dt <= 0 && her != Her::Reach && !Alone() && Touches(ball.pos, self->get_position(), in.herHead, normal, onHead)) {
        float speed = len(ball.vel);
        bool enough = Hurt(a, ball.pos, in.herHead, self->get_rotation(), speed, onHead, seenFor > kSees);
        BounceOff(ball, normal, 0.3f);
        if (enough) {
          V3 from = norm(flat(sub(in.herHead, in.yourHead)));
          ball.vel = add(mul(from, 1.6f), v3(from.z * 2.2f, 1.2f, -from.x * 2.2f));
        }
        clearFor = 0.6f;
        planned = true;
        if (!byHer) Missed("companion");
      }
      V3 off = flat(sub(ball.pos, in.yourHead));
      if (byHer && len(off) < 0.17f && ball.pos.y < in.yourHead.y - 0.25f && dot(flat(ball.vel), off) < 0) BounceOff(ball, norm(off), 0.15f);
    }
    if (ball.bounces == 0 || Alone()) return;
    where = Where::Floor, lain = 0;
    if (byHer) {
      if (outFor[0] > 0 || outFor[1] > 0) return ((void)0);
      yourMisses++;
      pace.YouMissed();
      Missed("player");
      if (playing && Rng::Chance(0.4f)) a.Say(Rng::Chance(0.5f) ? "almost!" : "whoops~");
    } else {
      Missed(planned ? "companion" : "player");
    }
    return;
  }
  if (where != Where::Floor) return;
  Fly(ball, floorY, dt);
  lain += dt;
  if (lain > kForgotten && her != Her::PickUp) vanish = true;
  if (!playing || !joined || lain < kLieFor || fetch || her != Her::Idle || a.Moving()) return;
  if (yourMisses >= 3 && outFor[0] <= 0 && outFor[1] <= 0) {
    if (herIdea && !playedAlong) return TurnedDown(a, "three balls missed", 1);
    a.Say("let's stop here~");
    return EndGame("three balls missed");
  }
  V3 p = flat(ball.pos), you = flat(in.yourHead);
  float angle = std::abs(std::atan2(p.x - you.x, p.z - you.z) * RAD);
  fetch = len(sub(p, flat(self->get_position()))) < 1.8f && len(sub(p, you)) > 0.6f && angle > 50 && len(p) < 2.7f;
  if (fetch) return;
  Gone();
  Set(Her::TakeOut);
}
}

void LateUpdate(Actor& a, Body& body, UnityEngine::Transform* self, Input const& in, float dt) {
  if (!self || dt <= 0) return;
  sore = std::max(0.0f, sore - dt / 60);
  crossFor = std::max(0.0f, crossFor - dt);
  inviteAgo += dt;
  if (!in.menu) {
    if (where != Where::None || playing || joined || ArmBusy()) Clear();
    return;
  }
  Frame f;
  Q bodyRot = self->get_rotation();
  f.front = norm(flat(rot(bodyRot, v3(0, 0, 1)))), f.side = v3(f.front.z, 0, -f.front.x);
  for (int i : {0, 1})
    if (!body.ShoulderPosition(i == 1, f.shoulder[i])) f.shoulder[i] = add(in.herHead, add(mul(f.side, i ? 0.14f : -0.14f), v3(0, -0.2f, 0)));
  if (!body.ArmReach(true, f.arm)) f.arm = 0.45f;
  V3 torso = add(lerp(f.shoulder[0], f.shoulder[1], 0.5f), add(mul(f.front, 0.22f), v3(0, -0.10f, 0)));

  StepYours(a, in, torso, dt);
  StepBall(a, self, in, dt);
  if (playing && !joined && (waitingToJoin += dt) > 6) EndGame("join timed out");
  if (!in.herArms) {
    if (where == Where::Hers) {
      Launch(v3(0, 0, 0), false, 0.5f);
      planned = true;
    }
    if (her != Her::Idle) Set(Her::Idle);
    for (auto& x : arms) x.w = std::max(0.0f, x.w - 3 * dt);
  }
  lost = playing && joined && where == Where::None && her == Her::Idle && in.herArms && !a.Moving() ? lost + dt : 0;
  if (lost > 0.6f) {
    fetch = false;
    Set(Her::TakeOut);
  }
  bool active = joined || her != Her::Idle || step.on || (where == Where::Air && !byHer) || arms[0].w > 0 || arms[1].w > 0;
  if (!active) {
    musicWas = in.music;
    return;
  }
  if (joined && playing && !a.Moving() && her != Her::Trick && a.Now().posture == Posture::Standing) {
    V3 to = flat(sub(in.yourHead, self->get_position()));
    float yaw = (std::atan2(to.x, to.z) - std::atan2(f.front.x, f.front.z)) * RAD;
    yaw = yaw > 180 ? yaw - 360 : yaw < -180 ? yaw + 360 : yaw;
    if (std::abs(yaw) > 18) self->set_rotation(qmul(euler(0, std::clamp(yaw, -70 * dt, 70 * dt), 0), bodyRot));
  }
  StepHer(a, body, self, in, f, dt);
  for (bool r : {true, false}) {
    V3 shoulder = f.shoulder[r ? 1 : 0];
    bool world = her == Her::Reach || her == Her::PickUp || her == Her::Rub || (her == Her::Absorb && t < 0.3f);
    if (!world) body.ShoulderPosition(r, shoulder);
    Pose(body, r, shoulder);
  }
}

void Place(Body& body, Input const& in, float dt) {
  Guard("Catch ball", [&] {
    if (party >= 0) StepParty(body.Root() ? body.Root()->get_position().y : 0, dt);
    if (where == Where::None) return;
    heldOff = mul(heldOff, std::exp(-18 * dt));
    if (where == Where::Yours && yours.Holding() >= 0) {
      auto& h = in.hand[yours.Holding()];
      if (h.found) ball.pos = add(h.pos, heldOff);
    } else if (where == Where::Hers) {
      V3 hand;
      if (InHand(body, rightHand, hand)) {
        if (std::exchange(easeIn, false)) {
          heldOff = sub(ball.pos, hand);
          if (float l = len(heldOff); l > 0.2f) ((void)0);
        }
        ball.pos = add(hand, heldOff);
      }
    }
    size = std::clamp(size + (vanish ? -dt : dt) / 0.16f, 0.0f, 1.0f);
    if (vanish && size <= 0) return Gone();
    if (where == Where::Floor) spin = mul(v3(ball.vel.z, 0, -ball.vel.x), RAD / kRadius);
    bool flying = where == Where::Air || (where == Where::Floor && !ball.resting);
    if (float w = len(spin); flying && w > 1) turn = qmul(Q::AngleAxis(w * dt, mul(spin, 1 / w)), turn);
    auto go = MakeBall();
    if (!go->get_activeSelf()) go->SetActive(true);
    auto tr = go->get_transform();
    tr->SetPositionAndRotation(ball.pos, turn);
    float s = std::max(0.01f, smoothstep(size)) * ballScale;
    tr->set_localScale(v3(s, s, s));
  });
}

bool Owns(int h) { return (h == 0 || h == 1) && (yours.Owns(h) || Photos::Near(h) || WaterBottle::Near(h) || Snack::Near(h) || Confetti::HoldsYours(h)); }
bool Playing() { return playing; }
bool AsksYou() { return playing && joined && herIdea && !youIn; }
bool Coming() { return where == Where::Air && byHer; }
bool OnlyNear(int h) { return Owns(h) && yours.Holding() != h && !(Photos::Near(h) || WaterBottle::Near(h) || Snack::Near(h) || Confetti::HoldsYours(h)); }
void HeldOut(int h, bool out) {
  if (out && (h == 0 || h == 1) && AsksYou()) outFor[h] = 0.5f;
}
void GiveWay(char const* to) {
  if (!playing) return;
  if (where == Where::Hers) {
    Launch(v3(0, 0, 0), false, 0.5f);
    planned = true;
  }
  EndGame(to);
  gaveWay = true;
}
bool GaveWay() { return std::exchange(gaveWay, false); }
bool YouPlay() { return playing && (!herIdea || youIn); }
bool ArmBusy() { return her != Her::Idle || arms[0].w > 0.01f || arms[1].w > 0.01f || where == Where::Hers; }
bool StepsBody() { return step.on; }
bool CallsHer() {
  if (!wantsHer) return false;
  wantsHer = false;
  return invited = true;
}
bool TakeInvite() { return std::exchange(invited, false); }

void Joins(bool idea) {
  joined = playing = true;
  gaveWay = false, youIn = !idea || where == Where::Yours;
  over = fetch = youLooked = hundred = wantsHer = false;
  herIdea = idea;
  away = 0;
  if (!idea) return;
  playedAlong = false;
  feints = yourMisses = 0, joyGiven = 0;
  rally.Broken();
  if (where == Where::Yours || (where == Where::Hers && !vanish)) return;
  Gone();
  rightHand = Rng::Chance(0.8f);
  Set(Her::TakeOut);
}
void Leaves() {
  EndGame("companion left the game");
  joined = fetch = false;
  if (where == Where::Hers) vanish = true;
  if (her != Her::Idle && her != Her::Rub && her != Her::PutAway && her != Her::Sulk) Set(Her::Idle);
}
bool Over() { return over && her != Her::PutAway && her != Her::Trick && her != Her::Rub && her != Her::Sulk; }
bool Fetch(V3& at) {
  if (!fetch || where != Where::Floor || her == Her::PickUp) return false;
  at = ball.pos;
  return true;
}
void PickUp() {
  if (where != Where::Floor) return;
  rightHand = true;
  Set(Her::PickUp);
}
int Refusals() { return refusals; }
bool Cross() { return crossFor > 0; }
void Forgive() {
  if (sore > 0.5f || crossFor > 0) ((void)0);
  sore = crossFor = 0;
}

void Clear() {
  if (playing) ((void)0);
  rally.Broken();
  Gone();
  yours.Reset();
  Set(Her::Idle);
  playing = joined = wantsHer = fetch = herIdea = planned = dancing = hundred = easeIn = false;
  over = true;
  for (auto& x : arms) x = Arm{};
  step = Step{};
  swing = Swing{};
  party = -1;
  for (auto& x : flakes)
    if (x.go) x.go->SetActive(false);
}
int Best() { return rally.Best(); }
void SetBest(int b) { rally.SetBest(b); }

}
