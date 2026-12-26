#include "Npc/MenuHandles.hpp"
#include "Npc/PlayerInput.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Core/Context.hpp"
#include "Core/Song.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/HandleGrip.hpp"
#include "Npc/HoldOutAt.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/RpsPump.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MaterialPropertyBlock.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "Npc/RpsHand.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::MenuHandles {
using namespace M;
using GlobalNamespace::OVRInput;
template <typename F>
void EachPart(UnityEngine::Transform* c, F&& f, bool asleep = false);
namespace {
constexpr float kTakeNear = 0.25f, kFlyOver = 0.45f;
constexpr float kHoldOutFor = 3.0f, kGrab = 0.22f;
enum class Where { Yours, Taking, Hers, Flying, HeldOut };
enum Style { Flip, Lob, Hold, kStyles };
char const* const kStyleNames[] = {"a flip", "a gentle lob", "held out to the player"};
int lastStyle = -1;

struct Handle {
  Where where = Where::Yours;
  bool herRight = true;
  SafePtrUnity<UnityEngine::GameObject> copy;
  std::vector<SafePtrUnity<UnityEngine::Renderer>> hidden;
  V3 from{0, 0, 0}, at{0, 0, 0};
  Q fromRot{0, 0, 0, 1}, rot{0, 0, 0, 1};
  Q turned{0, 0, 0, 1};
  float turnedBy = 0;
  float t = 0, length = 0.4f;
  int style = Flip;
  bool gripWas = true, takenBack = false, measured = false;
  bool kept = false;
  float keptUntil = 0;
  HoldOut::Held out;
  bool room = true;
  bool fromCache = false;
} handles[2];
struct Part {
  SafePtrUnity<UnityEngine::Mesh> mesh;
  std::vector<SafePtrUnity<UnityEngine::Material>> mats;
  SafePtr<UnityEngine::MaterialPropertyBlock> block;
  int layer = 0;
  V3 lp{0, 0, 0}, ls{1, 1, 1};
  Q lr{0, 0, 0, 1};
};
std::vector<Part> remembered[2];
float nextRemember = 0;
std::string why;
float lease = -1, seen = -1;
int seenFrame = -1;
float clock = 0;
constexpr int kStallFrames = 5;
constexpr float kStallSeconds = 2.0f;
V3 herHand[2] = {};
Q herHandRot[2] = {Q(0, 0, 0, 1), Q(0, 0, 0, 1)};
V3 heldAt[2] = {}, heldDir[2] = {v3(0, 0, 1), v3(0, 0, 1)};
HandleGrip::Model model[2];
V3 aimAt[2] = {}, lastHeadSeen{0, 1.6f, 0};
float aimWant[2] = {0, 0}, aimNow[2] = {0, 0};
V3 shoulderAt[2] = {};
float armReach[2] = {0, 0};
float carrying[2] = {0, 0};
float holding[2] = {0, 0};
constexpr float kAimEase = 3;
bool herHands = false;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float Clock() { return clock; }
int Frame() { return UnityEngine::Time::get_frameCount(); }
void Seen() { seen = Now(), seenFrame = Frame(); }
char const* Name(int h) { return h ? "right" : "left"; }

UnityEngine::Transform* PauseController(int hand) {
  static SafePtrUnity<GlobalNamespace::VRController> shown[2];
  static float next[2] = {0, 0};
  if (shown[hand] && shown[hand]->get_isActiveAndEnabled()) return shown[hand]->get_transform().ptr();
  shown[hand] = nullptr;
  if (Now() < next[hand]) return nullptr;
  next[hand] = Now() + 0.25f;
  for (auto c : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::VRController*>()) {
    if (!c || !c->get_isActiveAndEnabled()) continue;
    if (c->get_node().value__ != (hand ? UnityEngine::XR::XRNode::RightHand : UnityEngine::XR::XRNode::LeftHand).value__) continue;
    int parts = 0;
    EachPart(c->get_transform().ptr(), [&](auto, auto) { parts++; });
    if (!parts) continue;
    shown[hand] = c;
    return c->get_transform().ptr();
  }
  return nullptr;
}

UnityEngine::Transform* Controller(int hand) {
  if (Context::Current() == GameContext::Song)
    if (auto t = PauseController(hand)) return t;
  PlayerHands::Update();
  auto c = PlayerHands::Get(hand);
  return c ? c->get_transform().ptr() : nullptr;
}

bool PartOfPointer(UnityEngine::Transform* t, UnityEngine::Transform* top) {
  for (; t && t != top; t = t->get_parent()) {
    std::string n = t->get_gameObject()->get_name();
    if (n.find("Laser") != std::string::npos || n.find("Cursor") != std::string::npos || n.find("Pointer") != std::string::npos) return true;
  }
  return false;
}

Q TurnOn(Handle& h, Q to, float k, bool first) {
  if (first) h.turned = h.fromRot, h.turnedBy = 0;
  if (k >= 1) return h.turned = to;
  if (k > h.turnedBy) h.turned = slerp(h.turned, to, (k - h.turnedBy) / (1 - h.turnedBy)), h.turnedBy = k;
  return h.turned;
}

void Restore(Handle& h, int hand, bool tap) {
  for (auto& r : h.hidden)
    if (r) r->set_enabled(true);
  h.hidden.clear();
  h.kept = false;
  h.fromCache = false;
  if (h.copy) UnityEngine::Object::Destroy(h.copy.ptr());
  h.copy = nullptr;
  if (h.where != Where::Yours) ((void)0);
  h.where = Where::Yours;
  if (tap) HandHaptics::Tap(hand, true);
}

void InHerHand(int hand, int her, V3& pos, Q& turn) {
  HandleGrip::Place(model[hand], heldAt[her], heldDir[her], rot(herHandRot[her], v3(her == 1 ? -1.0f : 1.0f, 0, 0)), rot(herHandRot[her], v3(0, 0, 1)), pos, turn);
}
Handle* In(int her) {
  for (auto& h : handles)
    if (h.where != Where::Yours && h.where != Where::Flying && h.herRight == (her == 1)) return &h;
  return nullptr;
}
}

