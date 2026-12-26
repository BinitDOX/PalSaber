#include "Npc/DuelPlay.hpp"

#include "Npc/DuelHud.hpp"

#include <chrono>
#include <cmath>
#include <vector>

#include "Config.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/Saber.hpp"
#include "GlobalNamespace/SaberTrail.hpp"
#include "GlobalNamespace/SaberTrailRenderer.hpp"
#include "GlobalNamespace/SaberType.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Duel.hpp"
#include "Npc/DuelLane.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/SaberPlay.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/TrickEnv.hpp"
#include "Npc/TrickFollow.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/Canvas.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MaterialPropertyBlock.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector2.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::DuelPlay {
using namespace M;
using UnityEngine::GameObject;
namespace {
constexpr int kTrail = 48;
constexpr float kTrailLasts = 0.3f;
constexpr float kTrailBright = 0.6f;
constexpr float kBlade = 1.0f, kGripBack = 0.04f;

struct Hand {
  SaberPlayer player;
  bool begun = false, right = false, flowing = false;
  float armLength = 0;
  float from = -1;
  struct Key { float time; int line, layer; };
  float lastCut = -1;
  std::vector<Key> decided;
  bool playing = false;
  bool done = false;
  float doneAt = 0;
  SafePtrUnity<GameObject> saber, trail;
  signed char saberOn = -1, trailOn = -1;
  UnityEngine::Transform* saberT = nullptr;
  SafePtrUnity<UnityEngine::Mesh> mesh;
  SafePtr<Array<UnityEngine::Vector3>> verts;
  SafePtr<Array<UnityEngine::Color>> colors;
  V3 base[kTrail], tip[kTrail];
  int filled = 0;
  float sampleIn = 0, reach = 1;
  SaberTricks::Pose trailWas{};
  SaberPose last{};
  SaberPose shown{};
  SaberTricks tricks;
  Interop::TriickSaber::Style style;
  BladeByEyes byEyes;
  float joinSpin = 0;
};
Hand hands[2];
SaberTricks::Pace pace;
int missedFor[2] = {0, 0};
BladesApart bladesApart;
float trailEvery = kTrailLasts / (kTrail - 1);
int side = 1, mapSeen = -1;
bool active = false, made = false;
bool logNotes = false;
int pumpHand = -1;
float pumpAt = -99;
int makeTries = 0;
float makeIn = 0;
V3 spot{0, 0, 0};
float yaw = 0, sumPlan = 0, sumSabers = 0, sumFrames = 0, logIn = 30;
UnityEngine::Color colors[2] = {{1, 0, 0, 1}, {0, 0, 1, 1}};

double Ms(std::chrono::steady_clock::time_point since) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
}

void Clear() {
  pumpHand = -1, pumpAt = -99;
  if (hands[0].begun || hands[1].begun)
    ((void)0);
  missedFor[0] = missedFor[1] = 0;
  if (pace.due > -1e8f)
    ((void)0);
  for (auto& h : hands) {
    if (h.saber) UnityEngine::Object::Destroy(h.saber.ptr());
    if (h.trail) UnityEngine::Object::Destroy(h.trail.ptr());
    if (h.mesh) UnityEngine::Object::Destroy(h.mesh.ptr());
    if (h.player.Active()) h.player.End();
    h.player = SaberPlayer();
    h.begun = h.right = h.playing = h.flowing = h.done = false, h.doneAt = 0, h.from = h.lastCut = -1, h.decided.clear(), h.armLength = 0;
    h.saber = (GameObject*)nullptr, h.trail = (GameObject*)nullptr, h.mesh = (UnityEngine::Mesh*)nullptr;
    h.verts = (Array<UnityEngine::Vector3>*)nullptr, h.colors = (Array<UnityEngine::Color>*)nullptr;
    h.filled = 0, h.sampleIn = 0, h.reach = 1, h.last = h.shown = SaberPose{};
    h.tricks.Reset(), h.tricks.ResetCounts(), h.joinSpin = 0, h.byEyes = {};
    h.saberOn = h.trailOn = -1, h.saberT = nullptr;
  }
  made = false, makeTries = 0, makeIn = 0;
  pace = {}, bladesApart = {};
}

