#include "Npc/Snack.hpp"
#include "Npc/PlayerInput.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "GlobalNamespace/OVRInput.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/PropPaint.hpp"
#include "Npc/RpsPump.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector3.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Snack {
using namespace M;
namespace {
constexpr int kKinds = (int)Kind::Count;
constexpr float kReach = 0.18f;
constexpr float kReaching = 0.6f;
constexpr float kLying = 4.0f;
constexpr int kBites[kKinds] = {4, 6, 3, 4};
constexpr int kCrumbs = 28;

using Go = SafePtrUnity<UnityEngine::GameObject>;
Go item[kKinds];
Go bag;
SafePtrUnity<UnityEngine::Transform> crumb[kCrumbs];
V3 crumbVel[kCrumbs]{};
float crumbLife[kCrumbs]{};
int crumbNext = 0;
SafePtrUnity<UnityEngine::Material> crumbMat[kKinds];
bool made = false;

Kind kind = Kind::Donut;
int bites = 0;
float holdUntil = -1, offerUntil = -1, nextChip = 0;
bool shown = false, bagShown = false, atKnown = false;
V3 edge{0, 0, 0};
bool edgeKnown = false;
V3 at{0, 0, 0};
int holder = -1;
bool nearHand[2] = {false, false}, reaching[2] = {false, false}, gripWas[2] = {true, true};
bool eaten = false, thrown = false, thrownFast = false;
bool fed = false, lipsKnown = false;
V3 herLips{0, 0, 0};
float feedUntil = -1, herMouthFor = 0;
float mouthFor = 0, floorAt = 0;
enum class Free { None, Falling, Lying } free_ = Free::None;
V3 freeAt{0, 0, 0}, freeVel{0, 0, 0}, handWas{0, 0, 0}, handVel{0, 0, 0};
Q freeTurn{0, 0, 0, 1};
float lyingFor = 0;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

UnityEngine::Mesh* Torus(float R, float r, int around, int tube) {
  ArrayW<UnityEngine::Vector3> v(around * tube);
  ArrayW<int> tris(around * tube * 6);
  for (int i = 0; i < around; i++) {
    float a = 2 * PI * i / around;
    for (int j = 0; j < tube; j++) {
      float b = 2 * PI * j / tube;
      float d = R + r * std::cos(b);
      v[i * tube + j] = {d * std::cos(a), r * std::sin(b), d * std::sin(a)};
      int i2 = (i + 1) % around, j2 = (j + 1) % tube, k = 6 * (i * tube + j);
      int p = i * tube + j, q = i2 * tube + j, s = i2 * tube + j2, u = i * tube + j2;
      tris[k] = p, tris[k + 1] = u, tris[k + 2] = s, tris[k + 3] = p, tris[k + 4] = s, tris[k + 5] = q;
    }
  }
  auto mesh = UnityEngine::Mesh::New_ctor();
  mesh->set_vertices(v);
  mesh->set_triangles(tris);
  mesh->RecalculateNormals();
  mesh->RecalculateBounds();
  UnityEngine::Object::DontDestroyOnLoad(mesh);
  return mesh;
}

UnityEngine::Transform* Part(UnityEngine::GameObject* root, UnityEngine::PrimitiveType type, UnityEngine::Material* m, V3 pos, V3 size,
                             Q turn = Q(0, 0, 0, 1)) {
  auto go = UnityEngine::GameObject::CreatePrimitive(type);
  go->set_name("Part");
  if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
  if (m) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(m);
  auto t = go->get_transform();
  t->SetParent(root->get_transform(), false);
  t->set_localPosition(pos), t->set_localRotation(turn), t->set_localScale(size);
  return t.ptr();
}
UnityEngine::GameObject* Root(char const* name) {
  auto root = UnityEngine::GameObject::New_ctor(name);
  UnityEngine::Object::DontDestroyOnLoad(root);
  root->SetActive(false);
  return root;
}

void Make() {
  if (made) return;
  made = true;
  Guard("Snack make", [] {
    Q upright = Q::AngleAxis(90, v3(1, 0, 0));
    {
      auto root = Root("PalSaberSnackDonut");
      auto dough = PropPaint::Make({0.90f, 0.60f, 0.28f, 1}), icing = PropPaint::Make({1.0f, 0.45f, 0.70f, 1});
      auto ring = Part(root, UnityEngine::PrimitiveType::Cylinder, dough, v3(0, 0, 0), v3(1, 1, 1), upright);
      ring->GetComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(Torus(0.032f, 0.016f, 20, 10));
      auto top = Part(root, UnityEngine::PrimitiveType::Cylinder, icing, v3(0, 0, -0.008f), v3(1, 1, 1), upright);
      top->GetComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(Torus(0.032f, 0.0135f, 20, 10));
      top->set_localScale(v3(1.02f, 0.85f, 1.02f));
      UnityEngine::Color sc[] = {{1, 1, 1, 1}, {0.3f, 0.8f, 1, 1}, {1, 0.9f, 0.2f, 1}, {0.5f, 1, 0.4f, 1}};
      for (int i = 0; i < 12; i++) {
        float a = 2 * PI * (i + 0.35f * (i % 3)) / 12, d = 0.032f + 0.006f * ((i * 7) % 3 - 1);
        Part(root, UnityEngine::PrimitiveType::Cube, PropPaint::Make(sc[i % 4]), v3(d * std::cos(a), d * std::sin(a), -0.0205f),
             v3(0.0025f, 0.008f, 0.0025f), Q::AngleAxis(37.0f * i, v3(0, 0, 1)));
      }
      item[0] = root;
      crumbMat[0] = dough;
    }
    {
      auto root = Root("PalSaberSnackChipsBag");
      auto foil = PropPaint::Make({0.95f, 0.15f, 0.12f, 1}), band = PropPaint::Make({1.0f, 0.85f, 0.15f, 1}), crimp = PropPaint::Make({0.8f, 0.8f, 0.82f, 1});
      Part(root, UnityEngine::PrimitiveType::Cube, foil, v3(0, 0, 0), v3(0.11f, 0.15f, 0.04f));
      Part(root, UnityEngine::PrimitiveType::Sphere, foil, v3(0, 0, 0), v3(0.112f, 0.13f, 0.048f));
      Part(root, UnityEngine::PrimitiveType::Cube, band, v3(0, 0.005f, -0.028f), v3(0.08f, 0.035f, 0.002f));
      Part(root, UnityEngine::PrimitiveType::Cube, crimp, v3(0, 0.077f, 0), v3(0.112f, 0.01f, 0.012f));
      Part(root, UnityEngine::PrimitiveType::Cube, crimp, v3(0, -0.077f, 0), v3(0.112f, 0.01f, 0.012f));
      bag = root;
      auto chip = Root("PalSaberSnackChip");
      auto yellow = PropPaint::Make({1.0f, 0.82f, 0.30f, 1});
      Part(chip, UnityEngine::PrimitiveType::Sphere, yellow, v3(0, 0, 0), v3(0.042f, 0.035f, 0.006f), Q::AngleAxis(10, v3(1, 0, 0)));
      item[1] = chip;
      crumbMat[1] = yellow;
    }
    {
      auto root = Root("PalSaberSnackCookie");
      auto biscuit = PropPaint::Make({0.85f, 0.58f, 0.30f, 1}), choc = PropPaint::Make({0.30f, 0.16f, 0.08f, 1});
      Part(root, UnityEngine::PrimitiveType::Cylinder, biscuit, v3(0, 0, 0), v3(0.075f, 0.0055f, 0.075f), upright);
      for (int i = 0; i < 7; i++) {
        float a = 2 * PI * i / 7 + 0.4f, d = i == 0 ? 0 : 0.022f;
        V3 p = i == 0 ? v3(0.004f, -0.006f, 0) : v3(d * std::cos(a), d * std::sin(a), 0);
        Part(root, UnityEngine::PrimitiveType::Sphere, choc, v3(p.x, p.y, -0.006f), v3(0.009f, 0.009f, 0.005f));
        Part(root, UnityEngine::PrimitiveType::Sphere, choc, v3(-p.y, p.x, 0.006f), v3(0.009f, 0.009f, 0.005f));
      }
      item[2] = root;
      crumbMat[2] = biscuit;
    }
    {
      auto root = Root("PalSaberSnackRiceBall");
      auto rice = PropPaint::Make({0.97f, 0.97f, 0.95f, 1}), nori = PropPaint::Make({0.08f, 0.14f, 0.10f, 1});
      Part(root, UnityEngine::PrimitiveType::Sphere, rice, v3(0, -0.006f, 0), v3(0.075f, 0.062f, 0.04f));
      Part(root, UnityEngine::PrimitiveType::Sphere, rice, v3(0, 0.014f, 0), v3(0.052f, 0.05f, 0.038f));
      Part(root, UnityEngine::PrimitiveType::Cube, nori, v3(0, -0.026f, 0), v3(0.04f, 0.034f, 0.043f));
      item[3] = root;
      crumbMat[3] = rice;
    }
    for (int i = 0; i < kCrumbs; i++) {
      auto go = UnityEngine::GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Cube);
      go->set_name("PalSaberCrumb");
      if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
      UnityEngine::Object::DontDestroyOnLoad(go);
      go->get_transform()->set_localScale(v3(0.005f, 0.004f, 0.005f));
      go->SetActive(false);
      crumb[i] = go->get_transform();
    }
  });
}