template <typename F>
void EachPart(UnityEngine::Transform* c, F&& f, bool asleep) {
  for (auto r : c->GetComponentsInChildren<UnityEngine::MeshRenderer*>(asleep)) {
    if (!r || !r->get_enabled() || PartOfPointer(r->get_transform().ptr(), c)) continue;
    if (asleep) {
      int off = 0;
      for (auto t = r->get_transform(); t && t.ptr() != c; t = t->get_parent()) off += !t->get_gameObject()->get_activeSelf();
      if (off > 1 || !r->get_gameObject()->get_activeSelf()) continue;
    }
    auto mf = r->GetComponent<UnityEngine::MeshFilter*>();
    if (!mf || !mf->get_sharedMesh()) continue;
    f(r, mf);
  }
}
void Remember(int hand, UnityEngine::Transform* c, bool asleep = false) {
  std::vector<Part> parts;
  EachPart(c, [&](UnityEngine::MeshRenderer* r, UnityEngine::MeshFilter* mf) {
    Part p;
    p.mesh = mf->get_sharedMesh();
    for (auto m : r->get_sharedMaterials()) p.mats.emplace_back(m);
    auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
    r->GetPropertyBlock(block);
    p.block = block;
    p.layer = r->get_gameObject()->get_layer();
    auto rt = r->get_transform();
    p.lp = c->InverseTransformPoint(rt->get_position());
    p.lr = qmul(inv(c->get_rotation()), rt->get_rotation());
    V3 a = rt->get_lossyScale(), b = c->get_lossyScale();
    p.ls = v3(a.x / std::max(1e-4f, b.x), a.y / std::max(1e-4f, b.y), a.z / std::max(1e-4f, b.z));
    parts.push_back(std::move(p));
  }, asleep);
  if (!parts.empty()) {
    bool first = remembered[hand].empty();
    std::vector<HandleGrip::Part> boxes;
    for (auto& p : parts) {
      auto b = p.mesh->get_bounds();
      auto& box = boxes.emplace_back(HandleGrip::Part{b.get_center(), b.get_extents(), p.lp, p.lr, p.ls});
      if (first) ((void)0);
    }
    auto m = HandleGrip::Measure(boxes);
    model[hand] = m.model;
    if (auto k = c->GetComponent<GlobalNamespace::VRController*>()) {
      auto anchor = k->__cordl_internal_get__viewAnchorTransform();
      V3 line = anchor ? rot(inv(c->get_rotation()), anchor->get_forward()) : v3(0, 0, 1);
      if (anchor && !m.model.leans && line.z > 0.4f && line.z < 0.9998f) {
        auto& g = model[hand];
        g.along = norm(line), g.leans = true, g.nose = add(g.grip, mul(g.along, g.front - g.grip.z));
      }
      if (first)
        ((void)0);
    }
    if (first && m.odd) WARN("MenuHandles: {} controller model has unexpected dimensions: default grip used", Name(hand));
    if (first)
      ((void)0);
    if (remembered[hand].empty()) ((void)0);
    remembered[hand] = std::move(parts);
  }
}
void RememberAsleep(int hand) {
  UnityEngine::Transform* best = nullptr;
  int most = 0;
  for (auto c : UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::VRController*>()) {
    if (!c || !c->get_gameObject()->get_scene().IsValid()) continue;
    if (c->get_node().value__ != (hand ? UnityEngine::XR::XRNode::RightHand : UnityEngine::XR::XRNode::LeftHand).value__) continue;
    int parts = 0;
    std::string names;
    EachPart(c->get_transform().ptr(), [&](UnityEngine::MeshRenderer*, UnityEngine::MeshFilter* mf) {
      parts++, names += " \"" + std::string(mf->get_sharedMesh()->get_name()) + "\"";
    }, true);
    if (parts > most) most = parts, best = c->get_transform().ptr();
  }
  if (best) Remember(hand, best, true);
}
float FistToHandle(Handle const& h, V3 fist) {
  float best = 9999;
  if (!h.copy) return best;
  for (auto f : h.copy->GetComponentsInChildren<UnityEngine::MeshFilter*>(false)) {
    if (!f || !f->get_sharedMesh()) continue;
    auto t = f->get_transform();
    auto b = f->get_sharedMesh()->get_bounds();
    V3 c = b.get_center(), e = b.get_extents(), s = t->get_lossyScale();
    if (2 * std::max({std::abs(e.x * s.x), std::abs(e.y * s.y), std::abs(e.z * s.z)}) >= HandleGrip::kLongestPart) continue;
    V3 q = t->InverseTransformPoint(fist);
    q = v3(std::clamp(q.x, c.x - std::abs(e.x), c.x + std::abs(e.x)), std::clamp(q.y, c.y - std::abs(e.y), c.y + std::abs(e.y)),
           std::clamp(q.z, c.z - std::abs(e.z), c.z + std::abs(e.z)));
    best = std::min(best, len(sub(t->TransformPoint(q), fist)));
  }
  return best;
}
bool FromRemembered(int hand, UnityEngine::Transform* root) {
  int made = 0;
  for (auto const& p : remembered[hand]) {
    if (!p.mesh) continue;
    auto o = UnityEngine::GameObject::New_ctor("Part");
    o->set_layer(p.layer);
    o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(p.mesh.ptr());
    auto mine = o->AddComponent<UnityEngine::MeshRenderer*>();
    ArrayW<UnityEngine::Material*> mats(il2cpp_array_size_t(p.mats.size()));
    for (size_t i = 0; i < p.mats.size(); i++) mats[i] = p.mats[i] ? p.mats[i].ptr() : nullptr;
    mine->set_sharedMaterials(mats);
    if (p.block) mine->SetPropertyBlock(p.block.ptr());
    auto t = o->get_transform();
    t->SetParent(root, false);
    t->set_localPosition(p.lp), t->set_localRotation(p.lr), t->set_localScale(p.ls);
    made++;
  }
  return made > 0;
}

