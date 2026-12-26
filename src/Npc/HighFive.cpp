#include "Npc/HighFive.hpp"

#include <algorithm>
#include <cmath>

#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/Song.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/Rivalry.hpp"
#include "Npc/SlapDetector.hpp"
#include "Npc/SlapSound.hpp"
#include "Npc/TenCounter.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::HighFive {
using namespace M;
namespace {
int askHand = -1;
struct Asked {
  V3 at{0, 0, 0};
  float down = 9;
  float stamp = -99;
  float Down() const { return UnityEngine::Time::get_realtimeSinceStartup() - stamp < 0.3f ? down : 9.0f; }
};
Asked askAt[2];
int askMain = 0;
bool rolled = false, want = false, offered = false, mapMissed = false, together = false;
constexpr float kMinWait = 5.0f, kWalkSpeed = 0.85f;

bool ItPlayed() {
  for (int c = 0; c < 2; c++) {
    auto p = Song::CompanionStats(c);
    if (p.good + p.bad + p.missed > 0) return true;
  }
  return false;
}

void Roll(Actor const& a, Song::Now const& song) {
  rolled = true;
  together = ItPlayed();
  bool fullCombo = song.misses == 0 && song.cuts > 0;
  bool herClean = true;
  for (int c = 0; c < 2; c++) {
    auto p = Song::CompanionStats(c);
    herClean = herClean && p.bad + p.missed == 0;
  }
  bool popper = fullCombo && !(together && herClean);
  if (popper || Confetti::Waiting(10) == Confetti::Moment::Milestone) {
    want = false;
    return;
  }
  auto& m = a.Feel();
  float p = together ? 0.6f + 0.25f * m.affection + (fullCombo ? 0.1f : 0.0f)
                     : 0.06f + 0.14f * m.affection + (fullCombo ? 0.25f : 0.0f);
  p = (p + 0.15f * (m.valence - 0.5f)) * CurrentPersonality().Weight("high-five");
  want = Rng::Chance(std::clamp(p, 0.0f, 0.95f)) || Confetti::JointNow();
}

enum class Phase { Down, Up, Hit, Easing, Self };
Phase phase = Phase::Down;
bool right = true, hasHit = false, moving = false, ten = false;
float t = 0, ease = 0.5f, strength = 0, logTimer = 0;
bool nearPalm[2] = {false, false};
SlapDetector hands[2][2];
struct Palm {
  bool up = false;
  float w = 0;
  float sinceHit = 0, strength = 0;
  float meetW = 0;
  V3 meetAt{0, 0, 0};
};
Palm palms[2];
TenCounter counter;
struct Pose {
  V3 offset{0, 0, 0}, normal{0, 0, 1}, fingers{0, 1, 0};
  float weight = 0;
  V3 elbow{0, 0, 0};
};
Pose pose[2], from[2];

void Apply(Body& body, bool r, V3 shoulder, Pose p) {
  pose[r ? 1 : 0] = p;
  if (len(p.elbow) > 0.01f) body.ApplyReachBent(r, add(shoulder, p.offset), p.elbow, p.weight);
  else body.ApplyReach(r, add(shoulder, p.offset), p.weight);
  body.FacePalm(r, p.normal, p.fingers, p.weight);
  body.OpenHand(r, p.weight);
}

void Set(Phase p) {
  from[0] = pose[0], from[1] = pose[1];
  phase = p;
  t = 0;
}
}

void SongStarted() { rolled = want = offered = mapMissed = together = false; }

void SongEnded(Actor const& a, bool cleared) {
  auto song = Song::Current();
  if (!cleared || song.multiplayer || song.replay) {
    rolled = true;
    want = false;
    return;
  }
  if (!rolled) Roll(a, song);
}

float SongTimeLeft() {
  auto s = Song::Current();
  return s.active ? std::max(0.0f, s.length - s.time) / std::max(0.5f, s.songSpeed) : 0.0f;
}

bool WantedInMap(Actor const& a) {
  if (offered || mapMissed || (rolled && !want)) return false;
  auto& w = a.Now();
  auto s = Song::Current();
  if (w.context != GameContext::Song || w.stayPut || w.posture != Posture::Standing) return false;
  if (!s.active || s.paused || s.multiplayer || s.replay || s.rotating || s.customGeometry || s.campaign) return false;
  if (!getPluginConfig().InSong.GetValue() || s.time < 20) return false;
  if (Song::TimeToNextObject(s.time) < 1e5f) return false;
  if (Rivalry::WillCompare()) return false;
  float walk = std::max(0.0f, len(flat(sub(a.Position(), a.PlayerHead()))) - 0.6f);
  if (SongTimeLeft() < 1.4f * walk / kWalkSpeed + kMinWait + 2.5f) return false;
  if (!rolled) {
    if (s.cuts == 0 && !ItPlayed()) return false;
    Roll(a, s);
  }
  return want;
}