UnityEngine::GameObject* Item() { return item[(int)kind] ? item[(int)kind].ptr() : nullptr; }
void Show(bool on) {
  for (int k = 0; k < kKinds; k++)
    if (item[k]) {
      bool want = on && k == (int)kind;
      if (item[k]->get_activeSelf() != want) item[k]->SetActive(want);
    }
  shown = on;
}
void ShowBag(bool on) {
  if (bag && bagShown != on) bag->SetActive(on);
  bagShown = on;
}
void Place(V3 pos, Q turn, float scale = 1) {
  auto go = Item();
  if (!go) return;
  auto t = go->get_transform();
  t->SetPositionAndRotation(pos, turn);
  t->set_localScale(v3(scale, scale, scale));
  at = pos, atKnown = true;
}
float Left();
constexpr float kBetweenLips = 0.008f;
V3 Reach(Q turn, V3 dir) {
  V3 half = kind == Kind::Chips ? v3(0.021f, 0.0175f, 0.003f) : kind == Kind::Donut ? v3(0.048f, 0.048f, 0.020f) : kind == Kind::Cookie ? v3(0.0375f, 0.0375f, 0.006f) : v3(0.0375f, 0.038f, 0.020f);
  V3 d = rot(inv(turn), dir), e = v3(d.x * half.x, d.y * half.y, d.z * half.z);
  float n = std::max(len(e), 1e-5f), s = Left() / n;
  return rot(turn, v3(e.x * half.x * s, e.y * half.y * s, e.z * half.z * s));
}
float Left() { return kind == Kind::Chips ? 1.0f : 0.45f + 0.55f * (float)bites / kBites[(int)kind]; }

