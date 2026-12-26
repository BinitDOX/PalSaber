#include "Npc/Confetti.hpp"
#include "Npc/PlayerInput.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "Config.hpp"
#include "Npc/ConfettiSim.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/Photos.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/PropPaint.hpp"
#include "Npc/RpsPump.hpp"
#include "UnityEngine/AudioClip.hpp"
#include "Npc/VoiceLevel.hpp"
#include "UnityEngine/AudioRolloffMode.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Graphics.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Matrix4x4.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Rendering/ShadowCastingMode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Confetti {
using namespace M;
namespace {
constexpr int kColors = 8, kPool = 2 * ConfettiSim::kPieces;
constexpr int kRate = 44100;
UnityEngine::Color const kColor[kColors] = {{0.00f, 1.00f, 0.85f, 1}, {1.00f, 0.00f, 0.50f, 1}, {1.00f, 0.78f, 0.00f, 1},
                                             {0.05f, 0.25f, 1.00f, 1}, {1.00f, 0.05f, 0.10f, 1}, {0.25f, 1.00f, 0.00f, 1},
                                             {0.70f, 0.00f, 1.00f, 1}, {1.00f, 0.40f, 0.00f, 1}};
constexpr float kShine = 0.35f;
SafePtrUnity<UnityEngine::Material> materials[kColors], popperBody, popperRim, popperStripe, yoursBody;
std::vector<SafePtrUnity<UnityEngine::GameObject>> pool;
std::vector<SafePtrUnity<UnityEngine::Transform>> poolT;
std::vector<SafePtrUnity<UnityEngine::Renderer>> poolR;
std::vector<uint8_t> poolOn;
int poseAll = 0;
enum class Look { Objects, Batch };
Look look = Look::Objects;
bool batchDrawing = false;
SafePtrUnity<UnityEngine::Mesh> cube;
SafePtr<Array<UnityEngine::Matrix4x4>> matrices;
SafePtrUnity<UnityEngine::GameObject> popper, yours;
SafePtrUnity<UnityEngine::AudioClip> popClip;
SafePtrUnity<UnityEngine::AudioSource> popSource;
std::vector<ConfettiSim::Piece> pieces;
float momentAt = -100, holdUntil = -1, herAt = -100, offerUntil = -1, joint = -100;
float owed = 0;
Moment moment = Moment::None, herLast = Moment::None;
bool momentTaken = true, popperShown = false, made = false, spent = false;
int yourHand = -1;
bool gripWas[2] = {true, true}, triggerWas[2] = {true, true}, yourPop = false, yourAtHer = false;
V3 handWas[2] = {};
float yourGoneAt = -1, noDrawUntil = -1;
bool claims[2] = {false, false};
V3 mouth{0, 0, 0}, mouthDir{0, 0, 1};
bool mouthKnown = false;
uint32_t seed = 1;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

UnityEngine::GameObject* Prim(UnityEngine::PrimitiveType type, char const* name, UnityEngine::Material* mat) {
  auto go = UnityEngine::GameObject::CreatePrimitive(type);
  go->set_name(name);
  if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
  if (mat) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(mat);
  return go;
}

void Make() {
  if (made) return;
  made = true;
  Guard("Confetti make", [] {
    for (int c = 0; c < kColors; c++) materials[c] = PropPaint::Make(kColor[c], kShine);
    popperBody = PropPaint::Make({1.0f, 0.12f, 0.50f, 1});
    popperStripe = PropPaint::Make({1.0f, 0.97f, 0.90f, 1});
    popperRim = PropPaint::Make({1.0f, 0.78f, 0.10f, 1});
    yoursBody = PropPaint::Make({0.10f, 0.45f, 1.0f, 1});
    auto make = [&](char const* name, UnityEngine::Material* body) {
      auto root = UnityEngine::GameObject::New_ctor(name);
      UnityEngine::Object::DontDestroyOnLoad(root);
      auto part = [&](UnityEngine::PrimitiveType type, UnityEngine::Material* m, V3 at, V3 size) {
        auto t = Prim(type, "Part", m)->get_transform();
        t->SetParent(root->get_transform(), false);
        t->set_localPosition(at);
        t->set_localScale(size);
      };
      for (int k = 0; k < 6; k++) {
        float r = 0.026f + 0.0045f * k;
        part(UnityEngine::PrimitiveType::Cylinder, k % 2 ? popperStripe.ptr() : body, v3(0, 0.011f + 0.02f * k, 0), v3(r, 0.0102f, r));
      }
      part(UnityEngine::PrimitiveType::Cylinder, popperRim.ptr(), v3(0, 0.124f, 0), v3(0.054f, 0.004f, 0.054f));
      part(UnityEngine::PrimitiveType::Sphere, materials[2].ptr(), v3(0.006f, 0.127f, 0.004f), v3(0.030f, 0.012f, 0.026f));
      part(UnityEngine::PrimitiveType::Sphere, materials[0].ptr(), v3(-0.008f, 0.128f, -0.005f), v3(0.024f, 0.010f, 0.022f));
      part(UnityEngine::PrimitiveType::Cylinder, popperRim.ptr(), v3(0, -0.002f, 0), v3(0.022f, 0.003f, 0.022f));
      part(UnityEngine::PrimitiveType::Cube, popperRim.ptr(), v3(0, -0.026f, 0), v3(0.003f, 0.045f, 0.003f));
      part(UnityEngine::PrimitiveType::Sphere, popperRim.ptr(), v3(0, -0.052f, 0), v3(0.012f, 0.012f, 0.012f));
      root->SetActive(false);
      return root;
    };
    popper = make("PalSaberPopper", popperBody.ptr());
    yours = make("PalSaberYourPopper", yoursBody.ptr());
    for (int i = 0; i < kPool; i++) {
      auto go = Prim(UnityEngine::PrimitiveType::Cube, "PalSaberConfetti", materials[i % kColors].ptr());
      UnityEngine::Object::DontDestroyOnLoad(go);
      go->SetActive(false);
      pool.emplace_back(go);
      poolT.emplace_back(go->get_transform());
      auto r = go->GetComponent<UnityEngine::Renderer*>();
      r->set_shadowCastingMode(UnityEngine::Rendering::ShadowCastingMode::Off), r->set_receiveShadows(false);
      poolR.emplace_back(r);
      poolOn.push_back(0);
    }
    if (auto mf = pool.empty() ? nullptr : pool[0]->GetComponent<UnityEngine::MeshFilter*>()) cube = mf->get_sharedMesh();
    matrices = static_cast<Array<UnityEngine::Matrix4x4>*>(ArrayW<UnityEngine::Matrix4x4>(kPool).convert());
  });
}

UnityEngine::AudioSource* Source() {
  if (popSource) return popSource.ptr();
  auto go = UnityEngine::GameObject::New_ctor("PalSaberPop");
  UnityEngine::Object::DontDestroyOnLoad(go);
  auto a = go->AddComponent<UnityEngine::AudioSource*>();
  a->set_playOnAwake(false);
  a->set_spatialBlend(1);
  a->set_dopplerLevel(0);
  a->set_rolloffMode(UnityEngine::AudioRolloffMode::Logarithmic);
  a->set_minDistance(0.8f);
  a->set_maxDistance(10);
  a->set_priority(240);
  popSource = a;
  return a;
}

void PopSound(V3 at) {
  auto& config = getPluginConfig();
  float volume = std::min(1.0f, Voice::Slider(config.VoiceVolume.GetValue()));
  if (!config.VoiceSounds.GetValue() || volume <= 0.001f) return;
  Guard("Pop sound", [&] {
    if (!popClip) {
      auto wave = ConfettiSim::PopWave(kRate, 17);
      ArrayW<float> data(wave.size());
      std::copy(wave.begin(), wave.end(), data.begin());
      auto clip = UnityEngine::AudioClip::Create("PalSaberPop", (int)wave.size(), 1, kRate, false).unsafePtr();
      if (!clip) return;
      clip->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
      if (!clip->SetData(data, 0)) return UnityEngine::Object::Destroy(clip);
      popClip = clip;
    }
    auto s = Source();
    s->get_transform()->set_position(at);
    s->set_clip(popClip.ptr());
    s->set_volume(volume);
    s->set_pitch(Rng::Range(0.93f, 1.07f));
    s->Play();
  });
}

void ShowPopper(bool on) {
  if (on == popperShown || !popper) return;
  popperShown = on;
  popper->SetActive(on);
  if (!on) mouthKnown = false;
}
}