bool WantedInMenu(Actor const& a) {
  auto& w = a.Now();
  return want && !offered && w.context == GameContext::Menu && w.lastResult == World::Result::Cleared &&
         w.sinceSongEnded < 25 && !MenuLaser::PointersTaken();
}

bool TakesCelebration() { return want || Rivalry::ThisSong(); }
bool PlayedTogether() { return together; }
void Offered() { offered = true; }
void MapMissed() { mapMissed = true; }
void Ask(int playerHand) { askHand = playerHand; }
bool TakeAsk(int& playerHand) {
  playerHand = askHand;
  askHand = -1;
  return playerHand >= 0;
}
void Asking(int playerHand, bool asked, V3 hand, float downFor) {
  askAt[playerHand] = {hand, downFor, UnityEngine::Time::get_realtimeSinceStartup()};
  if (asked) askMain = playerHand;
}
float AskDownFor() { return askAt[askMain].Down(); }

void Raise(bool rightArm, bool whilePlaying, bool both) {
  right = rightArm;
  moving = whilePlaying;
  hasHit = ten = false;
  counter.Reset();
  for (int a = 0; a < 2; a++) {
    palms[a] = Palm{};
    palms[a].up = both || a == (right ? 1 : 0);
    palms[a].w = pose[a].weight;
    hands[0][a].Reset(), hands[1][a].Reset();
  }
  Set(Phase::Up);
}
void AddOther() {
  Palm& m = palms[right ? 0 : 1];
  if (phase != Phase::Up || m.up) return;
  m = Palm{};
  m.up = true;
}
bool BothUp() { return phase == Phase::Up && palms[0].up && palms[1].up; }
bool Deciding() { return phase == Phase::Up && (counter.Slapped(0) || counter.Slapped(1)); }
bool TakeHit(float& s, bool* isTen) {
  if (!hasHit) return false;
  hasHit = false;
  s = strength;
  if (isTen) *isTen = ten;
  return true;
}
void Lower(float seconds) {
  if (phase == Phase::Down) return;
  if (Deciding()) ten = false, strength = counter.Strength(), hasHit = true;
  ease = std::max(0.05f, seconds);
  Set(Phase::Easing);
}
void SelfFive() {
  if (phase == Phase::Up) Set(Phase::Self);
}
void Cancel() {
  if (phase != Phase::Down && !(phase == Phase::Easing && ease <= 0.25f)) Lower(0.25f);
}
void Drop() {
  pose[0] = pose[1] = Pose{};
  Set(Phase::Down);
  palms[0] = palms[1] = Palm{};
  counter.Reset();
  hasHit = false;
  nearPalm[0] = nearPalm[1] = false;
}
bool Up() { return phase == Phase::Up; }
bool ArmBusy() { return phase != Phase::Down; }
bool NearPalm(int hand) { return ArmBusy() && (hand == 0 || hand == 1) && nearPalm[hand]; }