bool Take(int hand, int herHandWanted, bool straight) {
  if (hand != 0 && hand != 1) return false;
  Handle& h = handles[hand];
  if (h.where == Where::HeldOut && h.herRight == (herHandWanted == 1) && Context::Current() == GameContext::Menu) {
    h.where = Where::Hers, h.t = h.length + 1, h.takenBack = false, h.measured = true;
    lease = Clock() + kLease;
    why.clear();
    return true;
  }
  why = h.where != Where::Yours                                  ? "already taken"
        : Context::Current() != GameContext::Menu && !(Song::Current().paused && HandOver::PauseTake() >= 0) ? "not in the menu"
        : !herHands                                               ? "hands not posed yet"
        : HandProps::Active() != HandProps::Kind::None            ? "hands hold another prop"
                                                                  : "";
  if (!why.empty()) return false;
  RpsHand::GiveBack(hand);
  bool ok = false;
  Guard("MenuHandles take", [&] {
    auto c = Controller(hand);
    if (!c || [&] { int n = 0; EachPart(c, [&](auto, auto) { n++; }); return n == 0; }()) {
      if (straight) return void(why = "controller asleep: not handed over");
      if (remembered[hand].empty()) return void(why = c ? "controller shows no model, none remembered yet" : "controller asleep, no stored model");
      auto go = UnityEngine::GameObject::New_ctor("PalSaberMenuHandle");
      h.copy = go;
      if (!FromRemembered(hand, go->get_transform())) return void(why = "remembered model missing");
      Handle const& other = handles[1 - hand];
      h.herRight = herHandWanted == 0 || herHandWanted == 1 ? herHandWanted == 1 : !(other.where != Where::Yours && other.herRight);
      int her = h.herRight ? 1 : 0;
      InHerHand(hand, her, h.from, h.fromRot);
      h.at = h.from, h.rot = h.fromRot;
      go->get_transform()->SetPositionAndRotation(h.at, h.rot);
      h.length = kTakeNear, h.where = Where::Taking, h.t = 0, h.takenBack = false, h.fromCache = true;
      ok = true;
      return;
    }
    Remember(hand, c);
    auto go = UnityEngine::GameObject::New_ctor("PalSaberMenuHandle");
    h.copy = go;
    auto root = go->get_transform();
    root->set_position(c->get_position());
    root->set_rotation(c->get_rotation());
    for (auto r : c->GetComponentsInChildren<UnityEngine::MeshRenderer*>(false)) {
      if (!r || !r->get_enabled() || PartOfPointer(r->get_transform().ptr(), c)) continue;
      auto f = r->GetComponent<UnityEngine::MeshFilter*>();
      if (!f || !f->get_sharedMesh()) continue;
      auto o = UnityEngine::GameObject::New_ctor("Part");
      o->set_layer(r->get_gameObject()->get_layer());
      o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(f->get_sharedMesh());
      auto mine = o->AddComponent<UnityEngine::MeshRenderer*>();
      auto materials = r->get_sharedMaterials();
      mine->set_sharedMaterials(ArrayW<UnityEngine::Material*>(reinterpret_cast<Array<UnityEngine::Material*>*>(materials.convert())));
      auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
      r->GetPropertyBlock(block);
      mine->SetPropertyBlock(block);
      auto t = o->get_transform(), rt = r->get_transform();
      t->SetParent(root, false);
      t->set_localPosition(c->InverseTransformPoint(rt->get_position()));
      t->set_localRotation(qmul(inv(c->get_rotation()), rt->get_rotation()));
      V3 a = rt->get_lossyScale(), b = c->get_lossyScale();
      t->set_localScale(v3(a.x / std::max(1e-4f, b.x), a.y / std::max(1e-4f, b.y), a.z / std::max(1e-4f, b.z)));
      r->set_enabled(false);
      h.hidden.emplace_back(r);
    }
    if (h.hidden.empty()) {
      Restore(h, hand, false);
      return;
    }
    h.from = h.at = c->get_position(), h.fromRot = h.rot = c->get_rotation();
    float d[2] = {len(sub(herHand[0], h.from)), len(sub(herHand[1], h.from))};
    h.herRight = d[1] <= d[0];
    Handle const& other = handles[1 - hand];
    if (herHandWanted == 0 || herHandWanted == 1) h.herRight = herHandWanted == 1;
    else if (other.where != Where::Yours && other.herRight == h.herRight) h.herRight = !h.herRight;
    float far = d[h.herRight ? 1 : 0];
    h.length = far < 0.3f ? kTakeNear : kFlyOver + 0.1f * std::clamp(far - 1.0f, 0.0f, 4.0f);
    h.where = Where::Taking, h.t = 0, h.takenBack = false;
    if (straight) {
      InHerHand(hand, h.herRight ? 1 : 0, h.from, h.fromRot);
      h.at = h.from, h.rot = h.fromRot, h.length = kTakeNear;
      root->SetPositionAndRotation(h.at, h.rot);
      ok = true;
      return;
    }
    HandHaptics::Tap(hand, true);
    ok = true;
  });
  if (!ok && h.where == Where::Yours && (h.copy || !h.hidden.empty())) Restore(h, hand, false);
  if (ok) {
    lease = Clock() + kLease;
    MenuLaser::SincePlayerInput();
  }
  return ok;
}