void YourHead(V3& head, V3& fwd) {
  head = v3(0, 1.6f, 0), fwd = v3(0, 0, 1);
  if (auto main = UnityEngine::Camera::get_main()) {
    auto t = main->get_transform();
    head = t->get_position(), fwd = t->get_forward();
  }
}

Q FacingYou(V3 pos, V3 up, V3 fallback) {
  V3 head, look;
  YourHead(head, look);
  V3 away = sub(pos, head);
  away = sub(away, mul(up, dot(away, up)));
  return Q::LookRotation(len(away) > 0.01f ? norm(away) : fallback, up);
}

void Crumbs(V3 from, int n, V3 push) {
  for (int k = 0; k < n; k++) {
    int i = crumbNext;
    crumbNext = (crumbNext + 1) % kCrumbs;
    if (!crumb[i]) continue;
    crumb[i]->set_position(add(from, v3(Rng::Jitter(0.02f), Rng::Jitter(0.01f), Rng::Jitter(0.02f))));
    crumb[i]->set_rotation(Q::AngleAxis(Rng::Range(0, 360), norm(v3(Rng::Range(-1, 1), 1, Rng::Range(-1, 1)))));
    crumbVel[i] = add(push, v3(Rng::Jitter(0.35f), Rng::Range(0.0f, 0.25f), Rng::Jitter(0.35f)));
    crumbLife[i] = 3.5f;
    if (crumbMat[(int)kind]) crumb[i]->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(crumbMat[(int)kind].ptr());
    crumb[i]->get_gameObject()->SetActive(true);
  }
}
void StepCrumbs(float dt) {
  for (int i = 0; i < kCrumbs; i++) {
    if (crumbLife[i] <= 0 || !crumb[i]) continue;
    if ((crumbLife[i] -= dt) <= 0) {
      crumb[i]->get_gameObject()->SetActive(false);
      continue;
    }
    V3 p = crumb[i]->get_position();
    if (p.y > floorAt + 0.002f) {
      crumbVel[i].y -= 9.81f * dt;
      p = add(p, mul(crumbVel[i], dt));
      p.y = std::max(p.y, floorAt + 0.002f);
      crumb[i]->set_position(p);
    }
  }
}

void LetGo(V3 mouth) {
  if (holder < 0) return;
  holder = -1;
  thrown = true, thrownFast = len(handVel) > 1.5f;
  free_ = Free::Falling, freeAt = at, freeVel = handVel, lyingFor = 0;
  if (len(freeVel) > 5) freeVel = mul(norm(freeVel), 5);
}