bool OnUnder(UnityEngine::Transform* t, UnityEngine::Transform* top) {
  for (; t; t = t->get_parent()) {
    if (t == top) return true;
    if (!t->get_gameObject()->get_activeSelf()) return false;
  }
  return true;
}

SafePtrUnity<UnityEngine::Material> plainMat;
UnityEngine::Material* PlainMaterial() {
  if (plainMat) return plainMat.ptr();
  for (auto name : {"Standard", "Legacy Shaders/Diffuse"}) {
    auto s = UnityEngine::Shader::Find(name);
    if (!s) continue;
    auto m = UnityEngine::Material::New_ctor(s);
    UnityEngine::Object::DontDestroyOnLoad(m);
    plainMat = m;
    return m;
  }
  return nullptr;
}

int CopySaber(GameObject* go, GlobalNamespace::Saber* yours) {
  auto t = yours->get_transform();
  Q back = inv(t->get_rotation());
  auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
  int n = 0;
  for (auto r : t->GetComponentsInChildren<UnityEngine::MeshRenderer*>(true)) {
    auto f = r->GetComponent<UnityEngine::MeshFilter*>();
    auto mesh = f ? f->get_sharedMesh() : nullptr;
    auto material = r->get_sharedMaterial();
    if (!mesh || !material || !r->get_enabled() || !OnUnder(r->get_transform(), t)) continue;
    auto o = GameObject::New_ctor("Part");
    o->set_layer(r->get_gameObject()->get_layer());
    o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(mesh);
    auto mr = o->AddComponent<UnityEngine::MeshRenderer*>();
    mr->set_sharedMaterial(material);
    r->GetPropertyBlock(block);
    mr->SetPropertyBlock(block);
    auto pt = r->get_transform(), ot = o->get_transform();
    ot->SetParent(go->get_transform(), false);
    ot->set_localPosition(rot(back, sub(pt->get_position(), t->get_position())));
    ot->set_localRotation(qmul(back, pt->get_rotation()));
    ot->set_localScale(pt->get_lossyScale());
    n++;
  }
  return n;
}

int PlainSaber(GameObject* go, int color) {
  auto mat = PlainMaterial();
  auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
  int n = 0;
  for (int part : {0, 1}) {
    auto o = GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Cube);
    o->set_name(part ? "Blade" : "Grip");
    if (auto col = o->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
    auto r = o->GetComponent<UnityEngine::MeshRenderer*>();
    if (mat) r->set_sharedMaterial(mat);
    block->SetColor(StringW("_Color"), part ? colors[color] : UnityEngine::Color(0.08f, 0.08f, 0.1f, 1));
    r->SetPropertyBlock(block);
    auto ot = o->get_transform();
    ot->SetParent(go->get_transform(), false);
    ot->set_localPosition(part ? v3(0, 0, kBlade / 2) : v3(0, 0, -0.1f));
    ot->set_localScale(part ? v3(0.022f, 0.022f, kBlade) : v3(0.034f, 0.034f, 0.2f));
    n++;
  }
  return n;
}

void ColorTrail(Hand& h, int color) {
  ArrayW<UnityEngine::Color> cs(h.colors.ptr());
  for (int i = 0; i < kTrail; i++) {
    float u = (float)i / (kTrail - 1);
    UnityEngine::Color c = colors[color];
    float const white = 0.35f * std::max(0.0f, 1 - 4 * u);
    c.r += (1 - c.r) * white, c.g += (1 - c.g) * white, c.b += (1 - c.b) * white;
    c.a = kTrailBright * std::pow(1 - u, 0.8f);
    cs[2 * i + 1] = c;
    c.a *= 0.6f;
    cs[2 * i] = c;
  }
  h.mesh->set_colors(cs);
}