void Happened(Moment m) {
  static char const* const names[] = {"none", "player full combo", "companion fail", "companion clear", "companion full combo", "a joint full combo", "a duel tie", "a milestone"};
  static_assert(sizeof(names) / sizeof(names[0]) == (int)Moment::Milestone + 1, "a name for every Confetti::Moment");
  if (m == Moment::YourFC && !momentTaken && Now() - momentAt < 2 && (moment == Moment::JointFC || moment == Moment::DuelTie)) return;
  moment = m, momentAt = Now(), momentTaken = false;
  spent = false;
  if (m == Moment::HerFail || m == Moment::HerClear || m == Moment::HerFC) herLast = m, herAt = Now();
  if (m == Moment::JointFC) joint = Now();
  owed = m == Moment::HerFail ? 12 : m == Moment::HerClear || m == Moment::HerFC ? 40 : 0;
  Make();
}

Moment Waiting(float within) { return momentTaken || Now() - momentAt > within ? Moment::None : moment; }
Moment Take(float within) {
  Moment m = Waiting(within);
  momentTaken = true;
  return m;
}
void NotTogether() {
  if (!momentTaken && moment == Moment::JointFC) moment = Moment::None, momentTaken = true;
  if (joint > 0) ((void)0);
  joint = -100;
}
bool JointNow() { return Now() - joint < 40; }
Moment LastHers(float within) { return Now() - herAt <= within ? herLast : Moment::None; }