void TakeNear() {
  if (!herHands) return;
  for (int hand : {0, 1}) {
    auto c = Controller(hand);
    if (!c || handles[hand].takenBack) continue;
    V3 p = c->get_position();
    if (std::min(len(sub(herHand[0], p)), len(sub(herHand[1], p))) < kReach) Take(hand);
  }
}

int InHerHandOn(bool right) {
  for (int hand : {1, 0})
    if (handles[hand].where != Where::Yours && handles[hand].where != Where::Flying && handles[hand].herRight == right) return hand;
  return -1;
}
int InHerRightHand() { return InHerHandOn(true); }

bool Hers(int hand) { return (hand == 0 || hand == 1) && handles[hand].where != Where::Yours; }
bool YoursAt(int hand, V3& at) {
  if ((hand != 0 && hand != 1) || handles[hand].where == Where::Yours) return false;
  at = handles[hand].at;
  return true;
}
bool AnyHers() { return Hers(0) || Hers(1); }
void Keep() {
  if (AnyHers()) lease = Clock() + kLease;
}

void GiveBack(int hand) {
  if (!Hers(hand)) return;
  Handle& h = handles[hand];
  if (h.where == Where::Flying || h.where == Where::HeldOut) return;
  auto c = Controller(hand);
  int her = h.herRight ? 1 : 0;
  V3 yours = c ? c->get_position() : v3(0, 0, 0);
  bool near = c && len(sub(yours, herHand[her])) < 1.0f;
  if (near && !HoldOut::Place(shoulderAt[her], lastHeadSeen, &yours, armReach[her]).ok) {
    near = false;
  }
  float w[kStyles] = {1.0f, 0.9f, near ? 1.1f : 0.0f};
  if (lastStyle >= 0 && lastStyle < kStyles) w[lastStyle] = 0;
  float sum = w[0] + w[1] + w[2], r = Rng::Range(0.0f, sum);
  int s = 0;
  while (s < kStyles - 1 && (r -= w[s]) > 0) s++;
  if (w[s] <= 0) s = lastStyle == Flip ? Lob : Flip;
  lastStyle = s;
  h.style = s, h.t = 0, h.from = h.at, h.fromRot = h.rot;
  h.gripWas = true;
  h.kept = false;
  h.out = {}, h.room = true;
  if (s == Hold) h.where = Where::HeldOut;
  else h.where = Where::Flying, h.length = s == Lob ? 0.8f : 0.6f;
}
void GiveBackAll() {
  for (int hand : {0, 1})
    if (!handles[hand].kept) GiveBack(hand);
  handles[0].takenBack = handles[1].takenBack = false;
}
void HoldFor(int hand, float seconds) {
  if (Hers(hand)) handles[hand].kept = true, handles[hand].keptUntil = Clock() + seconds;
}
void HoldIntoMap() {
  for (int hand : {0, 1}) HoldFor(hand, 15);
}
bool Held(int hand) { return Hers(hand) && handles[hand].kept; }