void MakeTrail(Hand& h, int color, UnityEngine::Material* trailMat, bool own) {
  auto tg = GameObject::New_ctor("PalSaberDuelTrail");
  h.trail = tg;
  auto mesh = UnityEngine::Mesh::New_ctor();
  mesh->MarkDynamic();
  h.mesh = mesh;
  h.verts = static_cast<Array<UnityEngine::Vector3>*>(ArrayW<UnityEngine::Vector3>(2 * kTrail).convert());
  h.colors = static_cast<Array<UnityEngine::Color>*>(ArrayW<UnityEngine::Color>(2 * kTrail).convert());
  ArrayW<UnityEngine::Vector2> uv(2 * kTrail);
  ArrayW<int> tris(6 * (kTrail - 1));
  for (int i = 0; i < kTrail; i++) {
    float u = (float)i / (kTrail - 1);
    uv[2 * i] = {u, 0}, uv[2 * i + 1] = {u, 1};
  }
  for (int i = 0; i + 1 < kTrail; i++) {
    int k = 6 * i, v = 2 * i;
    tris[k] = v, tris[k + 1] = v + 1, tris[k + 2] = v + 2, tris[k + 3] = v + 1, tris[k + 4] = v + 3, tris[k + 5] = v + 2;
  }
  mesh->set_vertices(ArrayW<UnityEngine::Vector3>(h.verts.ptr()));
  mesh->set_uv(uv);
  ColorTrail(h, color);
  mesh->set_triangles(tris);
  mesh->set_bounds(UnityEngine::Bounds(v3(0, 1.5f, 3), v3(40, 40, 40)));
  tg->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(mesh);
  auto mr = tg->AddComponent<UnityEngine::MeshRenderer*>();
  mr->set_sharedMaterial(trailMat);
  if (own) {
    auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
    UnityEngine::Color c = colors[color];
    c.a = 0.35f;
    block->SetColor(StringW("_Color"), c);
    mr->SetPropertyBlock(block);
  }
}

SafePtrUnity<UnityEngine::Material> ownTrailMat;
bool ownTrailTinted = false;
char const* ownTrailName = "";
UnityEngine::Material* FromRenderer(GlobalNamespace::SaberTrailRenderer* tr) {
  if (!tr) return nullptr;
  UnityEngine::MeshRenderer* r = tr->_meshRenderer ? tr->_meshRenderer.unsafePtr() : nullptr;
  if (!r) r = tr->GetComponent<UnityEngine::MeshRenderer*>();
  return r ? r->get_sharedMaterial().unsafePtr() : nullptr;
}
UnityEngine::Material* TrailMaterial(bool& own, char const*& from) {
  own = false;
  if (ownTrailMat && !ownTrailTinted) return from = ownTrailName, ownTrailMat.ptr();
  if (auto ui = UnityEngine::Canvas::GetDefaultCanvasMaterial()) {
    auto m = UnityEngine::Material::New_ctor(ui.ptr());
    m->SetInt(StringW("unity_GUIZTestMode"), 4);
    UnityEngine::Object::DontDestroyOnLoad(m);
    ownTrailMat = m, ownTrailTinted = false, ownTrailName = "UI, companion colour";
    return from = ownTrailName, m;
  }
  for (auto tr : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::SaberTrailRenderer*>(true))
    if (auto m = FromRenderer(tr)) return from = "player trail", m;
  for (auto t : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::SaberTrail*>(true))
    if (auto m = t ? FromRenderer(t->_trailRendererPrefab.unsafePtr()) : nullptr) return from = "player trail prefab", m;
  for (auto tr : UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::SaberTrailRenderer*>())
    if (auto m = FromRenderer(tr)) return from = "loaded trail", m;
  if (ownTrailMat) return own = ownTrailTinted, from = ownTrailName, ownTrailMat.ptr();
  for (auto name : {"Sprites/Default", "Legacy Shaders/Particles/Alpha Blended", "Particles/Standard Unlit"}) {
    auto sh = UnityEngine::Shader::Find(name);
    if (!sh) continue;
    auto m = UnityEngine::Material::New_ctor(sh);
    UnityEngine::Object::DontDestroyOnLoad(m);
    ownTrailMat = m, ownTrailTinted = false, ownTrailName = name;
    return from = name, m;
  }
  own = true, from = "own Standard, fade";
  auto base = PlainMaterial();
  if (!base) return nullptr;
  auto m = UnityEngine::Material::New_ctor(base);
  m->SetFloat(StringW("_Mode"), 2);
  m->SetInt(StringW("_SrcBlend"), 5), m->SetInt(StringW("_DstBlend"), 10), m->SetInt(StringW("_ZWrite"), 0);
  m->DisableKeyword(StringW("_ALPHATEST_ON")), m->EnableKeyword(StringW("_ALPHABLEND_ON")), m->DisableKeyword(StringW("_ALPHAPREMULTIPLY_ON"));
  m->set_renderQueue(3000);
  UnityEngine::Object::DontDestroyOnLoad(m);
  ownTrailMat = m, ownTrailTinted = true, ownTrailName = from;
  return m;
}