bool YoursOffered() { return offerUntil >= 0 && Now() < offerUntil; }
void OfferYours(float seconds) {
  Make();
  if (spent) return;
  if (Now() >= offerUntil && yourHand < 0)
    gripWas[0] = gripWas[1] = triggerWas[0] = triggerWas[1] = true;
  offerUntil = std::max(offerUntil, Now() + seconds);
}
bool YoursOut() { return yourHand >= 0; }

bool ClaimsHand(int h) { return (h == 0 || h == 1) && (yourHand == h || claims[h]); }
bool HoldsYours(int h) { return (h == 0 || h == 1) && yourHand == h; }
bool YourPopWaiting() { return yourPop; }
bool TakeYourPop(bool& atHer) {
  if (!yourPop) return false;
  yourPop = false, atHer = yourAtHer;
  return true;
}

void HoldPopper() {
  Make();
  holdUntil = Now() + 0.25f;
}

bool PopperMouth(V3& at, V3& dir) {
  if (!popperShown || !mouthKnown) return false;
  at = mouth, dir = mouthDir;
  return true;
}

namespace {
void Burst(V3 from, V3 aim) {
  pieces.erase(std::remove_if(pieces.begin(), pieces.end(), [](ConfettiSim::Piece const& p) { return !p.live; }), pieces.end());
  if ((int)pieces.size() + ConfettiSim::kPieces > kPool) pieces.erase(pieces.begin(), pieces.begin() + std::min((int)pieces.size(), ConfettiSim::kPieces));
  ConfettiSim::Burst(pieces, from, sub(aim, from), len(sub(aim, from)), kColors, seed++);
  poseAll = 2;
  Guard("Confetti colours", [] {
    for (int i = 0; i < (int)pieces.size() && i < (int)poolR.size(); i++)
      if (poolR[i]) poolR[i]->set_sharedMaterial(materials[pieces[i].color].ptr());
  });
}
}

void Pop(V3 aim, bool more) {
  Make();
  V3 from = mouthKnown ? mouth : add(aim, v3(0, -0.8f, -1.2f));
  float reach = len(sub(aim, from));
  Burst(from, aim);
  if (more) Burst(from, add(aim, v3(0.25f, 0.15f, 0)));
  PopSound(from);
}