void LateUpdate(Body& body, V3 playerHead, std::vector<std::pair<V3, int>> const& grips, bool paused, float dt) {
  if (phase == Phase::Down) return;
  nearPalm[0] = nearPalm[1] = false;
  if ((paused || HandOver::Catching()) && phase != Phase::Easing) {
    Cancel();
  }
  t += dt;
  V3 shoulder, other;
  if (!body.ShoulderPosition(right, shoulder) || !body.ShoulderPosition(!right, other)) return Drop();
  V3 to = flat(sub(playerHead, shoulder));
  to = len(to) > 0.05f ? norm(to) : v3(0, 0, 1);
  V3 up = v3(0, 1, 0);

  if (phase == Phase::Self) {
    constexpr float kMeet = 0.45f, kPart = 0.75f, kEnd = 1.2f;
    if (t >= kEnd) {
      Drop();
      return;
    }
    V3 side = norm(flat(sub(right ? shoulder : other, right ? other : shoulder)));
    V3 chest = add(lerp(shoulder, other, 0.5f), add(mul(norm(v3(-side.z, 0, side.x)), 0.27f), mul(up, -0.06f)));
    float gap = t < kMeet ? 0.03f + 0.15f * (1 - smoothstep(t / kMeet)) : 0.03f + 0.10f * smoothstep((t - kMeet) / 0.2f);
    float both = t < kPart ? smoothstep(t / 0.3f) : 1 - smoothstep((t - kPart) / (kEnd - kPart));
    float blend = smoothstep(t / 0.35f);
    if (t >= kMeet && t - dt < kMeet) SlapSound::Play(chest, 0.2f, right ? 1 : 0);
    for (bool r : {true, false}) {
      float s = r ? 1.0f : -1.0f;
      V3 at = r == right ? shoulder : other;
      Pose p{sub(add(chest, mul(side, s * gap)), at), mul(side, -s), add(up, mul(to, 0.5f)), both};
      if (r == right || from[r ? 1 : 0].weight > 0) {
        Pose const& f = from[r ? 1 : 0];
        p.offset = lerp(f.offset, p.offset, blend);
        p.normal = norm(lerp(f.normal, p.normal, blend));
        p.fingers = norm(lerp(f.fingers, p.fingers, blend));
        if (t < kPart) p.weight = std::max(both, f.weight);
      }
      Apply(body, r, at, p);
    }
    return;
  }

  if (phase == Phase::Easing) {
    float k = 1 - smoothstep(t / ease);
    if (t >= ease) return Drop();
    for (bool r : {true, false}) {
      Pose p = from[r ? 1 : 0];
      p.weight *= k;
      if (p.weight > 0) Apply(body, r, r == right ? shoulder : other, p);
    }
    return;
  }
  V3 pos[2];
  bool found[2] = {false, false}, faked[2] = {false, false};
  for (auto& [p, node] : grips) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    pos[i] = p;
    found[i] = true;
  }
  logTimer -= dt;
  V3 side = norm(flat(sub(right ? shoulder : other, right ? other : shoulder)));

  for (int arm = 0; arm < 2; arm++) {
    Palm& m = palms[arm];
    if (!m.up) continue;
    bool r = arm == 1;
    V3 at = r == right ? shoulder : other;
    V3 way = flat(sub(playerHead, at));
    way = len(way) > 0.05f ? norm(way) : to;
    m.w = std::min(1.0f, m.w + dt / (moving ? 0.18f : 0.45f));
    if (counter.Slapped(arm)) m.sinceHit += dt;
    float y = std::clamp(playerHead.y - 0.12f - 0.07f, at.y - 0.10f, at.y + 0.24f);
    float apart = len(flat(sub(playerHead, at)));
    float across = dot(way, r ? mul(side, -1) : side);
    V3 ahead = norm(lerp(way, add(mul(way, 0.6f), mul(v3(-side.z, 0, side.x), 0.8f)), smoothstep((across - 0.3f) / 0.5f)));
    V3 target = add(v3(at.x, y, at.z), mul(ahead, std::clamp(apart - 0.42f, 0.16f, 0.26f) + std::clamp(apart - 0.9f, 0.0f, 0.14f)));
    float apartBoth = palms[0].up && palms[1].up ? 0.06f * smoothstep(std::min(palms[0].w, palms[1].w)) : 0.0f;
    target = add(target, mul(side, r ? apartBoth : -apartBoth));
    V3 front = v3(-side.z, 0, side.x), inner = r ? mul(side, -1) : side, normal = way, elbow{0, 0, 0}, along{0, 1, 0};
    float lean = 0.5f;
    float facing = dot(way, front), behind = smoothstep((0.2f - facing) / 0.5f);
    float k = std::max(smoothstep((across - 0.3f) / 0.5f), across > -0.1f ? behind : 0.0f);
    if (facing < 0.3f) {
      V3 out = norm(add(way, mul(front, 0.3f - facing)));
      target = add(target, mul(sub(out, way), len(flat(sub(target, at)))));
      normal = norm(add(way, mul(front, 0.15f - std::min(facing, 0.15f))));
    }
    if (k > 0) {
      V3 mid = lerp(shoulder, other, 0.5f);
      float length;
      length = body.ArmReach(r, length) ? length - 0.055f : 0.41f;
      V3 p = v3(mid.x, std::clamp(playerHead.y - 0.26f, at.y - 0.03f, at.y + 0.13f), mid.z);
      p = add(p, add(mul(front, length * (0.62f - 0.12f * behind)), mul(inner, length * (0.12f + 0.33f * behind))));
      V3 reaches = norm(add(way, mul(front, std::max(0.0f, -0.15f - facing))));
      float stretch = std::clamp((len(flat(sub(playerHead, p))) - 0.7f) * 0.6f, 0.0f, 0.16f);
      p = add(p, mul(reaches, stretch));
      lean = 0.5f + 1.5f * stretch;
      if (float l = len(sub(p, at)), most = length * 0.93f; l > most) p = add(at, mul(sub(p, at), most / l));
      target = lerp(target, p, k);
      normal = norm(lerp(normal, norm(add(way, mul(front, std::max(0.5f, 0.25f - facing)))), k));
      V3 usual = add(mul(side, r ? 0.4f : -0.4f), add(v3(0, -1, 0), mul(front, -0.6f)));
      elbow = lerp(usual, add(mul(inner, -0.2f), add(v3(0, -1, 0), mul(front, 0.3f))), k);
      V3 reach = sub(target, at);
      float d = std::clamp(len(reach), 0.05f, length * 0.998f), half = length * 0.5f;
      V3 dir = norm(reach), pole = norm(sub(elbow, mul(dir, dot(elbow, dir))));
      V3 bent = add(mul(dir, d * 0.5f), mul(pole, std::sqrt(std::max(0.0f, half * half - d * d * 0.25f))));
      along = norm(sub(reach, bent));
    }
    V3 fingers = add(up, mul(normal, -0.1f));
    if (k > 0) {
      fingers = lerp(fingers, along, lean * k);
      fingers = norm(sub(fingers, mul(normal, dot(fingers, normal))));
    }
    if (counter.Slapped(arm)) target = add(target, mul(way, -(0.05f + 0.11f * m.strength) * std::exp(-m.sinceHit / 0.15f)));
    else if (phase == Phase::Up) target = add(target, mul(up, 0.008f * std::sin(t * 2.2f + arm)));
    Asked const& yours = askAt[r ? 0 : 1];
    bool meeting = phase == Phase::Up && !counter.Slapped(arm) && t > 0.8f && yours.Down() <= 0;
    m.meetW = std::clamp(m.meetW + (meeting ? dt : -dt) / 0.35f, 0.0f, 1.0f);
    if (meeting) {
      V3 goal = sub(add(yours.at, mul(way, -0.04f)), mul(up, 0.07f)), reach = sub(goal, at);
      float length;
      if (!body.ArmReach(r, length)) length = 0.45f;
      if (float l = len(reach); l > length - 0.08f) reach = mul(reach, (length - 0.08f) / l);
      m.meetAt = m.meetW <= dt / 0.35f + 1e-4f ? reach : lerp(m.meetAt, reach, damp(12, dt));
    }
    float meet = smoothstep(m.meetW);
    if (meet > 0) target = lerp(target, add(at, m.meetAt), meet);
    Apply(body, r, at, {sub(target, at), normal, fingers, smoothstep(m.w), elbow});

    V3 palm;
    if (!body.PalmPosition(r, palm)) continue;
    for (int i = 0; i < 2; i++) {
      auto& hand = hands[i][arm];
      if (!found[i]) {
        hand.Reset();
        continue;
      }
      auto hit = hand.Update({palm.x, palm.y, palm.z}, {pos[i].x, pos[i].y, pos[i].z}, dt,
                             moving ? 0.27f : SlapDetector::kReach, moving ? 0.35f : SlapDetector::kMinSpeed);
      nearPalm[i] |= hit.dist < 0.6f;
      if (phase != Phase::Up || counter.Slapped(arm) || counter.Used(i)) continue;
      char const* name = i == 0 ? "left" : "right";
      bool met = meet > 0.6f && hit.dist < 0.17f && yours.Down() <= 0 && i == (r ? 0 : 1);
      if (met || (hit.hit && m.w > (moving ? 0.4f : 0.8f))) {
        m.strength = met ? 0.25f : clamp01((hit.speed - 0.6f) / 2.4f);
        m.sinceHit = 0;
        counter.Slap(arm, i, m.strength);
        if (met) ((void)0);
        else ((void)0);
        if (!faked[i]) HandHaptics::Clap(i, m.strength);
        SlapSound::Play(palm, m.strength, arm);
        break;
      }
      if (hit.dist < 0.35f && logTimer <= 0) {
        logTimer = 1;
      }
    }
  }
  if (phase == Phase::Hit && t > 0.5f) return Lower(0.6f);
  if (phase != Phase::Up) return;
  auto kind = counter.Decide(BothUp(), dt);
  if (kind == TenCounter::Kind::None) return;
  ten = kind == TenCounter::Kind::Ten;
  strength = counter.Strength();
  if (ten) ((void)0);
  hasHit = true;
  Set(Phase::Hit);
}
}