void PutBackNow() {
  for (int hand : {0, 1}) Restore(handles[hand], hand, false);
}
std::string const& LastWhy() { return why; }

bool TakenBack(int hand) {
  if (hand != 0 && hand != 1) return false;
  bool b = handles[hand].takenBack;
  return b;
}

void Aim(bool right, V3 target, float weight) {
  aimWant[right ? 1 : 0] = weight;
  if (weight > 0) aimAt[right ? 1 : 0] = target;
}
float Holding(bool right) { return smoothstep(holding[right ? 1 : 0]); }
bool Front(bool right, V3& at, float& lined) {
  int her = right ? 1 : 0;
  Handle* h = In(her);
  if (!h || !herHands) return false;
  auto const& m = model[h - handles];
  at = add(h->at, rot(h->rot, m.nose));
  lined = h->where == Where::Hers ? smoothstep((aimNow[her] - 0.7f) / 0.25f) : 0;
  return true;
}

void Pose(Body& body, float dt) {
  if (!herHands) {
    aimNow[0] = aimNow[1] = holding[0] = holding[1] = carrying[0] = carrying[1] = 0;
    return;
  }
  Guard("MenuHandles pose", [&] {
    for (int her : {0, 1}) {
      bool right = her == 1;
      Handle* h = In(her);
      V3 shoulder;
      bool arm = body.ShoulderPosition(right, shoulder);
      if (arm && body.ArmReach(right, armReach[her])) shoulderAt[her] = shoulder;
      if (h && h->where == Where::HeldOut && arm) {
        auto c = Controller(h == &handles[1] ? 1 : 0);
        V3 yours = c ? c->get_position() : v3(0, 0, 0);
        h->room = h->out.Step(shoulder, lastHeadSeen, c ? &yours : nullptr, armReach[her], dt);
        V3 wrist = add(h->out.at, mul(norm(sub(shoulder, h->out.at)), 0.06f));
        body.ApplyReach(right, add(wrist, v3(0, 0.012f * std::sin(h->t * 2.3f), 0)), smoothstep(std::min(1.0f, h->t / 0.4f)));
      }
      bool aims = h && h->where != Where::HeldOut;
      float want = aims ? aimWant[her] : 0;
      holding[her] = std::clamp(holding[her] + (aims ? kAimEase : -kAimEase) * dt, 0.0f, 1.0f);
      aimNow[her] += std::clamp(want - aimNow[her], -kAimEase * dt, kAimEase * dt);
      float hold = !h || (h->where == Where::Taking && h->t < 0.5f * h->length) ? 0 : 1;
      carrying[her] = std::clamp(carrying[her] + (aims && hold > 0 ? kAimEase : -kAimEase) * dt, 0.0f, 1.0f);
      V3 hips, wrist;
      Q frame;
      float beside = 0, palm = 0;
      if (carrying[her] > 0 && arm && body.Root() && body.HipsPosition(hips) && body.BesideLegs(right, beside) && body.HandFrame(right, wrist, frame, palm)) {
        auto rest = HandleGrip::Rest(right, palm);
        V3 fist = add(wrist, rot(frame, rest.at)), dir = rot(frame, rest.dir);
        auto c = HandleGrip::Carry(body.Root()->get_rotation(), hips, shoulder, fist, dir, right, beside, armReach[her]);
        body.CarryHandle(right, sub(c.at, fist), dir, c.dir, c.weight * smoothstep(carrying[her]));
      }
      float reach = 0, aim = arm && body.Root() && body.ArmReach(right, reach) ? smoothstep(aimNow[her]) : 0;
      V3 at{0, 0, 0}, dir{0, 0, 1};
      if (aim > 0) {
        at = HandleGrip::PointFrom(body.Root()->get_rotation(), shoulder, aimAt[her], right, reach);
        dir = norm(sub(aimAt[her], at));
      }
      body.HoldHandle(right, hold, at, dir, aim);
    }
  });
}