void Make(float dt) {
  if (made || (makeIn -= dt) > 0) return;
  makeIn = 0.5f;
  auto t0 = std::chrono::steady_clock::now();
  GlobalNamespace::Saber* yours[2] = {nullptr, nullptr};
  for (auto s : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::Saber*>(true)) {
    if (!s) continue;
    int k = s->get_saberType().value__ == 0 ? 0 : 1;
    if (!yours[k] || (!yours[k]->get_gameObject()->get_activeInHierarchy() && s->get_gameObject()->get_activeInHierarchy())) yours[k] = s;
  }
  if ((!yours[0] || !yours[1]) && ++makeTries < 4) return;
  makeTries += yours[0] && yours[1];
  made = true;
  bool ownTrail = false;
  char const* trailFrom = "";
  UnityEngine::Material* trailMat = TrailMaterial(ownTrail, trailFrom);
  float lasts = kTrailLasts;
  for (auto t : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::SaberTrail*>(true))
    if (t && t->_trailDuration > 0.02f) {
      lasts = std::clamp((float)t->_trailDuration, 0.15f, 0.3f);
      break;
    }
  trailEvery = lasts / (kTrail - 1);
  DuelLane::NoteColors(colors[0], colors[1]);
  for (int k : {0, 1}) {
    auto& h = hands[k];
    auto go = GameObject::New_ctor(k ? "PalSaberDuelSaberB" : "PalSaberDuelSaberA");
    go->SetActive(false);
    h.saber = go, h.saberOn = 0, h.saberT = go->get_transform();
    int n = yours[k] ? CopySaber(go, yours[k]) : 0;
    bool plain = n == 0;
    if (plain) n = PlainSaber(go, k);
    if (trailMat) MakeTrail(h, k, trailMat, ownTrail);
  }
}

void Begin(Hand& h, int color, Body& body, V3 feet) {
  SaberPlayConfig cfg;
  auto s = Song::Current();
  if (s.njs > 1) cfg.njs = s.njs;
  cfg.skill = 0.85f;
  cfg.flow = 1.0f;
  cfg.seed = (uint32_t)(Song::Which() * 7919 + color * 31 + 1);
  cfg.hand = color ? 1 : -1;
  h.right = color == 1;
  h.style = Interop::TriickSaber::ReadStyle(h.right);
  h.tricks.Seed((uint32_t)Rng::RangeInt(1, 1 << 30));
  cfg.bladeLength = kBlade, cfg.gripBack = kGripBack;
  cfg.tipAcross = 0.5f, cfg.avoidOtherColour = false;
  float reach;
  if (body.ArmReach(h.right, reach)) cfg.armLength = std::clamp(reach * 0.98f, 0.35f, 0.75f);
  PlayerSpace lane{DuelLane::Origin(side), DuelLane::Turn(side)};
  SaberPose now{add(feet, rot(DuelLane::Turn(side), v3(h.right ? 0.25f : -0.25f, 0.95f, 0.25f))), DuelLane::Turn(side)};
  h.player.Begin(color, cfg, lane, s.time, now);
  h.begun = true, h.from = s.time + 0.5f, h.last = h.shown = now, h.flowing = cfg.flow > 0, h.armLength = cfg.armLength;
  DuelLane::CountFrom(s.time + 0.5f);
}

