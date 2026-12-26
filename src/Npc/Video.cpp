#include "Core/Paths.hpp"
#include "Npc/Video.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "Config.hpp"
#include "Core/Song.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/Photos.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/SoftSounds.hpp"
#include "Npc/StickMan.hpp"
#include "UnityEngine/Animator.hpp"
#include "UnityEngine/Behaviour.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/CameraClearFlags.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/RenderTexture.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/SkinnedMeshRenderer.hpp"
#include "UnityEngine/StereoTargetEyeMask.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/Vector2.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Video {
using namespace M;
using UnityEngine::GameObject;
using UnityEngine::Material;
using UnityEngine::Transform;
using Clock = std::chrono::steady_clock;

namespace {
constexpr float kScreenW = 0.0630f, kScreenH = 0.1380f, kFace = 0.0048f;
constexpr int kW = 256, kH = 384;
constexpr float kFilmH = kScreenW * kH / kW;
constexpr float kStep = 1.0f / VideoClip::kRate;
const V3 kAway{0, -400, 0};
constexpr int kNotes = 24, kBombs = 8, kWalls = 6;

ClipStore* store = nullptr;
float Ms(Clock::time_point since) { return std::chrono::duration<float, std::milli>(Clock::now() - since).count(); }
V3 P(VideoClip::Pose const& p) { return v3(p.p[0], p.p[1], p.p[2]); }
Q R(VideoClip::Pose const& p) { return Q(p.q[0], p.q[1], p.q[2], p.q[3]); }
VideoClip::Pose Of(V3 at, Q q) { return {{at.x, at.y, at.z}, {q.x, q.y, q.z, q.w}}; }

bool want = false, filming = false, selfie = false;
VideoClip::Clip rec;
Clock::time_point recStart, lastFrame;
float nextSample = 0;
V3 camDir{0, 0, 1};
V3 phoneAt{0, 0, 0};
bool phoneThere = false;
std::vector<SafePtrUnity<Transform>> recBones;
std::vector<SafePtrUnity<UnityEngine::SkinnedMeshRenderer>> recSmrs;
double sampleUs = 0, sampleMax = 0, frameSum = 0, frameMax = 0;
int samples = 0, frames = 0;

V3 YourMiddle(V3 head, float floorY) {
  float tall = std::max(0.8f, head.y - floorY);
  return v3(head.x, floorY + 0.54f * tall, head.z);
}

bool Hand(int h, V3& at, Q& turn) {
  auto c = PlayerHands::Get(h);
  if (!c) return false;
  auto t = c->get_transform();
  at = t->get_position(), turn = t->get_rotation();
  return true;
}

void Begin(Body& body, float floorY) {
  want = false;
  rec = {};
  recBones.clear(), recSmrs.clear();
  auto s = Song::Current();
  rec.character = getPluginConfig().Character.GetValue();
  rec.floorY = floorY;
  rec.njs = s.njs > 1 ? s.njs : 16;
  rec.lead = Song::NoteLeadTime();
  std::vector<Song::NoteInfo> ns;
  float t0 = s.time - 0.5f, t1 = s.time + VideoClip::kLongest + rec.lead + 1;
  Song::NotesBetween(t0, t1, -1, ns);
  for (auto& n : ns) {
    if (rec.notes.size() >= VideoClip::kMaxNotes) break;
    auto p = Song::NoteCutPosition(n);
    rec.notes.push_back({n.time, p.x, p.y, p.z, (uint8_t)std::clamp(n.color, 0, 1), (uint8_t)std::clamp(n.cutDirection, 0, 8), 0});
  }
  Song::BombsBetween(t0, t1, ns);
  for (auto& n : ns) {
    if (rec.notes.size() >= VideoClip::kMaxNotes) break;
    auto p = Song::NoteCutPosition(n);
    rec.notes.push_back({n.time, p.x, p.y, p.z, 0, 8, 1});
  }
  if (auto model = body.Model()) {
    if (auto anim = model->GetComponentInChildren<UnityEngine::Animator*>()) {
      for (int id = 0; id < VideoClip::kMaxBones; id++)
        if (auto b = anim->GetBoneTransform(UnityEngine::HumanBodyBones(id))) rec.boneIds.push_back((uint8_t)id), recBones.emplace_back(b.ptr());
    }
    int shapes = 0;
    for (auto smr : model->GetComponentsInChildren<UnityEngine::SkinnedMeshRenderer*>(true)) {
      if (rec.shapeSets.size() >= VideoClip::kMaxMeshes) break;
      auto mesh = smr->get_sharedMesh();
      int n = mesh ? mesh->get_blendShapeCount() : 0;
      if (shapes + n > VideoClip::kMaxShapes) n = 0;
      shapes += n;
      rec.shapeSets.push_back((uint16_t)n);
      recSmrs.emplace_back(smr);
    }
    rec.herScale = model->get_transform()->get_lossyScale().x;
  }
  filming = true;
  recStart = lastFrame = Clock::now();
  nextSample = 0;
  sampleUs = sampleMax = frameSum = frameMax = 0;
  samples = frames = 0;
  camDir = v3(0, 0, 1);
}

void Sample(Body& body, Transform* phone, float floorY, float t, float dt) {
  auto started = Clock::now();
  VideoClip::Frame f;
  f.t = t;
  f.song = Song::Current().time;
  V3 head, fwd;
  Photos::YourHead(head, fwd);
  f.head = Of(head, look(fwd));
  for (int h : {0, 1}) {
    V3 at;
    Q q;
    if (Hand(h, at, q)) f.hand[h] = Of(at, q), f.flags |= h ? VideoClip::kRight : VideoClip::kLeft;
  }
  V3 face = add(head, v3(0, 0.1f, 0));
  if (auto hp = body.HeadPivot()) {
    face = add(hp->get_position(), v3(0, 0.05f, 0));
    f.herHead = Of(hp->get_position(), hp->get_rotation());
  }
  for (int h : {0, 1}) {
    V3 at;
    if (body.HandPosition(h == 1, at)) f.herHand[h][0] = at.x, f.herHand[h][1] = at.y, f.herHand[h][2] = at.z;
  }
  auto model = body.Model();
  bool all = model && std::all_of(recBones.begin(), recBones.end(), [](auto& b) { return (bool)b; });
  if (all) {
    auto mt = model->get_transform();
    f.her = Of(mt->get_position(), mt->get_rotation());
    f.flags |= VideoClip::kHer;
    for (size_t i = 0; i < recBones.size(); i++) {
      Q q = recBones[i]->get_localRotation();
      for (float v : {q.x, q.y, q.z, q.w}) rec.bones.push_back(VideoClip::Pack(v));
      if (rec.boneIds[i] == 0) {
        V3 h = recBones[i]->get_localPosition();
        f.hips[0] = h.x, f.hips[1] = h.y, f.hips[2] = h.z;
      }
    }
    for (size_t i = 0; i < recSmrs.size(); i++) {
      auto smr = recSmrs[i] ? recSmrs[i].ptr() : nullptr;
      for (int k = 0; k < rec.shapeSets[i]; k++)
        rec.shapes.push_back(smr ? (uint8_t)std::clamp((int)std::lround(smr->GetBlendShapeWeight(k) * 2), 0, 255) : 0);
    }
  } else {
    for (size_t i = 0; i < rec.boneIds.size(); i++)
      for (int16_t v : {0, 0, 0, 32767}) rec.bones.push_back(v);
    rec.shapes.insert(rec.shapes.end(), rec.ShapeCount(), 0);
  }
  Q pr = phone->get_rotation();
  V3 up = rot(pr, v3(0, 1, 0)), out = rot(pr, v3(0, 0, 1)), lens = add(phone->get_position(), mul(up, 0.052f));
  V3 from, aim;
  float fov;
  if (selfie) {
    from = add(lens, mul(out, 0.02f));
    aim = lerp(face, head, 0.4f);
    fov = 78;
    f.flags |= VideoClip::kSelfie;
  } else {
    from = add(lens, mul(out, -0.03f));
    aim = YourMiddle(head, floorY);
    float dist = std::max(0.5f, len(sub(aim, from))), tall = std::max(0.8f, head.y - floorY);
    fov = std::clamp(2 * std::atan(0.62f * tall / dist) * RAD, 40.0f, 75.0f);
  }
  V3 dir = norm(sub(aim, from));
  bool switched = t > 0 && ((rec.frames.empty() ? 0 : rec.frames.back().flags) & VideoClip::kSelfie) != (f.flags & VideoClip::kSelfie);
  camDir = t <= 0 || switched ? dir : norm(lerp(camDir, dir, damp(7, dt)));
  float wobble = 1.2f * std::sin(t * 1.7f) + 0.6f * std::sin(t * 4.1f);
  f.cam = Of(from, qmul(look(camDir), euler(0.5f * std::sin(t * 2.3f), 0, wobble)));
  f.fov = fov;
  rec.frames.push_back(f);
  double us = std::chrono::duration<double, std::micro>(Clock::now() - started).count();
  sampleUs += us, sampleMax = std::max(sampleMax, us), samples++;
}

void Finish(char const* why) {
  if (!filming) return;
  filming = want = false;
  recBones.clear(), recSmrs.clear();
  if (std::exchange(phoneThere, false)) SoftSounds::RecordStop(phoneAt);
  float length = rec.Length();
  if (length < VideoClip::kShortest) return ((void)0);
  size_t raw = rec.frames.size() * sizeof(VideoClip::Frame) + rec.bones.size() * 2 + rec.shapes.size();
  int id = Store().Add(std::move(rec));
  rec = {};
}

struct Figure {
  SafePtrUnity<GameObject> limbs[StickMan::kLimbs], dots[StickMan::kDots];
};
SafePtrUnity<GameObject> set, herRoot, her;
SafePtrUnity<GameObject> sabers[2], notes[kNotes], arrows[kNotes], dotsOn[kNotes], bombs[kBombs], walls[kWalls];
Figure you, standIn;
SafePtrUnity<UnityEngine::Camera> cam;
SafePtrUnity<UnityEngine::RenderTexture> film;
SafePtrUnity<Material> noteMat[2];
int noteColor[kNotes] = {};
int layer = -1;

GameObject* Piece(UnityEngine::PrimitiveType type, Transform* parent, Material* m) {
  auto go = GameObject::CreatePrimitive(type);
  if (auto c = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(c);
  go->set_name("PalSaberFilm");
  go->get_transform()->SetParent(parent, false);
  if (layer >= 0) go->set_layer(layer);
  if (m) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(m);
  return go;
}
Material* Tint(Material* like, UnityEngine::Color c, bool outline = false) {
  auto n = Material::New_ctor(like);
  n->set_color(c);
  if (n->HasProperty("_OutlineWidth")) n->SetFloat("_OutlineWidth", outline ? 0.006f : 0.0f);
  if (n->HasProperty("_Ambient")) n->SetFloat("_Ambient", 0.6f);
  UnityEngine::Object::DontDestroyOnLoad(n);
  return n;
}
void MakeFigure(Figure& fig, Transform* parent, Material* light, Material* dark) {
  for (auto& l : fig.limbs) l = Piece(UnityEngine::PrimitiveType::Cylinder, parent, light);
  auto kinds = StickMan::Make({}).dots;
  for (size_t i = 0; i < kinds.size() && i < StickMan::kDots; i++) fig.dots[i] = Piece(UnityEngine::PrimitiveType::Sphere, parent, kinds[i].dark ? dark : light);
}
void PoseFigure(Figure& fig, StickMan::Input const& in, bool on) {
  auto f = StickMan::Make(in);
  for (size_t i = 0; i < StickMan::kLimbs; i++) {
    if (!fig.limbs[i]) continue;
    fig.limbs[i]->SetActive(on && i < f.limbs.size());
    if (!on || i >= f.limbs.size()) continue;
    auto& l = f.limbs[i];
    V3 d = sub(l.to, l.from);
    auto t = fig.limbs[i]->get_transform();
    t->set_localPosition(lerp(l.from, l.to, 0.5f));
    t->set_localRotation(len(d) > 1e-3f ? Q::FromToRotation(v3(0, 1, 0), d) : euler(0, 0, 0));
    t->set_localScale(v3(2 * l.radius, 0.5f * len(d), 2 * l.radius));
  }
  for (size_t i = 0; i < StickMan::kDots; i++) {
    if (!fig.dots[i]) continue;
    fig.dots[i]->SetActive(on && i < f.dots.size());
    if (!on || i >= f.dots.size()) continue;
    auto t = fig.dots[i]->get_transform();
    t->set_localPosition(f.dots[i].at);
    t->set_localScale(mul(v3(1, 1, 1), 2 * f.dots[i].radius));
  }
}

void PickLayer() {
  if (layer != -1) return;
  layer = -2;
  auto main = UnityEngine::Camera::get_main();
  int mask = main ? main->get_cullingMask() : -1;
  for (int l = 31; l >= 8; l--)
    if (!(mask & (1 << l))) {
      layer = l;
      break;
    }
}

SafePtrUnity<Material> later[3];
void MakeSet(Material* toon) {
  if (set) return;
  PickLayer();
  auto started = Clock::now();
  auto root = GameObject::New_ctor("PalSaberFilmSet");
  UnityEngine::Object::DontDestroyOnLoad(root);
  root->SetActive(false);
  root->get_transform()->set_position(kAway);
  set = root;
  auto t = root->get_transform();
  auto floor = Tint(toon, {0.07f, 0.07f, 0.11f, 0}), stage = Tint(toon, {0.14f, 0.13f, 0.20f, 0});
  auto red = Tint(toon, {0.85f, 0.12f, 0.14f, 0}), blue = Tint(toon, {0.14f, 0.45f, 0.95f, 0});
  auto white = Tint(toon, {0.97f, 0.97f, 0.99f, 0}), dark = Tint(toon, {0.10f, 0.09f, 0.13f, 0});
  auto light = Tint(toon, {0.96f, 0.96f, 0.98f, 0}, true), pink = Tint(toon, {1.0f, 0.62f, 0.78f, 0}, true);
  auto bomb = Tint(toon, {0.16f, 0.16f, 0.18f, 0}), wall = Tint(toon, {0.55f, 0.13f, 0.22f, 0});
  noteMat[0] = red, noteMat[1] = blue;
  auto quad = [&](Material* m, V3 at, V3 size) {
    auto q = Piece(UnityEngine::PrimitiveType::Cube, t, m);
    q->get_transform()->set_localPosition(at);
    q->get_transform()->set_localScale(size);
  };
  quad(floor, v3(0, -0.06f, 12), v3(14, 0.1f, 44));
  quad(stage, v3(0, -0.005f, 0), v3(3.2f, 0.01f, 2.2f));
  quad(red, v3(-1.3f, 0, 15), v3(0.05f, 0.02f, 34));
  quad(blue, v3(1.3f, 0, 15), v3(0.05f, 0.02f, 34));
  MakeFigure(you, t, light, dark);
  MakeFigure(standIn, t, pink, dark);
  for (int h : {0, 1}) sabers[h] = Piece(UnityEngine::PrimitiveType::Cylinder, t, h ? blue : red);
  later[0] = white, later[1] = bomb, later[2] = wall;
}
void FinishSet() {
  if (!set || cam) return;
  auto started = Clock::now();
  auto t = set->get_transform();
  auto red = noteMat[0].ptr(), white = later[0].ptr(), bomb = later[1].ptr(), wall = later[2].ptr();
  for (int i = 0; i < kNotes; i++) {
    notes[i] = Piece(UnityEngine::PrimitiveType::Cube, t, red);
    auto nt = notes[i]->get_transform();
    nt->set_localScale(v3(0.45f, 0.45f, 0.45f));
    arrows[i] = Piece(UnityEngine::PrimitiveType::Cube, nt, white);
    arrows[i]->get_transform()->set_localPosition(v3(0, -0.27f, -0.51f));
    arrows[i]->get_transform()->set_localScale(v3(0.62f, 0.15f, 0.04f));
    dotsOn[i] = Piece(UnityEngine::PrimitiveType::Sphere, nt, white);
    dotsOn[i]->get_transform()->set_localPosition(v3(0, 0, -0.5f));
    dotsOn[i]->get_transform()->set_localScale(v3(0.26f, 0.26f, 0.06f));
  }
  for (auto& b : bombs) {
    b = Piece(UnityEngine::PrimitiveType::Sphere, t, bomb);
    b->get_transform()->set_localScale(v3(0.4f, 0.4f, 0.4f));
  }
  for (auto& w : walls) w = Piece(UnityEngine::PrimitiveType::Cube, t, wall);
  auto hr = GameObject::New_ctor("PalSaberFilmHer");
  hr->get_transform()->SetParent(t, false);
  if (layer >= 0) hr->set_layer(layer);
  hr->SetActive(false);
  herRoot = hr;

  auto rt = UnityEngine::RenderTexture::New_ctor(kW, kH, 24);
  rt->set_antiAliasing(2);
  rt->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  film = rt;
  auto go = GameObject::New_ctor("PalSaberFilmCamera");
  UnityEngine::Object::DontDestroyOnLoad(go);
  auto c = go->AddComponent<UnityEngine::Camera*>();
  c->set_enabled(false);
  c->set_stereoTargetEye(UnityEngine::StereoTargetEyeMask::None);
  c->set_clearFlags(UnityEngine::CameraClearFlags::SolidColor);
  c->set_backgroundColor({0.02f, 0.02f, 0.05f, 1});
  c->set_nearClipPlane(0.03f);
  c->set_farClipPlane(60);
  c->set_cullingMask(layer >= 0 ? 1 << layer : -1);
  cam = c;
}

std::vector<SafePtrUnity<Transform>> herBones;
std::vector<SafePtrUnity<UnityEngine::SkinnedMeshRenderer>> herSmrs;
std::vector<uint8_t> herShapesNow;
bool herShapes = false;

void DropHer() {
  if (her) UnityEngine::Object::Destroy(her.ptr());
  her = nullptr;
  herBones.clear(), herSmrs.clear(), herShapesNow.clear();
  herShapes = false;
}

void CloneHer(Body& body, VideoClip::Clip const& clip) {
  DropHer();
  auto model = body.Model();
  if (!model || !herRoot || clip.boneIds.empty()) return;
  if (clip.character != getPluginConfig().Character.GetValue()) return ((void)0);
  auto anim = model->GetComponentInChildren<UnityEngine::Animator*>();
  if (!anim) return;
  auto started = Clock::now();
  GameObject* copy = UnityEngine::Object::Instantiate(model, herRoot->get_transform(), false);
  her = copy;
  for (auto b : copy->GetComponentsInChildren<UnityEngine::Behaviour*>(true)) UnityEngine::Object::DestroyImmediate(b);
  for (auto c : copy->GetComponentsInChildren<UnityEngine::Collider*>(true)) UnityEngine::Object::DestroyImmediate(c);
  if (layer >= 0)
    for (auto t : copy->GetComponentsInChildren<Transform*>(true)) t->get_gameObject()->set_layer(layer);
  auto mroot = model->get_transform();
  auto croot = copy->get_transform();
  int found = 0;
  for (auto id : clip.boneIds) {
    Transform* c = nullptr;
    if (auto b = anim->GetBoneTransform(UnityEngine::HumanBodyBones((int)id))) {
      std::vector<int> path;
      Transform* t = b.ptr();
      while (t && t != mroot.ptr()) path.push_back(t->GetSiblingIndex()), t = t->get_parent().ptr();
      if (t) {
        c = croot.ptr();
        for (auto it = path.rbegin(); c && it != path.rend(); ++it) c = *it < c->get_childCount() ? c->GetChild(*it).ptr() : nullptr;
      }
    }
    if (c) found++;
    herBones.emplace_back(c);
  }
  auto smrs = copy->GetComponentsInChildren<UnityEngine::SkinnedMeshRenderer*>(true);
  herShapes = smrs.size() == clip.shapeSets.size();
  for (size_t i = 0; herShapes && i < smrs.size(); i++) {
    auto mesh = smrs[i]->get_sharedMesh();
    int n = mesh ? mesh->get_blendShapeCount() : 0;
    if (clip.shapeSets[i] && n != clip.shapeSets[i]) herShapes = false;
    smrs[i]->set_updateWhenOffscreen(true);
    herSmrs.emplace_back(smrs[i]);
  }
  herShapesNow.assign(clip.ShapeCount(), 255);
}

SafePtrUnity<GameObject> backing, picture, progress, recBack, recFront;
SafePtrUnity<Material> backingMat, pictureMat;
std::vector<SafePtrUnity<Material>> screenMats;
SafePtrUnity<Transform> screenOn;
bool filmOnScreen = false;

void MakeScreen(Transform* phone) {
  if (screenOn && screenOn.ptr() == phone && backing) return;
  for (auto* g : {&backing, &picture, &progress, &recBack, &recFront})
    if (*g) UnityEngine::Object::Destroy(g->ptr()), *g = nullptr;
  for (auto& m : screenMats)
    if (m) UnityEngine::Object::Destroy(m.ptr());
  screenMats.clear();
  auto mats = phone->GetComponent<UnityEngine::Renderer*>()->get_sharedMaterials();
  if (mats.size() < 2) return;
  auto white = UnityEngine::Texture2D::get_whiteTexture();
  auto flatMat = [&](UnityEngine::Color c) -> Material* {
    auto m = Material::New_ctor(mats[1]);
    m->set_mainTexture(white.ptr());
    m->set_mainTextureScale({1, 1}), m->set_mainTextureOffset({0, 0});
    m->set_color(c);
    UnityEngine::Object::DontDestroyOnLoad(m);
    screenMats.emplace_back(m);
    return m;
  };
  auto quad = [&](Material* m, V3 at, bool front, V3 size) -> GameObject* {
    GameObject* q = GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Quad);
    if (auto c = q->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(c);
    q->set_name("PalSaberFilmScreen");
    auto t = q->get_transform();
    t->SetParent(phone, false);
    t->set_localPosition(at);
    t->set_localRotation(front ? euler(0, 180, 0) : euler(0, 0, 0));
    t->set_localScale(size);
    q->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(m);
    q->SetActive(false);
    return q;
  };
  backingMat = flatMat({0.02f, 0.02f, 0.03f, 0});
  backing = quad(backingMat.ptr(), v3(0, 0, kFace + 0.0020f), true, v3(kScreenW, kScreenH, 1));
  auto pm = Material::New_ctor(mats[1]);
  pm->set_mainTextureScale({1, 1}), pm->set_mainTextureOffset({0, 0});
  pm->set_color({1, 1, 1, 0});
  UnityEngine::Object::DontDestroyOnLoad(pm);
  screenMats.emplace_back(pm);
  pictureMat = pm;
  picture = quad(pm, v3(0, 0, kFace + 0.0024f), true, v3(kScreenW, kFilmH, 1));
  auto red = flatMat({1.0f, 0.12f, 0.10f, 0});
  progress = quad(red, v3(0, -kFilmH / 2 + 0.0012f, kFace + 0.0028f), true, v3(kScreenW, 0.0024f, 1));
  recFront = quad(red, v3(0.022f, kScreenH / 2 - 0.012f, kFace + 0.0028f), true, v3(0.0055f, 0.0055f, 1));
  recBack = quad(red, v3(0.012f, kScreenH / 2 - 0.010f, -kFace - 0.0010f), false, v3(0.006f, 0.006f, 1));
  screenOn = phone;
  filmOnScreen = false;
}
void Active(SafePtrUnity<GameObject>& g, bool on) {
  if (g && g->get_activeSelf() != on) g->SetActive(on);
}

VideoClip::Clip clip;
int playing = 0, asked = 0, loops = 0;
int prep = 0;
bool uncounted = false;
int release = 0;
float releaseWait = 0;
float playT = 0, drawAcc = 0, markT = 0;
Mark mark = Mark::None;
double drawSum = 0, drawMax = 0, playFrameMax = 0;
int draws = 0;

void LogPlayCost(char const* when) {
  if (!draws) return;
  drawSum = drawMax = playFrameMax = 0, draws = 0;
}

float NoteAngle(int dir) {
  static constexpr float a[9] = {180, 0, -90, 90, -135, 135, -45, 45, 0};
  return a[std::clamp(dir, 0, 8)];
}

void Draw(int i) {
  auto& f = clip.frames[i];
  bool self = f.flags & VideoClip::kSelfie;
  StickMan::Input in;
  in.head = P(f.head), in.forward = rot(R(f.head), v3(0, 0, 1)), in.floorY = clip.floorY;
  for (int h : {0, 1}) {
    in.hand[h] = f.flags & (h ? VideoClip::kRight : VideoClip::kLeft);
    in.handAt[h] = P(f.hand[h]);
    Active(sabers[h], in.hand[h]);
    if (!in.hand[h] || !sabers[h]) continue;
    V3 along = rot(R(f.hand[h]), v3(0, 0, 1));
    auto t = sabers[h]->get_transform();
    t->set_localPosition(add(in.handAt[h], mul(along, 0.55f)));
    t->set_localRotation(Q::FromToRotation(v3(0, 1, 0), along));
    t->set_localScale(v3(0.03f, 0.5f, 0.03f));
  }
  PoseFigure(you, in, true);
  int n = 0, b = 0, w = 0;
  for (auto& x : clip.notes) {
    float ahead = x.time - f.song;
    if (ahead < -0.03f || ahead > clip.lead) continue;
    float z = x.z + ahead * clip.njs, y = x.y - std::min(0.5f, 1.6f * ahead * ahead);
    if (x.bomb) {
      if (b >= kBombs || !bombs[b]) continue;
      bombs[b]->get_transform()->set_localPosition(v3(x.x, y, z));
      Active(bombs[b++], true);
      continue;
    }
    if (n >= kNotes || !notes[n]) continue;
    auto t = notes[n]->get_transform();
    t->SetLocalPositionAndRotation(v3(x.x, y, z), euler(0, 0, NoteAngle(x.dir)));
    if (noteColor[n] != x.color) noteColor[n] = x.color, notes[n]->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(noteMat[x.color].ptr());
    Active(arrows[n], x.dir != 8);
    Active(dotsOn[n], x.dir == 8);
    Active(notes[n++], true);
  }
  for (auto& x : clip.walls) {
    float z0 = x.z + (x.time - f.song) * clip.njs, z1 = z0 + x.duration * clip.njs;
    if (z1 < x.z - 1.5f || z0 > clip.lead * clip.njs + x.z || w >= kWalls || !walls[w]) continue;
    z0 = std::max(z0, x.z - 1.5f);
    auto t = walls[w]->get_transform();
    t->set_localPosition(v3(x.x, x.y + x.height / 2, (z0 + z1) / 2));
    t->set_localScale(v3(x.width, x.height, std::max(0.05f, z1 - z0)));
    Active(walls[w++], true);
  }
  for (; n < kNotes; n++) Active(notes[n], false);
  for (; b < kBombs; b++) Active(bombs[b], false);
  for (; w < kWalls; w++) Active(walls[w], false);
  bool copy = self && her && (f.flags & VideoClip::kHer);
  Active(herRoot, copy);
  if (copy) {
    auto ht = her->get_transform();
    ht->SetLocalPositionAndRotation(P(f.her), R(f.her));
    ht->set_localScale(mul(v3(1, 1, 1), clip.herScale));
    size_t nb = clip.boneIds.size();
    for (size_t k = 0; k < herBones.size() && k < nb; k++) {
      if (!herBones[k]) continue;
      auto q = &clip.bones[((size_t)i * nb + k) * 4];
      herBones[k]->set_localRotation(Q(VideoClip::Unpack(q[0]), VideoClip::Unpack(q[1]), VideoClip::Unpack(q[2]), VideoClip::Unpack(q[3])));
      if (clip.boneIds[k] == 0) herBones[k]->set_localPosition(v3(f.hips[0], f.hips[1], f.hips[2]));
    }
    if (herShapes) {
      size_t ns = clip.ShapeCount(), at = 0;
      for (size_t s = 0; s < herSmrs.size(); s++)
        for (int k = 0; k < clip.shapeSets[s]; k++, at++) {
          uint8_t v = clip.shapes[(size_t)i * ns + at];
          if (herShapesNow[at] == v || !herSmrs[s]) continue;
          herShapesNow[at] = v;
          herSmrs[s]->SetBlendShapeWeight(k, v * 0.5f);
        }
    }
  }
  StickMan::Input si;
  si.head = P(f.herHead), si.forward = rot(R(f.herHead), v3(0, 0, 1)), si.floorY = clip.floorY;
  for (int h : {0, 1}) si.hand[h] = true, si.handAt[h] = v3(f.herHand[h][0], f.herHand[h][1], f.herHand[h][2]);
  PoseFigure(standIn, si, self && !copy);
  auto ct = cam->get_transform();
  ct->SetPositionAndRotation(add(P(f.cam), kAway), R(f.cam));
  cam->set_fieldOfView(f.fov);
  struct Off {
    ~Off() {
      try {
        if (layer < 0 && set) set->SetActive(false);
        if (cam) cam->set_targetTexture(nullptr);
      } catch (...) {
      }
    }
  } off;
  if (!set->get_activeSelf()) set->SetActive(true);
  cam->set_targetTexture(film.ptr());
  cam->Render();
}

void StepPlay(Body& body, Transform* phone, float dt, float frameMs) {
  if (prep == 0) return CloneHer(body, clip), void(prep = 1);
  if (prep == 1) {
    auto started = Clock::now();
    int warm = 0;
    for (int k = 0; k < (int)clip.frames.size() && !warm; k++)
      if (clip.frames[k].flags & VideoClip::kSelfie) warm = k;
    Draw(warm);
    prep = 2, playT = drawAcc = 0, uncounted = true;
    return;
  }
  if (std::exchange(uncounted, false)) frameMs = 0;
  playFrameMax = std::max<double>(playFrameMax, frameMs);
  playT += dt;
  markT += dt;
  float length = clip.Length();
  if (playT > length + 0.8f) {
    playT = 0, loops++;
    LogPlayCost(fmt::format("loop {}", loops).c_str());
  }
  int i = clip.At(std::min(playT, length));
  bool black = playT > length || i < 0;
  if (!black && i > 3) black = (clip.frames[i].flags ^ clip.frames[i - 3].flags) & VideoClip::kSelfie;
  if (!black && (drawAcc += dt) >= kStep) {
    drawAcc = std::min(drawAcc - kStep, kStep);
    auto started = Clock::now();
    Draw(i);
    double ms = Ms(started);
    drawSum += ms, drawMax = std::max(drawMax, ms), draws++;
  }
  MakeScreen(phone);
  if (pictureMat && film && !std::exchange(filmOnScreen, true)) pictureMat->set_mainTexture(film.ptr());
  float size = mark == Mark::Deleted ? 1 - smoothstep(markT / 0.45f) : 1;
  Active(backing, true);
  Active(picture, !black && size > 0.02f);
  if (picture) picture->get_transform()->set_localScale(v3(kScreenW * size, kFilmH * size, 1));
  Active(progress, size > 0.02f);
  if (progress) {
    float p = length > 0 ? std::clamp(playT / length, 0.0f, 1.0f) : 0;
    auto t = progress->get_transform();
    t->set_localPosition(v3(kScreenW * (0.5f - p / 2) * size, (-kFilmH / 2 + 0.0012f) * size, kFace + 0.0028f));
    t->set_localScale(v3(kScreenW * p * size, 0.0024f, 1));
  }
  bool glows = mark == Mark::Kept && markT < 2.2f;
  if (backingMat) backingMat->set_color(glows ? UnityEngine::Color(1.0f, 0.45f, 0.65f, 0) : UnityEngine::Color(0.02f, 0.02f, 0.03f, 0));
}

void HideScreen() {
  for (auto* g : {&backing, &picture, &progress, &recBack, &recFront}) Active(*g, false);
}
}

ClipStore& Store() {
  if (!store) {
    store = new ClipStore;
    store->Open(Paths::Data() + "videos/", [](std::string const& s) { });
  }
  return *store;
}
bool CanFilm() { return getPluginConfig().TakesPhotos.GetValue() && Store().Room() && HandProps::Available(HandProps::Kind::Phone); }

void Start() {
  if (!filming) want = true;
}
void Selfie(bool on) {
  if (selfie != on) ((void)0);
  selfie = on;
}
bool Filming() { return filming || want; }
float Filmed() { return filming ? rec.Length() : 0; }
void Stop(char const* why) {
  want = false;
  Finish(why);
  selfie = false;
  if (!playing) Guard("Video::Stop", [] { HideScreen(); });
}

bool Play(int id) {
  if (id == asked && playing) return true;
  auto started = Clock::now();
  VideoClip::Clip c;
  if (bool damaged = false; !Store().Load(id, c, &damaged)) {
    if (damaged) WARN("Video: clip {} corrupt: moved aside", id), Store().SetAside(id);
    else WARN("Video: clip {} unavailable", id);
    return false;
  }
  LogPlayCost("next clip");
  clip = std::move(c);
  asked = playing = id;
  playT = drawAcc = markT = 0, loops = 0;
  mark = Mark::None;
  prep = 0, release = 0;
  lastFrame = Clock::now();
  return true;
}
int Playing() { return set && screenOn && prep == 2 ? playing : 0; }
float Length() { return playing ? clip.Length() : 0; }
int Loops() { return loops; }
void Show(Mark m) { mark = m, markT = 0; }
void Close() {
  if (playing) LogPlayCost("closed");
  bool was = playing || her || (set && set->get_activeSelf());
  playing = asked = 0;
  mark = Mark::None;
  Guard("Video::Close", [] { HideScreen(); });
  if (was) release = 1, releaseWait = 0;
}
void StepRelease(float dt) {
  auto started = Clock::now();
  char const* what = "";
  switch (release) {
    case 1:
      if (herRoot) herRoot->SetActive(false);
      what = "copy hidden";
      release = 2;
      break;
    case 2:
      if (set) set->SetActive(false);
      clip = {};
      what = "set hidden";
      release = 3;
      break;
    case 3:
      if ((releaseWait += dt) < 2) return;
      DropHer();
      what = "copy destroyed";
      release = 0;
      break;
    default: release = 0; return;
  }
}

void LateUpdate(Body& body, Transform* phone, bool shown, float floorY, float dt) {
  if (store) store->Poll();
  if (release && !want && !filming && !playing) return Guard("Video release", [&] { StepRelease(dt); });
  if (!want && !filming && !playing) return;
  auto now = Clock::now();
  float frameMs = std::chrono::duration<float, std::milli>(now - lastFrame).count();
  lastFrame = now;
  Guard("Video", [&] {
    if (!shown || !phone) {
      phoneThere = false;
      if (filming || want) Stop("phone missing");
      HideScreen();
      return;
    }
    phoneAt = phone->get_position();
    bool starting = want;
    if (want) {
      Begin(body, floorY);
      SoftSounds::RecordStart(phoneAt);
      phoneThere = true;
      MakeScreen(phone);
    }
    if (filming) {
      if (!starting) frameSum += frameMs, frameMax = std::max<double>(frameMax, frameMs), frames++;
      float t = std::chrono::duration<float>(now - recStart).count();
      if (t >= nextSample) {
        Sample(body, phone, floorY, t, rec.frames.empty() ? 0 : t - rec.frames.back().t);
        nextSample = std::max(nextSample + kStep, t + kStep * 0.5f);
      }
      bool blink = std::fmod(t, 1.0f) < 0.65f;
      Active(recBack, blink), Active(recFront, blink), Active(backing, true);
      if (t >= VideoClip::kLongest) Stop("15 s");
      return;
    }
    if (playing) {
      if (!set) {
        if (auto mats = phone->GetComponent<UnityEngine::Renderer*>()->get_sharedMaterials(); mats.size() > 0) MakeSet(mats[0]);
      } else if (!cam) {
        FinishSet();
      } else if (film) {
        StepPlay(body, phone, dt, frameMs);
      }
    }
  });
}

}
