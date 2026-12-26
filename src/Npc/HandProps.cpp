#include "Npc/HandProps.hpp"
#include "Npc/FullBow.hpp"

#include <algorithm>
#include <cmath>

#include "Npc/Content.hpp"
#include "Npc/Duel.hpp"
#include "Npc/DuelPlay.hpp"
#include "Npc/HideSeek.hpp"
#include "Npc/ReunionPose.hpp"
#include "Npc/Photos.hpp"
#include "Npc/Video.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::HandProps {
using namespace M;

namespace {
constexpr char const* kPomNames[] = {"pompink", "pomteal", "pomgold"};
constexpr int kColours = 3;
constexpr float kGrow = 0.14f;
constexpr float kStiffness = 600, kDamping = 17;
constexpr float kMaxLag = 0.045f;
constexpr float kFloorRest = 0.085f;
constexpr float kLieFor = 2.2f;

constexpr float kMicTop = 0.082f;

SafePtrUnity<UnityEngine::GameObject> phone, mic, poms[kColours][2];

Kind kind = Kind::None;
bool out = false;
float size = 0;
bool busy = false;
int colour[2] = {0, 0};
V3 phoneAt{0, 0, 0};

struct Pom {
  bool placed = false, falling = false, landed = false;
  V3 pos{0, 0, 0}, vel{0, 0, 0}, hand{0, 0, 0}, spin{0, 0, 0};
  Q turn;
  float fallen = 0;
};
Pom pom[2];

Hold hold = Hold::Clip;
V3 holdAt{0, 0, 0}, poseAt{0, 0, 0};
float holdFresh = 0, poseFresh = 0, aimW = 0, showW = 0, poseW = 0, lentW = 0;
int pose = 0, posing = 0;
V3 lentAt{0, 0, 0};
Q lentTurn{0, 0, 0, 1};
float micFresh = 0, micW = 0;
V3 mouthAt{0, 0, 0};
Q mouthHead{0, 0, 0, 1};

UnityEngine::GameObject* Make(char const* name) {
  auto prefab = Content::Prop(name);
  if (!prefab) return nullptr;
  auto go = UnityEngine::Object::Instantiate(prefab);
  go->set_name("PalSaberProp");
  UnityEngine::Object::DontDestroyOnLoad(go);
  go->SetActive(false);
  return go;
}

void Place(SafePtrUnity<UnityEngine::GameObject>& go, bool on, V3 at = v3(0, 0, 0), Q turn = euler(0, 0, 0), float scale = 1) {
  if (!go) return;
  on = on && scale > 0.02f;
  if (go->get_activeSelf() != on) go->SetActive(on);
  if (!on) return;
  auto t = go->get_transform();
  t->SetPositionAndRotation(at, turn);
  t->set_localScale(v3(scale, scale, scale));
}

void StepHeld(Pom& p, V3 want, Q turn, float dt) {
  if (!p.placed || len(sub(want, p.hand)) > 0.5f) {
    p = Pom{};
    p.placed = true;
    p.pos = p.hand = want;
    p.turn = turn;
    return;
  }
  if (dt <= 0) return;
  V3 handVel = mul(sub(want, p.hand), 1 / dt);
  int steps = std::max(1, (int)std::ceil(dt * 150));
  float h = dt / steps;
  for (int i = 1; i <= steps; i++) {
    V3 target = lerp(p.hand, want, i / (float)steps);
    p.vel = add(p.vel, mul(add(mul(sub(target, p.pos), kStiffness), mul(sub(handVel, p.vel), kDamping)), h));
    p.pos = add(p.pos, mul(p.vel, h));
  }
  V3 off = sub(p.pos, want);
  if (float l = len(off); l > kMaxLag) p.pos = add(want, mul(off, kMaxLag / l));
  p.hand = want;
  p.turn = slerp(p.turn, turn, damp(20, dt));
}

void StepFalling(Pom& p, float floorY, float dt) {
  p.fallen += dt;
  if (p.landed || dt <= 0) return;
  p.vel = add(mul(p.vel, std::exp(-1.2f * dt)), v3(0, -7.0f * dt, 0));
  p.pos = add(p.pos, mul(p.vel, dt));
  if (float w = len(p.spin); w > 0.01f) p.turn = qmul(Q::AngleAxis(w * dt, mul(p.spin, 1 / w)), p.turn);
  if (p.pos.y > floorY + kFloorRest) return;
  p.pos.y = floorY + kFloorRest;
  if (p.vel.y < -1.0f) p.vel = v3(p.vel.x * 0.5f, -p.vel.y * 0.25f, p.vel.z * 0.5f), p.spin = mul(p.spin, 0.4f);
  else p.landed = true;
}
}