bool Falling() {
  for (auto& p : pieces)
    if (p.live && p.landed < 0) return true;
  return false;
}

void Clear() {
  if (owed > 0 && Now() - momentAt > 10) owed = 0;
  if (pieces.empty() && !popperShown && holdUntil < 0 && yourHand < 0 && offerUntil < 0) return;
  pieces.clear();
  holdUntil = offerUntil = -1, yourHand = -1;
  Guard("Confetti clear player", [] {
    if (yours && yours->get_activeSelf()) yours->SetActive(false);
  });
  Guard("Confetti clear", [] {
    for (int i = 0; i < (int)pool.size(); i++)
      if (pool[i] && poolOn[i]) pool[i]->SetActive(false), poolOn[i] = 0;
    ShowPopper(false);
  });
}

namespace {
void PopBoth(V3 herHead) {
  auto cam = UnityEngine::Camera::get_main();
  if (!cam) return WARN("Confetti: no camera");
  V3 you = cam->get_transform()->get_position(), up = v3(0, 0.55f, 0);
  V3 hers = add(herHead, v3(0, -0.3f, 0)), yoursAt = add(you, v3(0, -0.4f, 0));
  pieces.clear();
  Burst(hers, add(you, up)), PopSound(hers);
  Burst(yoursAt, add(herHead, up)), PopSound(yoursAt);
}

void UpdateYours(V3 herHead, float dt) {
  float now = Now();
  if (owed > 0) {
    OfferYours(std::exchange(owed, 0.0f));
  }
  bool offered = now < offerUntil;
  claims[0] = claims[1] = false;
  if (!offered && yourHand < 0) {
    if (offerUntil >= 0) {
      if (yours && yours->get_activeSelf()) yours->SetActive(false);
      offerUntil = -1;
    }
    return;
  }
  V3 head, fwd;
  Photos::YourHead(head, fwd);
  PlayerHands::Update();
  for (int h : {0, 1}) {
    auto c = PlayerHands::Get(h);
    if (!c) continue;
    auto t = c->get_transform();
    V3 at = t->get_position();
    V3 vel = dt > 0 ? mul(sub(at, handWas[h]), 1 / dt) : v3(0, 0, 0);
    handWas[h] = at;
    bool grip = PlayerInput::Grip(h);
    bool trig = PlayerInput::Trigger(h);
    bool gripNew = grip && !gripWas[h], trigNew = trig && !triggerWas[h];
    gripWas[h] = grip, triggerWas[h] = trig;
    V3 aim = norm(t->get_forward());
    if (yourHand < 0) {
      bool hip = at.y < head.y - 0.55f && len(flat(sub(at, head))) < 0.45f;
      claims[h] = hip && offered && !spent && now > noDrawUntil;
      if (offered && gripNew && hip && now > noDrawUntil) {
        yourHand = h;
        HandHaptics::Tap(h, true);
        if (yours) yours->SetActive(true);
      }
      continue;
    }
    if (h != yourHand) continue;
    if (yours) {
      auto pt = yours->get_transform();
      pt->set_position(add(at, mul(aim, 0.02f)));
      pt->set_rotation(qmul(Q(t->get_rotation()), Q::AngleAxis(90, v3(1, 0, 0))));
    }
    if (yourGoneAt >= 0) {
      if (now - yourGoneAt > 0.6f) {
        if (yours) yours->SetActive(false);
        yourHand = -1, yourGoneAt = -1, noDrawUntil = now + 0.8f;
      }
      continue;
    }
    if (!grip) {
      if (yours) yours->SetActive(false);
      yourHand = -1;
      continue;
    }
    bool flick = dot(vel, aim) > 2.2f;
    if (trigNew || flick) {
      V3 mouthAt = add(at, mul(aim, 0.14f));
      V3 toHer = sub(herHead, mouthAt);
      float d = len(toHer);
      yourAtHer = d < 4.5f && d > 0.05f && dot(norm(toHer), aim) > std::cos(32 * PI / 180);
      yourPop = true, yourGoneAt = now, spent = true, offerUntil = -1;
      Burst(mouthAt, add(mouthAt, mul(aim, std::clamp(d, 0.8f, 2.2f))));
      PopSound(mouthAt);
      HandHaptics::Tap(h, true);
    }
  }
  if (!offered && yourHand < 0) offerUntil = -1;
}
}