void Yours(float dt) {
  bool offered = Now() < offerUntil && shown && atKnown;
  nearHand[0] = nearHand[1] = reaching[0] = reaching[1] = false;
  if (!offered && holder < 0) return;
  PlayerHands::Update();
  V3 head, look;
  YourHead(head, look);
  V3 mouth = add(add(head, v3(0, -0.08f, 0)), mul(norm(flat(look)), 0.06f));
  for (int h : {0, 1}) {
    auto c = PlayerHands::Get(h);
    if (!c) {
      if (holder == h) LetGo(mouth);
      continue;
    }
    bool grip = PlayerInput::Grip(h);
    bool gripNew = grip && !gripWas[h];
    gripWas[h] = grip;
    auto t = c->get_transform();
    V3 hand = t->get_position();
    if (holder < 0) {
      float d = len(sub(hand, at));
      nearHand[h] = d < kReach * 1.4f, reaching[h] = d < kReaching;
      if (offered && gripNew && d < kReach) {
        holder = h, handWas = hand, handVel = v3(0, 0, 0), mouthFor = 0;
        HandHaptics::Tap(h, false);
      }
      continue;
    }
    if (h != holder) continue;
    nearHand[h] = true;
    if (dt > 0) handVel = lerp(handVel, mul(sub(hand, handWas), 1 / dt), std::min(1.0f, dt / 0.05f));
    handWas = hand;
    if (!grip) {
      LetGo(mouth);
      continue;
    }
    Q turn = t->get_rotation();
    V3 pos = add(hand, rot(turn, v3(0, 0.01f, 0.06f)));
    Place(pos, qmul(turn, Q::AngleAxis(-20, v3(1, 0, 0))), Left());
    bool atHers = lipsKnown && Now() < feedUntil && bites > 0 && len(sub(pos, herLips)) < 0.13f;
    herMouthFor = atHers || herMouthFor < 0 ? herMouthFor + dt : 0;
    if (atHers && herMouthFor > 0.35f) {
      fed = true, herMouthFor = -1.6f, bites--;
      Crumbs(herLips, 4, v3(0, -0.1f, 0));
      HandHaptics::Tap(h, false);
      if (kind == Kind::Chips || bites <= 0) {
        holder = -1, mouthFor = 0;
        Show(false), atKnown = false;
        continue;
      }
    }
    mouthFor = !atHers && len(sub(pos, mouth)) < 0.12f ? mouthFor + dt : 0;
    if (mouthFor > 0.45f) {
      eaten = true, holder = -1, mouthFor = 0;
      Crumbs(mouth, 6, mul(norm(flat(look)), 0.2f));
      HandHaptics::Tap(h, false);
      Show(false), atKnown = false;
    }
  }
}

void Loose(float floorY, float dt) {
  if (free_ == Free::Falling) {
    freeVel.y -= 9.81f * dt;
    freeAt = add(freeAt, mul(freeVel, dt));
    if (freeAt.y <= floorY + 0.01f) {
      freeAt.y = floorY + 0.01f;
      free_ = Free::Lying;
      V3 along = len(flat(freeVel)) > 0.05f ? norm(flat(freeVel)) : v3(1, 0, 0);
      freeTurn = qmul(Q::LookRotation(v3(0, -1, 0), along), Q(0, 0, 0, 1));
      Crumbs(freeAt, 3, v3(0, 0.3f, 0));
    }
  }
  if (free_ == Free::Lying && (lyingFor += dt) > kLying) {
    free_ = Free::None;
    return Show(false);
  }
  Show(true);
  Place(freeAt, free_ == Free::Lying ? freeTurn : Q::FromToRotation(v3(0, 1, 0), norm(add(v3(0, 1, 0), mul(freeVel, 0.2f)))), Left());
}
}

char const* Name(Kind k) {
  switch (k) {
    case Kind::Donut: return "donut";
    case Kind::Chips: return "chips";
    case Kind::Cookie: return "cookie";
    case Kind::RiceBall: return "rice ball";
    default: return "snack";
  }
}
char const* Piece(Kind k) {
  switch (k) {
    case Kind::Donut: return "a donut";
    case Kind::Chips: return "a chip";
    case Kind::Cookie: return "a cookie";
    case Kind::RiceBall: return "a rice ball";
    default: return "a bite";
  }
}