void ToPoint(Body& body, bool right, V3 wrist, V3 normal, V3 fingers, float w, float relaxed) {
  if (w <= 0.001f) return;
  normal = norm(normal);
  fingers = norm(sub(fingers, mul(normal, dot(fingers, normal))));
  body.ApplyReach(right, wrist, w);
  body.FacePalm(right, normal, fingers, w);
  body.OpenHand(right, w, relaxed);
}

V3 Behind(V3 at, V3 normal, V3 fingers, float palm) { return sub(sub(at, mul(fingers, palm * 1.10f)), mul(normal, 0.027f)); }

struct Arm {
  V3 wrist, normal, fingers;
};
struct Both {
  Arm right, left;
  float relaxed;
};
constexpr Both kPose[kPoses] = {
    {{{-0.03f, -0.02f, 0.17f}, {-0.9f, 0.1f, -0.3f}, {0.1f, 1, 0}}, {{-0.03f, -0.02f, 0.17f}, {-0.9f, 0.1f, -0.3f}, {0.1f, 1, 0}}, 0.6f},
    {{{0.14f, 0.07f, 0.19f}, {0, 0.1f, 1}, {0.15f, 1, 0}}, {{0.11f, -0.26f, 0.01f}, {-1, -0.1f, 0}, {0, -0.3f, 1}}, 0.2f},
    {{{0.14f, 0.33f, 0.08f}, {-0.2f, 0, 1}, {0.2f, 1, 0}}, {{0.14f, 0.33f, 0.08f}, {-0.2f, 0, 1}, {0.2f, 1, 0}}, 0.1f},
    {{{-0.06f, -0.36f, 0.17f}, {-0.2f, 0.1f, -1}, {-0.5f, -1, 0}}, {{-0.06f, -0.36f, 0.17f}, {-0.2f, 0.1f, -1}, {-0.5f, -1, 0}}, 0.8f},
    {{{0.11f, -0.26f, 0.01f}, {-1, -0.1f, 0}, {0, -0.3f, 1}}, {{0.11f, -0.26f, 0.01f}, {-1, -0.1f, 0}, {0, -0.3f, 1}}, 0.6f},
    {{{-0.04f, -0.06f, 0.17f}, {-0.3f, 0.2f, -1}, {-0.5f, 0.8f, 0}}, {{-0.04f, -0.30f, 0.16f}, {-0.2f, 1, -0.2f}, {-1, 0, 0.2f}}, 0.8f},
};

void StepMic(Body& body, bool mine, float dt) {
  micFresh -= dt;
  micW = std::clamp(micW + (mine && micFresh > 0 ? dt : -dt) / 0.35f, 0.0f, 1.0f);
  V3 wrist;
  Q f;
  float palm;
  if (micW <= 0 || !body.HandFrame(true, wrist, f, palm)) return;
  auto dir = [&](float x, float y, float z) { return norm(rot(mouthHead, v3(x, y, z))); };
  V3 up = dir(-0.10f, 0.74f, -0.62f), fingers = dir(-0.60f, 0.40f, 0.70f);
  fingers = norm(sub(fingers, mul(up, dot(fingers, up))));
  V3 grip = sub(add(mouthAt, rot(mouthHead, v3(-0.012f, -0.082f, 0.040f))), mul(up, kMicTop));
  V3 normal = v3(up.z * fingers.y - up.y * fingers.z, up.x * fingers.z - up.z * fingers.x, up.y * fingers.x - up.x * fingers.y);
  V3 want = sub(sub(grip, mul(fingers, palm * 0.90f)), mul(normal, 0.027f));
  float w = smoothstep(micW);
  body.ApplyReach(true, want, w);
  body.FacePalm(true, normal, fingers, w);
}