void Trick(int k, float t, float dt, V3 feet, V3 head) {
  Hand& h = hands[k];
  h.shown = h.last;
  auto mode = SaberPlayDriver::GetTrickMode();
  if (mode == SaberPlayDriver::TrickMode::Off) return;
  using Kind = SaberTricks::Kind;
  auto env = TrickEnv(h.player, k, t, {DuelLane::Origin(side), DuelLane::Turn(side)});
  pace.follow = YourTricksPerMinute();
  env.style = h.style, env.planHits = true;
  env.pace = &pace, env.force = mode == SaberPlayDriver::TrickMode::On;
  env.blade = kBlade, env.gripBack = kGripBack;
  env.hasBody = true, env.herRoot = feet, env.herHead = head;
  if (Hand& o = hands[1 - k]; o.playing && o.begun)
    env.other = [&o](float x) {
      SaberPose p = o.player.PoseAt(x);
      SaberTricks::Pose plan{p.position, p.rotation};
      return std::pair{plan, o.tricks.At(x, plan, kBlade, kGripBack)};
    };
  SaberTricks::Pose plan{h.last.position, h.last.rotation};
  Kind was = h.tricks.Doing();
  if (h.joinSpin != 0 && dt > 0) h.tricks.Join(t, plan, env, h.joinSpin);
  h.joinSpin = 0;
  auto got = h.tricks.Apply(t, dt, plan, env);
  h.shown = {got.position, got.rotation};
  if (V3 eyes; PlayerInput::Head(eyes) && h.byEyes.Step(h.tricks.Doing() != Kind::None, t, got, eyes, kBlade))
    ((void)0);
  if (pace.askedTook >= 0) ((void)0), pace.askedTook = -1;
  if (pace.Dropped(t)) ((void)0);
  if (was != Kind::None || h.tricks.Doing() == Kind::None) return;
  bool spin = h.tricks.Doing() == Kind::Spin;
  if (Hand& o = hands[1 - k]; spin && o.playing && o.tricks.Doing() == Kind::None && Rng::Chance(0.9f)) o.joinSpin = h.tricks.SpinWay();
}

void Trail(Hand& h, float dt) {
  bool on = h.mesh && (DuelLane::PartsOn() & DuelLane::kTrails);
  if (h.trail && h.trailOn != (signed char)on) h.trail->SetActive(on), h.trailOn = on;
  if (!on) return;
  int const color = h.right ? 1 : 0;
  UnityEngine::Color song[2];
  DuelLane::NoteColors(song[0], song[1]);
  auto const &was = colors[color], &is = song[color];
  if (std::abs(is.r - was.r) + std::abs(is.g - was.g) + std::abs(is.b - was.b) > 0.004f) {
    colors[color] = is, ColorTrail(h, color);
  }
  V3 b = h.shown.position, t = add(b, rot(h.shown.rotation, v3(0, 0, kBlade)));
  SaberTricks::Pose const now{h.shown.position, h.shown.rotation};
  auto push = [&](SaberTricks::Pose const& p) {
    std::copy_backward(h.base, h.base + kTrail - 1, h.base + kTrail), std::copy_backward(h.tip, h.tip + kTrail - 1, h.tip + kTrail);
    h.base[0] = h.base[1] = p.position, h.tip[0] = h.tip[1] = add(p.position, rot(p.rotation, v3(0, 0, kBlade)));
    h.filled = std::min(kTrail, std::max(2, h.filled + 1));
  };
  if (h.filled == 0) {
    push(now);
  } else if (dt > 0) {
    float at = std::max(h.sampleIn, dt - kTrail * trailEvery);
    for (; at <= dt; at += trailEvery) push(BladesApart::Mix(h.trailWas, now, at / dt));
    h.sampleIn = at - dt;
  }
  h.trailWas = now;
  h.base[0] = b, h.tip[0] = t;
  ArrayW<UnityEngine::Vector3> vs(h.verts.ptr());
  bool spin = h.tricks.Doing() == SaberTricks::Kind::Spin && h.tricks.Turns() > 0;
  float want = spin ? std::min(1.0f, h.tricks.Lasts() / h.tricks.Turns() / (trailEvery * (kTrail - 1))) : 1.0f;
  h.reach += std::clamp(want - h.reach, -dt / 0.1f, dt / 0.2f);
  for (int i = 0; i < kTrail; i++) {
    float x = i * h.reach;
    int a = std::min((int)x, h.filled - 1), b = std::min(a + 1, h.filled - 1);
    vs[2 * i] = lerp(h.base[a], h.base[b], x - (int)x), vs[2 * i + 1] = lerp(h.tip[a], h.tip[b], x - (int)x);
  }
  h.mesh->set_vertices(vs);
}
void TellDriver() {
  if (!hands[0].playing && !hands[1].playing) return;
  SaberPlayDriver::LaneHand lh[2];
  int n = 0;
  for (auto const& h : hands)
    if (h.playing && h.begun) lh[n++] = {&h.player, h.right, h.flowing, h.armLength, h.last};
  SaberPlayDriver::PlaysInLane(DuelLane::Origin(side), DuelLane::Turn(side), lh, n);
}
}