void LateUpdate(Body& body, V3 playerHead, bool menu, float dt) {
  lastHeadSeen = playerHead;
  clock += std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f);
  Guard("MenuHandles", [&] {
    if (!menu && !AnyHers()) {
      herHands = false;
      Seen();
      return;
    }
    float palm = 0;
    herHands = true;
    for (int i : {0, 1}) {
      V3 wrist;
      Q f;
      if (!body.HandFrame(i == 1, wrist, f, palm)) herHands = false;
      herHand[i] = wrist, herHandRot[i] = f;
      if (herHands && !body.HeldHandle(i == 1, heldAt[i], heldDir[i])) herHands = false;
      if (herHands) herHand[i] = add(wrist, rot(f, v3(0, 0, palm * 0.5f)));
    }
    if (!menu || !herHands) {
      if (AnyHers()) PutBackNow();
      Seen();
      return;
    }
    if (Now() >= nextRemember) {
      nextRemember = Now() + 5;
      for (int i : {0, 1})
        if (handles[i].where == Where::Yours && !RpsHand::Showing(i))
          if (auto c = Controller(i)) Remember(i, c);
    }
    for (auto& h : handles)
      if (h.kept && Clock() > h.keptUntil) h.kept = false, lease = std::min(lease, Clock());
    if (AnyHers() && Clock() > lease) GiveBackAll();
    for (int hand : {0, 1}) {
      Handle& h = handles[hand];
      if (h.where == Where::Yours) continue;
      if (!h.copy) {
        Restore(h, hand, false);
        continue;
      }
      auto c = Controller(hand);
      if (!c && !h.fromCache) {
        h.fromCache = true;
      }
      if (c && std::fmod(h.t, 0.5f) < dt && !RpsHand::Showing(hand)) {
        EachPart(c, [&](UnityEngine::MeshRenderer* r, UnityEngine::MeshFilter*) {
          r->set_enabled(false);
          for (auto& known : h.hidden)
            if (known && known.ptr() == r) return;
          h.hidden.emplace_back(r);
        });
        if (h.fromCache && !h.hidden.empty()) h.fromCache = false, ((void)0);
      }
      int her = h.herRight ? 1 : 0;
      V3 holdAt;
      Q holdRot;
      InHerHand(hand, her, holdAt, holdRot);
      h.t += dt;
      bool grip = PlayerInput::Grip(hand);
      bool grabbed = c && grip && !h.gripWas && h.where != Where::Flying && len(sub(c->get_position(), h.at)) < kGrab + 0.08f;
      h.gripWas = grip;
      if (grabbed) {
        h.takenBack = true;
        Restore(h, hand, true);
        continue;
      }
      switch (h.where) {
        case Where::Taking: {
          float k = smoothstep(std::min(1.0f, h.t / h.length));
          float arc = h.length > kTakeNear ? 0.12f * std::sin(PI * k) : 0;
          h.at = add(lerp(h.from, holdAt, k), v3(0, arc, 0)), h.rot = TurnOn(h, holdRot, k, h.t <= dt);
          if (k >= 1) h.where = Where::Hers;
          break;
        }
        case Where::Hers:
          h.at = holdAt, h.rot = holdRot;
          break;
        case Where::HeldOut: {
          h.at = holdAt, h.rot = holdRot;
          if (h.t > kHoldOutFor || !h.room) {
            h.where = Where::Flying, h.style = Lob, h.length = 0.8f, h.t = 0, h.from = h.at, h.fromRot = h.rot;
          }
          break;
        }
        case Where::Flying: {
          float k = std::min(1.0f, h.t / h.length), e = smoothstep(k);
          V3 to = c ? c->get_position() : add(playerHead, v3(hand ? 0.22f : -0.22f, -0.55f, 0.15f));
          Q toRot = c ? c->get_rotation() : h.fromRot;
          float up = (h.style == Lob ? 0.35f : 0.2f) * std::clamp(len(sub(to, h.from)) / 0.8f, 0.2f, 1.0f) * 4 * k * (1 - k);
          h.at = HoldOut::PastEyes(add(lerp(h.from, to, e), v3(0, up, 0)), h.from, to, playerHead);
          Q aim = TurnOn(h, toRot, e, h.t <= dt);
          if (h.style == Flip) {
            V3 side = norm(v3(to.z - h.from.z, 0, h.from.x - to.x));
            aim = qmul(Q::AngleAxis(360 * e, side), aim);
          }
          h.rot = aim;
          if (k >= 1) Restore(h, hand, true);
          break;
        }
        case Where::Yours: break;
      }
      if (h.copy) {
        auto t = h.copy->get_transform();
        t->set_position(h.at);
        t->set_rotation(h.rot);
        if (h.where != Where::Hers) h.measured = false;
        else if (!h.measured && h.t > h.length + 0.5f)
          h.measured = true, ((void)0);
      }
    }
    Seen();
  });
}

void Watch() {
  if (!AnyHers()) return;
  bool pauseHeld = Context::Current() == GameContext::Song && Song::Current().paused && HandOver::PauseTake() >= 0;
  int missed = Frame() - seenFrame;
  float since = Now() - seen;
  if (missed > kStallFrames && since > kStallSeconds) {
    WARN("MenuHandles: companion update stopped ({} frames, {:.1f} s): controllers restored", missed, since);
    PutBackNow();
  } else if (Context::Current() != GameContext::Menu && !pauseHeld) {
    WARN("MenuHandles: menu closed: controllers restored");
    PutBackNow();
  }
}
}