void StepArms(Body& body, bool mine, float dt) {
  holdFresh -= dt, poseFresh -= dt;
  bool lent = Photos::Holder() >= 0;
  auto ease = [&](float& w, bool on, float in) { w = std::clamp(w + (on ? dt : -dt) / in, 0.0f, 1.0f); };
  ease(aimW, mine && !lent && holdFresh > 0 && hold == Hold::Aim, 0.4f);
  ease(showW, mine && !lent && holdFresh > 0 && hold == Hold::Show, 0.45f);
  bool poses = lent && poseFresh > 0;
  if (poseW <= 0) posing = pose;
  ease(poseW, poses && posing == pose, 0.35f);
  auto root = body.Root();
  if (!root || (aimW <= 0 && showW <= 0 && poseW <= 0 && !poses)) return;
  Q turn = root->get_rotation();
  V3 up = v3(0, 1, 0), front = norm(flat(rot(turn, v3(0, 0, 1)))), side = v3(front.z, 0, -front.x);
  V3 wrist, shoulder[2];
  Q f;
  float palm = 0.076f;
  body.HandFrame(true, wrist, f, palm);
  if (!body.ShoulderPosition(false, shoulder[0]) || !body.ShoulderPosition(true, shoulder[1])) return;
  if (aimW > 0 && body.HeadPivot()) {
    V3 eyes = add(body.HeadPivot()->get_position(), v3(0, 0.05f, 0));
    V3 to = norm(sub(holdAt, eyes));
    if (float ahead = dot(flat(to), front); ahead < 0.5f) to = norm(add(to, mul(front, 0.9f - ahead)));
    V3 at = add(add(eyes, mul(to, 0.30f)), v3(0, -0.10f, 0)), normal = mul(to, -1);
    V3 across = add(mul(side, 1), mul(up, 0.25f));
    V3 r = norm(add(mul(side, -1), mul(up, 0.25f))), l = norm(across);
    float w = smoothstep(aimW);
    ToPoint(body, true, Behind(at, normal, r, palm), normal, r, w, 0.5f);
    ToPoint(body, false, Behind(add(at, add(mul(up, -0.045f), mul(normal, -0.022f))), normal, l, palm), normal, l, w, 0.6f);
  }
  if (showW > 0) {
    V3 at = add(shoulder[1], add(add(mul(front, 0.27f), mul(side, 0.01f)), v3(0, 0.07f, 0)));
    V3 normal = norm(sub(holdAt, at)), fingers = norm(sub(up, mul(normal, dot(up, normal))));
    ToPoint(body, true, Behind(at, normal, fingers, palm), normal, fingers, smoothstep(showW), 0.35f);
  }
  if (poses || poseW > 0) {
    V3 to = flat(sub(poseAt, root->get_position()));
    float yaw = (std::atan2(to.x, to.z) - std::atan2(front.x, front.z)) * RAD;
    yaw = yaw > 180 ? yaw - 360 : yaw < -180 ? yaw + 360 : yaw;
    if (poses && std::abs(yaw) > 12) root->set_rotation(qmul(euler(0, std::clamp(yaw, -80 * dt, 80 * dt), 0), turn));
    auto& p = kPose[posing];
    for (int h : {0, 1}) {
      auto& a = h ? p.right : p.left;
      auto dir = [&](V3 v) { return add(add(mul(side, h ? v.x : -v.x), mul(up, v.y)), mul(front, v.z)); };
      ToPoint(body, h == 1, add(shoulder[h], dir(a.wrist)), dir(a.normal), dir(a.fingers), smoothstep(poseW), p.relaxed);
    }
  }
}

void Preload() {
  Guard("HandProps::Preload", [&] {
    if (!phone) phone = Make("phone");
    Photos::Preload(phone ? phone->get_transform().ptr() : nullptr);
    for (int c = 0; c < kColours; c++)
      for (auto& p : poms[c])
        if (!p) p = Make(kPomNames[c]);
    if (!mic) mic = Make("mic");
  });
}

bool Available(Kind k) {
  if (k == Kind::Phone) return (bool)phone;
  if (k == Kind::Mic) return (bool)mic;
  if (k == Kind::PomPoms) return std::all_of(std::begin(poms), std::end(poms), [](auto& c) { return c[0] && c[1]; });
  return false;
}

void Reserve(Kind k) {
  if (kind != Kind::None && kind != k) Drop();
  kind = k;
  out = false;
}

void Show(Kind k) {
  if (!Available(k)) return;
  Clear();
  kind = k;
  out = true;
  colour[0] = Rng::RangeInt(0, kColours - 1);
  colour[1] = Rng::Chance(0.6f) ? colour[0] : Rng::RangeInt(0, kColours - 1);
}

void PutAway() {
  out = false;
  kind = Kind::None;
}

void Drop() {
  if (out && kind == Kind::PomPoms)
    for (auto& p : pom) {
      if (!p.placed) continue;
      p.falling = true;
      p.landed = false;
      p.fallen = 0;
      if (float v = len(p.vel); v > 2) p.vel = mul(p.vel, 2 / v);
      p.spin = v3(Rng::Range(-200.0f, 200.0f), Rng::Range(-100.0f, 100.0f), Rng::Range(-200.0f, 200.0f));
    }
  PutAway();
}

void Clear() {
  PutAway();
  Photos::TakeBack();
  Photos::Close();
  size = 0;
  aimW = showW = poseW = lentW = micW = 0;
  for (auto& p : pom) p = Pom{};
  Place(phone, false);
  Place(mic, false);
  for (auto& c : poms)
    for (auto& p : c) Place(p, false);
}

Kind Active() { return kind; }
bool Showing(Kind k) { return out && kind == k; }
bool HandsBusy() { return busy; }
bool PhonePosition(V3& at) {
  at = phoneAt;
  return Showing(Kind::Phone);
}