int Side() { return side; }
V3 Spot() { return spot; }
float Yaw() { return yaw; }
bool AtSpot() {
  auto c = Companion::Instance();
  V3 feet, head;
  UnityEngine::Quaternion f;
  return c && c->WhereSheStands(feet, head, f) && len(flat(sub(feet, spot))) < 0.35f;
}

void CheerPump() {
  pumpHand = Rng::Chance(0.6f) ? 1 : 0, pumpAt = Song::Current().time;
}

float SaberOffHand(bool right) {
  for (auto const& h : hands)
    if (h.playing && h.right == right) return len(sub(h.shown.position, h.last.position));
  return -1;
}

float BladeUp(bool right) {
  for (auto const& h : hands)
    if (h.playing && h.right == right) return rot(h.shown.rotation, v3(0, 0, 1)).y;
  return 0;
}

void SetLogNotes(bool on) { logNotes = on; }

bool AskTrick(float within) {
  auto song = Song::Current();
  if (!active || Duel::HerFailed() || !(hands[0].playing || hands[1].playing) || !song.active || song.paused || SaberPlayDriver::GetTrickMode() == SaberPlayDriver::TrickMode::Off) return false;
  pace.Ask(song.time, within);
  return true;
}

void LateUpdate(Body& body, float dt) {
  if (!Duel::SideBySide()) {
    DuelHud::Hide();
    if (active) {
      active = false;
      spot = v3(0, 0, 0);
      DuelLane::Stop();
      Guard("DuelPlay clear", [] { Clear(); });
      if (sumFrames > 0) ((void)0);
    }
    return;
  }
  Guard("DuelPlay", [&] {
    auto s = Song::Current();
    if (!s.active) return;
    auto c = Companion::Instance();
    V3 feet, head;
    UnityEngine::Quaternion facing;
    if (!c || !c->WhereSheStands(feet, head, facing)) return;
    if (!active || mapSeen != Song::Which()) {
      Clear();
      DuelHud::Hide();
      active = true, mapSeen = Song::Which();
      side = DuelLane::ChosenSide();
      spot = DuelLane::Origin(side), yaw = DuelLane::Yaw(side);
      sumPlan = sumSabers = sumFrames = 0, logIn = 30;
      DuelLane::Start(side);
    }
    Make(dt);
    DuelHud::Update();
    if (s.paused) return TellDriver();
    float off = len(flat(sub(feet, spot)));
    auto t0 = std::chrono::steady_clock::now();
    for (int k : {0, 1}) {
      auto& h = hands[k];
      h.playing = off < (h.begun ? 1.0f : 0.35f);
      if (!h.playing) continue;
      if (!h.begun) Begin(h, k, body, feet);
      if (Duel::HerFailed() && !h.done) h.done = true, h.doneAt = s.time, h.player.Finish(s.time), ((void)0);
      V3 shoulder;
      if (!body.ShoulderPosition(h.right, shoulder)) shoulder = add(feet, rot(facing, v3(h.right ? 0.18f : -0.18f, 1.35f, 0)));
      V3 other;
      if (!body.ShoulderPosition(!h.right, other)) other = shoulder;
      shoulder = body.WithoutDance(shoulder), other = body.WithoutDance(other);
      h.player.SetMeetPoint(add(c->get_transform()->get_position(), rot(DuelLane::Turn(side), v3(0, 0, 0.82f))));
      h.player.SetBodyMiddle(mul(add(shoulder, other), 0.5f));
      h.player.Plan(s.time, shoulder, facing);
      h.last = h.player.SaberAt(s.time);
      if (h.done) {
        float w = smoothstep(std::clamp((s.time - h.doneAt) / 0.7f, 0.0f, 1.0f));
        float sd = h.right ? 1.0f : -1.0f, ph = s.time * (h.right ? 1.45f : 1.2f) + (h.right ? 2.1f : 0.0f);
        float pump = pumpHand == k ? std::sin(std::clamp((s.time - pumpAt) / 1.1f, 0.0f, 1.0f) * 3.14159f) : 0;
        V3 grip = add(feet, rot(facing, v3(sd * (0.21f + 0.05f * pump), 0.88f + 0.012f * std::sin(ph) + 0.55f * pump, 0.12f + 0.008f * std::sin(ph * 0.7f) + 0.10f * pump)));
        V3 dir = lerp(v3(sd * (0.18f + 0.03f * std::sin(ph * 0.8f)), -0.80f, 0.55f), v3(sd * 0.25f, 0.85f, 0.3f), pump);
        auto down = look(rot(facing, norm(dir)));
        h.last.position = lerp(h.last.position, grip, w), h.last.rotation = slerp(h.last.rotation, down, w);
      }
      if (pace.due < -1e8f) pace.slow = Rng::Range(1.3f, 1.95f);
      if (!h.done || h.tricks.Doing() != SaberTricks::Kind::None) Trick(k, s.time, h.done ? 0.0f : dt, feet, head);
      else h.shown = h.last;
      for (auto const& p : h.player.Notes()) {
        if (p.noteTime < h.from || p.cutTime > s.time) continue;
        bool seen = false;
        for (auto& d : h.decided) seen |= std::abs(d.time - p.noteTime) < 0.001f && d.line == p.lineIndex && d.layer == p.lineLayer;
        if (seen) continue;
        if (h.decided.size() >= 64) h.decided.erase(h.decided.begin());
        h.decided.push_back({p.noteTime, p.lineIndex, p.lineLayer});
        bool hit = p.outcome == SaberNoteOutcome::Cut || p.outcome == SaberNoteOutcome::Grouped;
        missedFor[0] += p.outcome == SaberNoteOutcome::Unreachable, missedFor[1] += p.outcome == SaberNoteOutcome::TooClose;
        if (logNotes && !hit) {
          auto inLane = [&](V3 v) { return rot(inv(DuelLane::Turn(side)), sub(v, DuelLane::Origin(side))); };
          V3 root = inLane(c->get_transform()->get_position()), hipsAt = inLane(feet), sh = inLane(shoulder), note = inLane(p.target);
          V3 raw{0, 0, 0};
          if (body.ShoulderPosition(h.right, raw)) raw = inLane(raw);
        }
        if (hit) h.lastCut = p.cutTime;
        if (hit) DuelLane::Cut(k, p.noteTime, p.lineIndex, p.lineLayer, std::abs(p.cutTime - p.aimTime));
      }
    }
    TellDriver();
    SaberTricks::Pose shown[2], plan[2];
    bool trick = false;
    for (int k : {0, 1}) {
      auto const& h = hands[k];
      trick |= h.playing && h.tricks.Doing() != SaberTricks::Kind::None;
      shown[k] = {h.shown.position, h.shown.rotation}, plan[k] = {h.last.position, h.last.rotation};
    }
    if (bladesApart.Step(trick, s.time, shown, plan, kBlade))
      ((void)0);
    auto t1 = std::chrono::steady_clock::now();
    bool show = DuelLane::PartsOn() & DuelLane::kSabers;
    for (int k : {0, 1}) {
      auto& h = hands[k];
      bool on = show && h.begun;
      if (h.saber && h.saberOn != (signed char)on) h.saber->SetActive(on), h.saberOn = on;
      if (!h.begun) continue;
      if (h.saber && h.saberT) h.saberT->SetPositionAndRotation(h.shown.position, h.shown.rotation);
      body.GripSaber(h.right, add(h.last.position, rot(h.last.rotation, v3(0, 0, -kGripBack))), h.last.rotation, 1);
      Trail(h, dt);
    }
    sumPlan += (float)std::chrono::duration<double, std::milli>(t1 - t0).count(), sumSabers += (float)Ms(t1), sumFrames++;
    if ((logIn -= dt) <= 0) {
      logIn = 30;
    }
  });
}
}