void Start(Kind k) {
  Make();
  kind = k, bites = kBites[(int)k], nextChip = 0, edgeKnown = false;
  if (holder >= 0 || free_ != Free::None) holder = -1, free_ = Free::None;
}
void Hold(Kind) {
  Make();
  holdUntil = Now() + 0.25f;
}
bool InHerHand() { return shown && holder < 0 && free_ == Free::None; }
bool WristAt(V3 lips, Q face, V3& wrist) {
  if (edgeKnown) wrist = sub(add(lips, rot(face, v3(0, 0, -kBetweenLips))), edge);
  return edgeKnown;
}
bool Position(V3& out) {
  out = at;
  return shown && atKnown;
}
void Bite() {
  if (bites <= 0) return;
  bites--;
  Crumbs(at, kind == Kind::Chips ? 3 : 5, v3(0, -0.1f, 0));
  if (kind == Kind::Chips) nextChip = Now() + 0.6f;
}
int BitesLeft() { return bites; }
void Offer() {
  if (Now() >= offerUntil) eaten = thrown = thrownFast = fed = false, herMouthFor = 0, gripWas[0] = gripWas[1] = true;
  offerUntil = Now() + 0.3f;
}
bool Offering() { return holder < 0 && Now() < offerUntil; }
bool ReachingFor(int h) { return h >= 0 && h < 2 && Offering() && reaching[h]; }
int Holder() { return holder; }
bool Near(int h) { return h >= 0 && h < 2 && (holder == h || nearHand[h]); }
bool Eaten() { return std::exchange(eaten, false); }
void MayFeed() { feedUntil = Now() + 0.3f; }
bool Fed() { return std::exchange(fed, false); }
bool Thrown() { return std::exchange(thrown, false); }
bool ThrownFast() { return thrownFast; }
void Clear() {
  edgeKnown = false;
  bool crumbsOut = false;
  for (int i = 0; i < kCrumbs && !crumbsOut; i++) crumbsOut = crumbLife[i] > 0;
  if (!shown && !bagShown && holder < 0 && free_ == Free::None && holdUntil < 0 && !crumbsOut) return;
  holder = -1, free_ = Free::None, holdUntil = offerUntil = -1, eaten = thrown = fed = false, atKnown = false;
  nearHand[0] = nearHand[1] = false;
  for (int i = 0; i < kCrumbs; i++)
    if (crumbLife[i] > 0 && crumb[i]) crumbLife[i] = 0, crumb[i]->get_gameObject()->SetActive(false);
  Show(false), ShowBag(false);
}

void LateUpdate(Body& body, float floorY, bool handsBusy, float dt) {
  if (!made) return;
  Guard("Snack", [&] {
    floorAt = floorY;
    Q herFace;
    lipsKnown = holder >= 0 && body.Lips(herLips, herFace);
    Yours(dt);
    StepCrumbs(dt);
    bool hold = Now() < holdUntil && !handsBusy;
    V3 lw;
    Q lf;
    float lpalm = 0;
    if (kind == Kind::Chips && hold && body.HandFrame(false, lw, lf, lpalm)) {
      body.HandShape(false, Rps::Rock, 1);
      V3 up = norm(rot(lf, v3(0, 1, 0.2f))), across = norm(rot(lf, v3(1, 0, 0)));
      auto bt = bag->get_transform();
      V3 bpos = add(add(lw, rot(lf, v3(0.03f, 0, lpalm * 0.7f))), mul(up, 0.05f));
      bt->SetPositionAndRotation(bpos, FacingYou(bpos, v3(0, 1, 0), across));
      ShowBag(true);
    } else {
      ShowBag(false);
    }
    if (holder >= 0) return Show(true);
    if (free_ != Free::None) return Loose(floorY, dt);
    V3 wrist;
    Q f;
    float palm = 0;
    bool chipGone = kind == Kind::Chips && Now() < nextChip;
    if (!hold || bites <= 0 || chipGone || !body.HandFrame(true, wrist, f, palm)) {
      atKnown = atKnown && hold && chipGone;
      return Show(false);
    }
    body.HandShape(true, Rps::Rock, 0.7f);
    V3 up = norm(rot(f, v3(0, 1, 0.25f)));
    V3 grip = add(wrist, rot(f, v3(-0.02f, 0.0f, palm * 0.9f)));
    V3 across = norm(rot(f, v3(1, 0, 0)));
    V3 pos = add(grip, mul(up, 0.035f));
    Q turn = FacingYou(pos, up, across);
    Place(pos, turn, Left());
    Show(true);
    V3 lips;
    Q face;
    if (body.Lips(lips, face)) {
      V3 now = sub(add(pos, Reach(turn, rot(face, v3(0, 0.45f, -0.9f)))), wrist);
      edge = edgeKnown ? lerp(edge, now, damp(45, dt)) : now, edgeKnown = true;
    }
  });
}
}