void HoldPhone(Hold h, V3 target) { hold = h, holdAt = target, holdFresh = 0.2f; }
void HoldMic() { micFresh = 0.2f; }
void Mouth(V3 at, Q head) { mouthAt = at, mouthHead = head; }
void Pose(int p, V3 target) { pose = std::clamp(p, 0, kPoses - 1), poseAt = target, poseFresh = 0.2f; }

namespace {
void StepPhone(Body& body, float s, float floorY, float dt) {
  V3 wrist;
  Q f;
  float palm;
  bool hand = body.HandFrame(true, wrist, f, palm);
  float flip = smoothstep(showW);
  Q turn = phone ? phone->get_transform()->get_rotation() : f;
  if (hand) {
    phoneAt = add(wrist, rot(f, v3(-0.027f, 0.010f * (1 - flip), palm * 1.10f)));
    turn = qmul(f, qmul(Q::AngleAxis(90 * flip, v3(1, 0, 0)), Q::LookRotation(v3(-1, 0, 0), v3(0, 1, 0))));
  }
  V3 yoursAt;
  Q yoursTurn;
  bool lent = Photos::HeldPose(yoursAt, yoursTurn);
  if (lent) lentAt = yoursAt, lentTurn = yoursTurn;
  lentW = std::clamp(lentW + (lent ? dt / 0.12f : -dt / 0.4f), 0.0f, 1.0f);
  if (lentW > 0) {
    float w = smoothstep(lentW);
    phoneAt = lerp(phoneAt, lentAt, w), turn = slerp(turn, lentTurn, w);
  }
  bool on = phone && hand && (Showing(Kind::Phone) || (!out && phone->get_activeSelf()));
  Place(phone, on, phoneAt, turn, s);
  if (auto head = body.HeadPivot()) Photos::HerHead(head->get_position());
  Photos::LateUpdate(phone ? phone->get_transform().ptr() : nullptr, on && Showing(Kind::Phone), floorY, dt);
  Video::LateUpdate(body, phone ? phone->get_transform().ptr() : nullptr, on && Showing(Kind::Phone), floorY, dt);
}
}

void LateUpdate(Body& body, float floorY, bool handsBusy, float dt) {
  busy = handsBusy;
  {
    M::V3 head, fwd;
    Photos::YourHead(head, fwd);
    HideSeek::LateUpdate(body, head, fwd, dt);
    ReunionPose::LateUpdate(body, head, dt);
  }
  FullBow::LateUpdate(body, handsBusy, dt);
  Duel::Tick(dt);
  DuelPlay::LateUpdate(body, dt);
  StepArms(body, Showing(Kind::Phone) && !handsBusy, dt);
  StepMic(body, Showing(Kind::Mic) && !handsBusy, dt);
  if (kind != Kind::None && handsBusy && Photos::Holder() < 0) {
    Drop();
  }
  bool falling = pom[0].falling || pom[1].falling;
  if (!out && size <= 0 && !falling) return Photos::LateUpdate(nullptr, false, floorY, dt), Video::LateUpdate(body, nullptr, false, floorY, dt);
  size = std::clamp(size + (out ? dt : -dt) / kGrow, 0.0f, 1.0f);
  float s = smoothstep(size);

  V3 wrist;
  Q f;
  float palm;
  StepPhone(body, s, floorY, dt);
  if (bool on = mic && (Showing(Kind::Mic) || (!out && mic->get_activeSelf())); on && body.HandFrame(true, wrist, f, palm))
    Place(mic, true, add(wrist, rot(f, v3(-0.027f, 0, palm * 0.90f))), f, s);
  else Place(mic, false);

  for (int i = 0; i < 2; i++) {
    auto& p = pom[i];
    auto& go = poms[colour[i]][i];
    if (p.falling) {
      StepFalling(p, floorY, dt);
      float left = 1 - smoothstep(clamp01((p.fallen - kLieFor) / 0.5f));
      Place(go, left > 0, p.pos, p.turn, left);
      if (left <= 0) p = Pom{};
      continue;
    }
    bool on = Showing(Kind::PomPoms) || (!out && p.placed && size > 0);
    if (!on || !body.HandFrame(i == 1, wrist, f, palm)) {
      if (p.placed) p = Pom{};
      Place(go, false);
      continue;
    }
    StepHeld(p, add(wrist, rot(f, v3(i ? -0.02f : 0.02f, 0, palm * 0.95f))), f, dt);
    float push = dot(sub(p.pos, p.hand), rot(f, v3(0, 0, 1)));
    Place(go, true, p.pos, p.turn, s * (1 + std::clamp(push * 3, -0.10f, 0.10f)));
  }
}
}