void LateUpdate(Body& body, float floorY, bool handsBusy, V3 herHead, float dt) {
  Guard("Confetti player", [&] { UpdateYours(herHead, dt); });
  Guard("Confetti", [&] {
    V3 wrist;
    Q f;
    float palm = 0;
    bool hold = Now() < holdUntil && !handsBusy && body.HandFrame(true, wrist, f, palm);
    ShowPopper(hold);
    if (hold && popper) {
      body.HandShape(true, Rps::Rock, 1);
      V3 dir = norm(rot(f, v3(0, 0.55f, 0.84f)));
      V3 grip = add(wrist, rot(f, v3(-0.03f, 0.0f, palm * 0.75f)));
      auto t = popper->get_transform();
      t->set_position(sub(grip, mul(dir, 0.03f)));
      V3 across = norm(rot(f, v3(1, 0, 0)));
      t->set_rotation(qmul(Q::LookRotation(dir, across), Q::AngleAxis(90, v3(1, 0, 0))));
      mouth = add(grip, mul(dir, 0.10f)), mouthDir = dir, mouthKnown = true;
    }
    if (pieces.empty()) return;
    bool any = ConfettiSim::Step(pieces, floorY, std::min(dt, 0.05f));
    auto turn = [](ConfettiSim::Piece const& p) {
      return p.landed >= 0 ? qmul(Q::AngleAxis(90, v3(1, 0, 0)), Q::AngleAxis(p.angle, v3(0, 0, 1))) : Q::AngleAxis(p.angle, p.spinAxis);
    };
    if (look == Look::Batch && batchDrawing) {
      look = Look::Objects, poseAll = 2, batchDrawing = false;
      WARN("Confetti: batch rendering failed: single objects used");
    }
    if (look == Look::Batch && cube && matrices) {
      batchDrawing = true;
      for (int i = 0; i < (int)pool.size(); i++)
        if (poolOn[i] && pool[i]) pool[i]->SetActive(false), poolOn[i] = 0;
      ArrayW<UnityEngine::Matrix4x4> list(matrices.ptr());
      for (int c = 0; c < kColors; c++) {
        int n = 0;
        for (auto const& p : pieces) {
          if (!p.live || p.color != c || n >= kPool) continue;
          float s = p.size * p.Scale();
          if (s > 0) list[n++] = UnityEngine::Matrix4x4::TRS(p.at, turn(p), v3(s, s * 0.6f, 0.0015f));
        }
        if (n && materials[c])
          UnityEngine::Graphics::DrawMeshInstanced(cube.ptr(), 0, materials[c].ptr(), list, n, nullptr, UnityEngine::Rendering::ShadowCastingMode::Off, false, 0);
      }
      batchDrawing = false;
      if (!any) pieces.clear();
      return;
    }
    bool all = poseAll > 0;
    if (poseAll > 0) poseAll--;
    for (int i = 0; i < (int)pool.size(); i++) {
      auto& g = pool[i];
      if (!g || !poolT[i]) continue;
      if (i >= (int)pieces.size() || !pieces[i].live) {
        if (poolOn[i]) g->SetActive(false), poolOn[i] = 0;
        continue;
      }
      auto& p = pieces[i];
      float lying = p.landed >= 0 ? p.age - p.landed : -1;
      if (!all && poolOn[i] && lying > 0.1f && lying < ConfettiSim::kOnFloor) continue;
      float s = p.size * p.Scale();
      auto t = poolT[i].ptr();
      t->SetPositionAndRotation(p.at, turn(p));
      t->set_localScale(v3(s, s * 0.6f, 0.0015f));
      if (!poolOn[i]) g->SetActive(true), poolOn[i] = 1;
    }
    if (!any) pieces.clear();
  });
}
}
