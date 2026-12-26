#include "Npc/DuelLane.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <sstream>
#include <vector>

#include "Core/Song.hpp"
#include "GlobalNamespace/BombNoteController.hpp"
#include "GlobalNamespace/ColorManager.hpp"
#include "GlobalNamespace/ColorNoteVisuals.hpp"
#include "GlobalNamespace/ColorType.hpp"
#include "GlobalNamespace/GameNoteController.hpp"
#include "GlobalNamespace/MaterialPropertyBlockController.hpp"
#include "GlobalNamespace/ObstacleController.hpp"
#include "GlobalNamespace/ObstacleMaterialSetter.hpp"
#include "GlobalNamespace/StretchableObstacle.hpp"
#include "System/Type.hpp"
#include "UnityEngine/Component.hpp"
#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/Canvas.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Graphics.hpp"
#include "UnityEngine/LineRenderer.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MaterialPropertyBlock.hpp"
#include "UnityEngine/Matrix4x4.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Rendering/ShadowCastingMode.hpp"
#include "UnityEngine/Transform.hpp"
#include "Npc/Duel.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::DuelLane {
using namespace M;
using UnityEngine::GameObject;

namespace {
enum class Look { Full, Cheap, Batch };
constexpr char const* kLooks[] = {"full", "cheap", "batch"};
constexpr float kBlock = 8;
constexpr float kSettle = 1;
constexpr int kMost = 96;

struct Part {
  enum class On { Always, Arrow, Dot } on = On::Always;
  SafePtrUnity<UnityEngine::Mesh> mesh;
  SafePtrUnity<UnityEngine::Material> material;
  V3 at{0, 0, 0}, size{1, 1, 1};
  Q turn{0, 0, 0, 1};
  int layer = 0;
  bool glow = false, ours = false;
};
struct Copy {
  SafePtrUnity<GameObject> root;
  UnityEngine::Transform* t = nullptr;
  bool shown = false;
  std::vector<SafePtrUnity<GameObject>> parts;
  int color = 0;
  bool used = false;
};
struct Flying {
  Song::NoteInfo note;
  float peak = 0;
  int copy = -1;
  bool missed = false;
  V3 cut{0, 0, 0};
  bool counted = false;
};

bool on = false, steady = false, duel = false;
int chosen = 0;
float countFrom = 1e9f;
int partsOn = kAll;
int partsBeforeFail = -1;
struct Thing {
  SafePtrUnity<GameObject> go;
  bool used = false;
  UnityEngine::Transform* t = nullptr;
  UnityEngine::LineRenderer* line = nullptr;
};
std::vector<Part> bombLook;
std::vector<Thing> bombPool, linkPool[2], wallPool, arcPool[2];
struct Bomb { Song::NoteInfo n; V3 cut; int k; };
struct Link { float time; V3 cut; float roll; int color, k; };
struct Wall { Song::WallInfo w; int k; };
struct Arc { Song::SliderInfo a; V3 head, tail; int k; };
std::vector<Bomb> bombs;
std::vector<Link> links;
std::vector<Wall> walls;
std::vector<Arc> arcs;
std::vector<Song::NoteInfo> freshBombs;
std::vector<Song::WallInfo> freshWalls;
std::vector<Song::SliderInfo> freshSliders;
float bombsUpTo = -1, wallsUpTo = -1, slidersUpTo = -1, bombSearch = 0;
SafePtrUnity<GameObject> floorGo;
constexpr float kEdge = 0.025f;
SafePtrUnity<UnityEngine::Mesh> boxMesh;
SafePtrUnity<UnityEngine::Material> wallMaterial;
SafePtr<UnityEngine::MaterialPropertyBlock> wallCore, wallEdge;
UnityEngine::Color wallColor{1, 0.19f, 0.19f, 1};
struct WallParts {
  GlobalNamespace::StretchableObstacle* game = nullptr;
  UnityEngine::Transform* gameT = nullptr;
  float uv = 0;
  UnityEngine::Transform* core = nullptr;
  std::array<UnityEngine::Transform*, 12> edges{};
  V3 size{0, 0, 0};
};
std::vector<WallParts> wallParts;
constexpr float kWallWait = 0.3f;
SafePtrUnity<GameObject> wallLook;
std::vector<SafePtr<UnityEngine::MaterialPropertyBlock>> wallBlocks;
UnityEngine::Color gameWallColor{1, 0.19f, 0.19f, 1};
float wallWait = -1;
int wallTries = 0;
bool plainWalls = false;
SafePtr<Array<UnityEngine::Vector3>> arcPoints;
constexpr int kArcPoints = 16;
constexpr char const* kPartNames[] = {"notes", "bombs", "chains", "arcs", "walls"};
double partMs[5] = {0, 0, 0, 0, 0};
int partFrames = 0;
float partLog = 30;
Look look = Look::Cheap;
int side = 1;
std::vector<Part> parts;
UnityEngine::Color colors[2] = {{1, 0, 0, 1}, {0, 0, 1, 1}};
SafePtrUnity<GameObject> root;
std::vector<Copy> copies[2];
std::vector<Flying> flying;
std::vector<Song::NoteInfo> fresh;
SafePtr<UnityEngine::MaterialPropertyBlock> blocks[2];
SafePtr<Array<UnityEngine::Matrix4x4>> matrices;
float upTo = -1, lastTime = 0, base = 0.85f, search = 0;
int made = 0;

struct Sum {
  float seconds = 0, longest = 0, notes = 0;
  int frames = 0, slow = 0, most = 0;
};
Sum sums[2];
float block = 0;
bool showing = true;
int blocksDone = 0;

void Clear() {
  if (root) UnityEngine::Object::Destroy(root.ptr());
  root = nullptr;
  for (auto& c : copies) c.clear();
  flying.clear();
  for (auto& p : parts)
    if (p.ours && p.material) UnityEngine::Object::Destroy(p.material.ptr());
  parts.clear();
  upTo = -1, made = 0, search = 0;
  bombLook.clear(), bombPool.clear(), wallPool.clear(), wallParts.clear();
  wallCore = nullptr, wallEdge = nullptr;
  wallLook = nullptr, wallBlocks.clear(), wallWait = -1, wallTries = 0, plainWalls = false;
  for (auto& p : linkPool) p.clear();
  for (auto& p : arcPool) p.clear();
  bombs.clear(), links.clear(), walls.clear(), arcs.clear();
  bombsUpTo = wallsUpTo = slidersUpTo = -1, bombSearch = 0;
  floorGo = nullptr;
}

bool Learn() {
  for (auto c : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::GameNoteController*>()) {
    if (!c) continue;
    auto v = c->GetComponent<GlobalNamespace::ColorNoteVisuals*>();
    auto t = c->get_noteTransform();
    if (!v || !t) continue;
    auto in = [](auto const& list, UnityEngine::MeshRenderer* r) {
      for (auto x : list)
        if (x.unsafePtr() == r) return true;
      return false;
    };
    Q back = inv(t->get_rotation());
    float whole = std::max(1e-3f, t->get_lossyScale().x);
    bool sawArrow = false;
    for (auto r : t->GetComponentsInChildren<UnityEngine::MeshRenderer*>(true)) {
      auto f = r->GetComponent<UnityEngine::MeshFilter*>();
      auto mesh = f ? f->get_sharedMesh() : nullptr;
      auto material = r->get_sharedMaterial();
      if (!mesh || !material) continue;
      Part p;
      if (v->_arrowMeshRenderers && in(v->_arrowMeshRenderers, r)) p.on = Part::On::Arrow;
      else if (v->_circleMeshRenderers && in(v->_circleMeshRenderers, r)) p.on = Part::On::Dot;
      else if (!r->get_enabled() || !r->get_gameObject()->get_activeInHierarchy()) continue;
      p.glow = p.on == Part::On::Arrow && std::exchange(sawArrow, true);
      p.mesh = mesh.unsafePtr(), p.material = material.unsafePtr();
      auto pt = r->get_transform();
      p.at = mul(rot(back, sub(pt->get_position(), t->get_position())), 1 / whole);
      p.turn = qmul(back, pt->get_rotation());
      p.size = mul(pt->get_lossyScale(), 1 / whole);
      p.layer = r->get_gameObject()->get_layer();
      parts.push_back(std::move(p));
    }
    if (parts.empty()) continue;
    if (v->_colorManager) {
      colors[0] = v->_colorManager->ColorForType(GlobalNamespace::ColorType::ColorA);
      colors[1] = v->_colorManager->ColorForType(GlobalNamespace::ColorType::ColorB);
      wallColor = v->_colorManager->get_obstaclesColor();
    }
    for (int k : {0, 1}) {
      blocks[k] = UnityEngine::MaterialPropertyBlock::New_ctor();
      blocks[k]->SetColor(StringW("_Color"), colors[k]);
    }
    if (look == Look::Batch) {
      for (auto& p : parts) {
        auto m = UnityEngine::Material::New_ctor(p.material.ptr());
        m->set_enableInstancing(true);
        UnityEngine::Object::DontDestroyOnLoad(m);
        p.material = m, p.ours = true;
      }
      matrices = static_cast<Array<UnityEngine::Matrix4x4>*>(ArrayW<UnityEngine::Matrix4x4>(kMost).convert());
    }
    Song::NoteInfo low;
    base = Song::NoteCutPosition(low).y;
    for (auto& p : parts)
      ((void)0);
    return true;
  }
  return false;
}

bool Draws(Part const& p) { return look == Look::Full || !p.glow; }
bool Has(Part const& p, Song::NoteInfo const& n) {
  return p.on == Part::On::Always || (p.on == Part::On::Dot) == (n.cutDirection == 8);
}

int TakeCopy(Song::NoteInfo const& n) {
  auto& pool = copies[n.color];
  int k = 0;
  while (k < (int)pool.size() && pool[k].used) k++;
  if (k == (int)pool.size()) {
    if (made >= kMost) return -1;
    auto& c = pool.emplace_back();
    auto go = GameObject::New_ctor("PalSaberDuelNote");
    go->get_transform()->SetParent(root->get_transform(), false);
    for (auto& p : parts) {
      auto o = GameObject::New_ctor("Part");
      o->set_layer(p.layer);
      o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(p.mesh.ptr());
      auto r = o->AddComponent<UnityEngine::MeshRenderer*>();
      r->set_sharedMaterial(p.material.ptr());
      if (p.on == Part::On::Always || p.glow) r->SetPropertyBlock(blocks[n.color].ptr());
      auto t = o->get_transform();
      t->SetParent(go->get_transform(), false);
      t->set_localPosition(p.at);
      t->set_localRotation(p.turn);
      t->set_localScale(p.size);
      c.parts.emplace_back(o);
    }
    c.root = go, c.color = n.color, c.t = go->get_transform();
    made++;
  }
  auto& c = pool[k];
  c.used = true;
  for (size_t i = 0; i < parts.size(); i++) c.parts[i]->SetActive(Draws(parts[i]) && Has(parts[i], n));
  c.root->SetActive(true);
  c.shown = true;
  return k;
}
void GiveCopy(Flying& f) {
  if (f.copy < 0) return;
  auto& c = copies[f.note.color][f.copy];
  c.used = false;
  if (c.root) c.root->SetActive(false);
  c.shown = false;
  f.copy = -1;
}

void Fly(Song::Now const& s) {
  float njs = s.njs > 1 ? s.njs : 16, far = duel ? kShowFrom : look == Look::Full ? 24 : 14;
  float half = duel ? far / njs : std::min(far / njs, std::max(0.3f, Song::NoteLeadTime()));
  if (upTo < 0 || upTo < s.time) upTo = s.time + 0.3f;
  if (s.time + half > upTo) {
    Song::NotesBetween(upTo, s.time + half, -1, fresh);
    upTo = s.time + half;
    for (auto& n : fresh) {
      if (n.color < 0 || n.color > 1 || flying.size() >= kMost) continue;
      Flying f{n, Song::NoteCutPosition(n).y};
      f.cut = Song::NoteCutPosition(n);
      f.missed = !duel && ((uint32_t)(int)(n.time * 1000) * 7919u + (uint32_t)n.lineIndex) % 100 < 4;
      if (look != Look::Batch && (f.copy = TakeCopy(n)) < 0 && !duel) continue;
      flying.push_back(f);
    }
  }
  std::erase_if(flying, [&](Flying& f) {
    float left = f.note.time - s.time;
    if (duel && !f.counted && left < -0.15f && f.note.time > countFrom) f.counted = true, Duel::HerNote(false, 0);
    if (left > (duel ? -0.4f : f.missed ? -0.25f : 0.0f)) return false;
    GiveCopy(f);
    return true;
  });
  auto place = [&](Flying const& f, V3& at, Q& turn) {
    float left = f.note.time - s.time, x = duel ? f.cut.x : (f.note.lineIndex - 1.5f) * 0.6f;
    at = NotePlace(x, base, f.peak, left, half, njs);
    if (duel) at.z = f.cut.z + njs * left;
    turn = euler(0, 0, NoteRoll(f.note.cutDirection));
  };
  if (look != Look::Batch) {
    for (auto& f : flying) {
      if (f.copy < 0) continue;
      V3 at;
      Q turn;
      place(f, at, turn);
      auto& c = copies[f.note.color][f.copy];
      bool show = !duel || (partsOn & kNotes);
      if (c.shown != show) c.root->SetActive(show), c.shown = show;
      if (show) c.t->SetLocalPositionAndRotation(at, turn);
    }
    return;
  }
  V3 origin = Origin(side);
  Q out = Turn(side);
  ArrayW<UnityEngine::Matrix4x4> list(matrices.ptr());
  for (auto& p : parts) {
    if (!Draws(p) || !p.mesh || !p.material) continue;
    for (int k : {0, 1}) {
      int n = 0;
      for (auto& f : flying) {
        if (f.note.color != k || !Has(p, f.note) || n >= kMost) continue;
        V3 at;
        Q turn;
        place(f, at, turn);
        Q q = qmul(out, turn);
        list[n++] = UnityEngine::Matrix4x4::TRS(add(add(origin, rot(out, at)), rot(q, p.at)), qmul(q, p.turn), p.size);
      }
      if (n) UnityEngine::Graphics::DrawMeshInstanced(p.mesh.ptr(), 0, p.material.ptr(), list, n, p.on == Part::On::Always ? blocks[k].ptr() : nullptr,
                                                      UnityEngine::Rendering::ShadowCastingMode::Off, false, p.layer);
    }
  }
}

float Half(Song::Now const& s) {
  float njs = s.njs > 1 ? s.njs : 16;
  return std::min(24 / njs, std::max(0.3f, Song::NoteLeadTime()));
}
float Njs(Song::Now const& s) { return s.njs > 1 ? s.njs : 16; }
GameObject* Build(std::vector<Part> const& look, char const* name, UnityEngine::MaterialPropertyBlock* block, bool dotOnly = false) {
  auto go = GameObject::New_ctor(name);
  go->get_transform()->SetParent(root->get_transform(), false);
  for (auto& p : look) {
    if (p.glow || (dotOnly && p.on == Part::On::Arrow) || (!dotOnly && p.on != Part::On::Always && look.data() == parts.data())) continue;
    auto o = GameObject::New_ctor("Part");
    o->set_layer(p.layer);
    o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(p.mesh.ptr());
    auto r = o->AddComponent<UnityEngine::MeshRenderer*>();
    r->set_sharedMaterial(p.material.ptr());
    if (block) r->SetPropertyBlock(block);
    auto t = o->get_transform();
    t->SetParent(go->get_transform(), false);
    t->set_localPosition(p.at), t->set_localRotation(p.turn), t->set_localScale(p.size);
  }
  return go;
}
template <class F>
int Take(std::vector<Thing>& pool, int most, F make) {
  for (int k = 0; k < (int)pool.size(); k++)
    if (!pool[k].used) return pool[k].used = true, pool[k].go->SetActive(true), k;
  if ((int)pool.size() >= most) return -1;
  pool.push_back({make(), true});
  if (pool.back().go) pool.back().t = pool.back().go->get_transform();
  return (int)pool.size() - 1;
}
void Give(std::vector<Thing>& pool, int k) {
  if (k < 0 || k >= (int)pool.size()) return;
  pool[k].used = false;
  if (pool[k].go) pool[k].go->SetActive(false);
}

bool LearnBomb() {
  for (auto c : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::BombNoteController*>()) {
    auto t = c ? c->get_noteTransform() : nullptr;
    if (!t) continue;
    Q back = inv(t->get_rotation());
    float whole = std::max(1e-3f, t->get_lossyScale().x);
    for (auto r : t->GetComponentsInChildren<UnityEngine::MeshRenderer*>(false)) {
      auto f = r->GetComponent<UnityEngine::MeshFilter*>();
      auto mesh = f ? f->get_sharedMesh() : nullptr;
      auto material = r->get_sharedMaterial();
      if (!mesh || !material || !r->get_enabled()) continue;
      Part p;
      p.mesh = mesh.unsafePtr(), p.material = material.unsafePtr();
      auto pt = r->get_transform();
      p.at = mul(rot(back, sub(pt->get_position(), t->get_position())), 1 / whole);
      p.turn = qmul(back, pt->get_rotation());
      p.size = mul(pt->get_lossyScale(), 1 / whole);
      p.layer = r->get_gameObject()->get_layer();
      bombLook.push_back(std::move(p));
    }
    if (!bombLook.empty()) return ((void)0), true;
  }
  return false;
}
void FlyBombs(Song::Now const& s, float dt) {
  float half = Half(s), njs = Njs(s);
  if (bombLook.empty()) {
    if ((bombSearch -= dt) > 0) return;
    bombSearch = 1;
    Song::BombsBetween(s.time, s.time + half, freshBombs);
    if (freshBombs.empty() || !LearnBomb()) return;
  }
  if (bombsUpTo < s.time) bombsUpTo = s.time + 0.3f;
  if (s.time + half > bombsUpTo) {
    Song::BombsBetween(bombsUpTo, s.time + half, freshBombs);
    bombsUpTo = s.time + half;
    for (auto& n : freshBombs) {
      int k = Take(bombPool, 32, [] { return Build(bombLook, "PalSaberDuelBomb", nullptr); });
      if (k >= 0) bombs.push_back({n, Song::NoteCutPosition(n), k});
    }
  }
  std::erase_if(bombs, [&](Bomb& b) {
    float left = b.n.time - s.time;
    if (left < -0.4f || !(partsOn & kBombs)) return Give(bombPool, b.k), true;
    V3 at = NotePlace(b.cut.x, base, b.cut.y, left, half, njs);
    at.z = b.cut.z + njs * left;
    bombPool[b.k].t->set_localPosition(at);
    return false;
  });
}

V3 Along(int direction) {
  constexpr float kX[] = {0, 0, -1, 1, -0.71f, 0.71f, -0.71f, 0.71f, 0}, kY[] = {1, -1, 0, 0, 0.71f, 0.71f, -0.71f, -0.71f, 0};
  return direction >= 0 && direction <= 8 ? v3(kX[direction], kY[direction], 0) : v3(0, 0, 0);
}
V3 SliderEnd(int line, int layer) {
  Song::NoteInfo n;
  n.lineIndex = line, n.lineLayer = layer;
  return Song::NoteCutPosition(n);
}
void FlySliders(Song::Now const& s) {
  float half = Half(s), njs = Njs(s);
  if (slidersUpTo < s.time) slidersUpTo = s.time + 0.3f;
  if (s.time + half > slidersUpTo) {
    Song::SlidersBetween(slidersUpTo, s.time + half, freshSliders);
    slidersUpTo = s.time + half;
    for (auto& a : freshSliders) {
      if (a.color < 0 || a.color > 1) continue;
      V3 head = SliderEnd(a.headLine, a.headLayer), tail = SliderEnd(a.tailLine, a.tailLayer);
      if (a.chain) {
        if (!(partsOn & kChains)) continue;
        int n = std::max(1, a.slices - 1);
        for (int i = 1; i <= n; i++) {
          float u = (float)i / n * std::clamp(a.squish, 0.1f, 1.0f);
          int c = a.color;
          int k = Take(linkPool[c], 48, [c] {
            auto go = Build(parts, "PalSaberDuelLink", blocks[c].ptr(), true);
            go->get_transform()->set_localScale(v3(1, 0.3f, 1));
            return go;
          });
          if (k >= 0) links.push_back({a.time + (a.tailTime - a.time) * u, lerp(head, tail, u), NoteRoll(a.headDirection), c, k});
        }
      } else if (partsOn & kArcs) {
        int c = a.color;
        int k = Take(arcPool[c], 12, [c] {
          auto go = GameObject::New_ctor("PalSaberDuelArc");
          go->get_transform()->SetParent(root->get_transform(), false);
          auto lr = go->AddComponent<UnityEngine::LineRenderer*>();
          lr->set_useWorldSpace(false);
          lr->set_positionCount(kArcPoints);
          lr->set_widthMultiplier(0.035f);
          lr->set_shadowCastingMode(UnityEngine::Rendering::ShadowCastingMode::Off);
          for (auto& p : parts)
            if (p.on == Part::On::Always && !p.glow) {
              lr->set_sharedMaterial(p.material.ptr());
              break;
            }
          lr->SetPropertyBlock(blocks[c].ptr());
          return go;
        });
        if (k >= 0) arcs.push_back({a, head, tail, k});
      }
    }
  }
  std::erase_if(links, [&](Link& l) {
    float left = l.time - s.time;
    if (left < 0 || !(partsOn & kChains)) return Give(linkPool[l.color], l.k), true;
    V3 at = NotePlace(l.cut.x, base, l.cut.y, left, half, njs);
    at.z = l.cut.z + njs * left;
    linkPool[l.color][l.k].t->SetLocalPositionAndRotation(at, euler(0, 0, l.roll));
    return false;
  });
  if (!arcPoints) arcPoints = static_cast<Array<UnityEngine::Vector3>*>(ArrayW<UnityEngine::Vector3>(kArcPoints).convert());
  ArrayW<UnityEngine::Vector3> pts(arcPoints.ptr());
  std::erase_if(arcs, [&](Arc& r) {
    if (s.time > r.a.tailTime + 0.1f || !(partsOn & kArcs)) return Give(arcPool[r.a.color], r.k), true;
    V3 p0 = r.head, p3 = r.tail, p1 = add(p0, mul(Along(r.a.headDirection), 0.5f * r.a.headLength)),
       p2 = sub(p3, mul(Along(r.a.tailDirection), 0.5f * r.a.tailLength));
    for (int i = 0; i < kArcPoints; i++) {
      float u = (float)i / (kArcPoints - 1), w = 1 - u, at = r.a.time + (r.a.tailTime - r.a.time) * u;
      V3 p = add(add(mul(p0, w * w * w), mul(p1, 3 * w * w * u)), add(mul(p2, 3 * w * u * u), mul(p3, u * u * u)));
      p.z = r.head.z + njs * std::max(at - s.time, -0.05f);
      pts[i] = p;
    }
    auto& th = arcPool[r.a.color][r.k];
    if (!th.line) th.line = th.go->GetComponent<UnityEngine::LineRenderer*>();
    if (th.line) th.line->SetPositions(pts);
    return false;
  });
}

bool WallLook() {
  if (boxMesh && wallMaterial && wallCore) return true;
  static bool told = false;
  if (!boxMesh) {
    auto cube = GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Cube);
    cube->SetActive(false);
    boxMesh = cube->GetComponent<UnityEngine::MeshFilter*>()->get_sharedMesh().unsafePtr();
    UnityEngine::Object::DestroyImmediate(cube);
  }
  if (!wallMaterial) {
    UnityEngine::Material* m = nullptr;
    if (auto ui = UnityEngine::Canvas::GetDefaultCanvasMaterial()) m = UnityEngine::Material::New_ctor(ui.ptr());
    else if (auto sh = UnityEngine::Shader::Find("Sprites/Default")) m = UnityEngine::Material::New_ctor(sh.ptr());
    if (m) {
      m->SetInt(StringW("unity_GUIZTestMode"), 4);
      UnityEngine::Object::DontDestroyOnLoad(m);
      wallMaterial = m;
    }
  }
  if (!boxMesh || !wallMaterial) {
    if (!std::exchange(told, true)) WARN("Duel: wall rendering unavailable (mesh {}, material {}): companion walls disabled", (bool)boxMesh, (bool)wallMaterial);
    return false;
  }
  auto tint = [](float a, float bright) {
    auto b = UnityEngine::MaterialPropertyBlock::New_ctor();
    b->SetColor(StringW("_Color"), UnityEngine::Color(std::min(1.0f, wallColor.r * bright), std::min(1.0f, wallColor.g * bright),
                                                     std::min(1.0f, wallColor.b * bright), a));
    return b;
  };
  wallCore = tint(0.22f, 1), wallEdge = tint(0.95f, 1.25f);
  return true;
}

bool LearnGameWall() {
  for (auto c : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::ObstacleController*>()) {
    if (!c || !c->_stretchableObstacle || c->_dissolving) continue;
    auto from = c->_stretchableObstacle->get_gameObject();
    auto holder = GameObject::New_ctor("PalSaberDuelWallLook");
    holder->SetActive(false);
    holder->get_transform()->SetParent(root->get_transform(), false);
    auto copy = UnityEngine::Object::Instantiate(from, holder->get_transform(), false);
    auto keep = [](std::string const& n) {
      return n == "Transform" || n == "MeshFilter" || n == "MeshRenderer" || n == "StretchableObstacle" || n == "ParametricBoxFrameController" ||
             n == "ParametricBoxFakeGlowController" || n == "MaterialPropertyBlockController";
    };
    int removed = 0;
    auto strip = [&](bool behaviours) {
      int n = 0;
      for (auto x : copy->GetComponentsInChildren<UnityEngine::Component*>(true)) {
        if (!x || keep(static_cast<std::string>(x->GetType()->get_Name()))) continue;
        if ((il2cpp_utils::try_cast<UnityEngine::MonoBehaviour>(x).value_or(nullptr) != nullptr) != behaviours) continue;
        UnityEngine::Object::DestroyImmediate(x), n++;
      }
      return n;
    };
    for (int i = 0, n = 1; i < 5 && n > 0; i++) removed += n = strip(true);
    removed += strip(false);
    auto so = copy->GetComponent<GlobalNamespace::StretchableObstacle*>();
    if (!so) {
      UnityEngine::Object::Destroy(holder);
      continue;
    }
    auto t = copy->get_transform();
    auto inCopy = [t](UnityEngine::Component* x) { return !x || x->get_transform()->IsChildOf(t); };
    bool own = inCopy(so->_obstacleCore.unsafePtr()) && inCopy(so->_obstacleFrame.unsafePtr()) && inCopy(so->_obstacleFakeGlow.unsafePtr());
    if (auto list = so->_materialPropertyBlockControllers)
      for (auto b : list) {
        own = own && inCopy(b.unsafePtr());
        if (auto rs = b ? b->get_renderers() : nullptr)
          for (auto r : rs) own = own && inCopy(r.unsafePtr());
      }
    if (!own) {
      WARN("Duel: companion walls: game wall has parts outside its object: plain look used");
      UnityEngine::Object::Destroy(holder);
      plainWalls = true;
      return false;
    }
    t->set_localPosition(v3(0, 0, 0)), t->set_localRotation(UnityEngine::Quaternion::get_identity()), t->set_localScale(v3(1, 1, 1));
    std::string core = "?", was;
    if (auto setter = c->_obstacleMaterialSetter; setter && setter->_obstacleCoreRenderer && so->_obstacleCore) {
      auto mine = so->_obstacleCore->GetComponent<UnityEngine::MeshRenderer*>();
      auto yours = setter->_obstacleCoreRenderer->get_sharedMaterial();
      if (mine && yours && setter->_hwCoreMaterial && yours.unsafePtr() == setter->_hwCoreMaterial.unsafePtr()) {
        auto cheaper = setter->_texturedCoreMaterial ? setter->_texturedCoreMaterial : setter->_lwCoreMaterial;
        if (cheaper) mine->set_sharedMaterial(cheaper), was = " (player quality high, " + static_cast<std::string>(yours->get_name()) + ")";
      }
      if (mine && mine->get_sharedMaterial()) core = static_cast<std::string>(mine->get_sharedMaterial()->get_name());
    }
    wallBlocks.clear();
    auto yoursBlocks = from->GetComponentsInChildren<GlobalNamespace::MaterialPropertyBlockController*>(true);
    for (auto b : yoursBlocks) {
      auto snap = UnityEngine::MaterialPropertyBlock::New_ctor();
      auto rs = b ? b->get_renderers() : nullptr;
      if (rs && rs.size() > 0 && rs[0]) rs[0]->GetPropertyBlock(snap);
      wallBlocks.push_back(snap);
    }
    int renderers = 0;
    for (auto r : copy->GetComponentsInChildren<UnityEngine::MeshRenderer*>(true))
      if (r && r->get_enabled()) renderers++;
    gameWallColor = c->_color;
    wallLook = copy;
    if (renderers > 13) WARN("Duel: companion walls: {} renderers per wall (expected at most 13)", renderers);
    return true;
  }
  return false;
}

bool WallsReady(float now) {
  if (wallLook || plainWalls) return true;
  if (wallTries++ % 4 == 0 && LearnGameWall()) return true;
  if (wallWait < 0) wallWait = now;
  if (now - wallWait < kWallWait && now >= wallWait) return false;
  return plainWalls = true;
}

void MakeGameWall(GameObject* go, WallParts& parts) {
  auto o = UnityEngine::Object::Instantiate(wallLook.ptr(), go->get_transform(), false);
  parts.game = o->GetComponent<GlobalNamespace::StretchableObstacle*>();
  parts.gameT = o->get_transform();
  parts.uv = Rng::Range(0.0f, 1.0f);
  auto blocks = o->GetComponentsInChildren<GlobalNamespace::MaterialPropertyBlockController*>(true);
  for (int i = 0; i < (int)blocks.size() && i < (int)wallBlocks.size(); i++) {
    auto rs = blocks[i] ? blocks[i]->get_renderers() : nullptr;
    if (!rs || rs.size() == 0 || !rs[0]) continue;
    rs[0]->SetPropertyBlock(wallBlocks[i].ptr());
    rs[0]->GetPropertyBlock(blocks[i]->get_materialPropertyBlock());
  }
}

void SizeWall(WallParts& p, V3 size) {
  if (std::abs(size.x - p.size.x) < 1e-3f && std::abs(size.y - p.size.y) < 1e-3f && std::abs(size.z - p.size.z) < 1e-3f) return;
  p.size = size;
  if (p.game) {
    p.game->SetAllProperties(size.x, size.y, size.z, gameWallColor, p.uv);
    auto b = p.game->get_bounds();
    p.gameT->set_localPosition(v3(-b.m_Center.x, -b.m_Center.y, -b.m_Center.z));
    return;
  }
  if (!p.core) return;
  p.core->set_localScale(size);
  V3 h = mul(size, 0.5f);
  int i = 0;
  for (int axis = 0; axis < 3; axis++)
    for (int a : {-1, 1})
      for (int b : {-1, 1}) {
        V3 at{0, 0, 0}, sc{kEdge, kEdge, kEdge};
        float* pos[3] = {&at.x, &at.y, &at.z};
        float* scl[3] = {&sc.x, &sc.y, &sc.z};
        float half[3] = {h.x, h.y, h.z};
        *scl[axis] = 2 * half[axis] + kEdge;
        int o1 = (axis + 1) % 3, o2 = (axis + 2) % 3;
        *pos[o1] = a * half[o1], *pos[o2] = b * half[o2];
        p.edges[i]->set_localPosition(at);
        p.edges[i]->set_localScale(sc);
        i++;
      }
}

void FlyWalls(Song::Now const& s) {
  float half = Half(s), njs = Njs(s);
  if (wallsUpTo < s.time) wallsUpTo = s.time;
  if (s.time + half > wallsUpTo) Song::WallsBetween(wallsUpTo, s.time + half, freshWalls);
  else freshWalls.clear();
  bool any = std::any_of(freshWalls.begin(), freshWalls.end(), [](auto const& w) { return w.width > 0; });
  if (s.time + half > wallsUpTo && (!any || !(partsOn & kWalls))) wallsUpTo = s.time + half;
  else if (s.time + half > wallsUpTo && WallsReady(s.time)) {
    wallsUpTo = s.time + half;
    Part const* cube = nullptr;
    for (auto& p : parts)
      if (p.on == Part::On::Always && !p.glow) {
        cube = &p;
        break;
      }
    for (auto& w : freshWalls) {
      if (!cube || w.width <= 0) continue;
      if (!wallLook && !WallLook()) continue;
      int k = Take(wallPool, 24, [cube] {
        auto go = GameObject::New_ctor("PalSaberDuelWall");
        go->get_transform()->SetParent(root->get_transform(), false);
        WallParts parts;
        if (wallLook) {
          MakeGameWall(go, parts);
          wallParts.push_back(parts);
          return go;
        }
        auto piece = [&](char const* name, UnityEngine::MaterialPropertyBlock* block) {
          auto o = GameObject::New_ctor(name);
          o->set_layer(cube->layer);
          o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(boxMesh.ptr());
          auto r = o->AddComponent<UnityEngine::MeshRenderer*>();
          r->set_sharedMaterial(wallMaterial.ptr());
          r->SetPropertyBlock(block);
          r->set_shadowCastingMode(UnityEngine::Rendering::ShadowCastingMode::Off);
          r->set_receiveShadows(false);
          o->get_transform()->SetParent(go->get_transform(), false);
          return o->get_transform();
        };
        parts.core = piece("Core", wallCore.ptr());
        for (auto& e : parts.edges) e = piece("Edge", wallEdge.ptr());
        wallParts.push_back(parts);
        return go;
      });
      if (k >= 0) walls.push_back({w, k});
    }
  }
  float cutZ = SliderEnd(0, 0).z;
  std::erase_if(walls, [&](Wall& w) {
    float z0 = cutZ + njs * (w.w.time - s.time), z1 = z0 + njs * w.w.duration;
    if (z1 < -1.5f || !(partsOn & kWalls)) return Give(wallPool, w.k), true;
    z0 = std::max(z0, -1.5f);
    float x0 = (w.w.lineIndex - 2) * 0.6f, width = w.w.width * 0.6f;
    float y0 = 0.1f + std::clamp(w.w.lineLayer, 0, 2) * 0.55f, height = std::clamp(w.w.height * 0.55f, 0.2f, 2.8f);
    wallPool[w.k].t->set_localPosition(v3(x0 + width / 2, y0 + height / 2, (z0 + z1) / 2));
    if (w.k < (int)wallParts.size()) SizeWall(wallParts[w.k], v3(width, height, std::max(0.05f, z1 - z0)));
    return false;
  });
}

void MakeFloor() {
  if (floorGo || parts.empty()) return;
  for (auto& p : parts)
    if (p.on == Part::On::Always && !p.glow) {
      auto go = GameObject::New_ctor("PalSaberDuelFloor");
      go->get_transform()->SetParent(root->get_transform(), false);
      auto o = GameObject::New_ctor("Box");
      o->set_layer(p.layer);
      o->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(p.mesh.ptr());
      auto r = o->AddComponent<UnityEngine::MeshRenderer*>();
      r->set_sharedMaterial(p.material.ptr());
      auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
      block->SetColor(StringW("_Color"), UnityEngine::Color(0.1f, 0.1f, 0.13f, 1));
      r->SetPropertyBlock(block);
      auto b = p.mesh->get_bounds();
      V3 size = b.get_size();
      o->get_transform()->SetParent(go->get_transform(), false);
      o->get_transform()->set_localScale(v3(2.2f / std::max(size.x, 1e-3f), 0.03f / std::max(size.y, 1e-3f), 2.6f / std::max(size.z, 1e-3f)));
      o->get_transform()->set_localPosition(v3(0, -0.016f, 0.3f));
      floorGo = go;
      return;
    }
}

void DuelFrame(Song::Now const& s, float dt, double notesMs) {
  auto time = [](auto&& f) {
    auto t0 = std::chrono::steady_clock::now();
    f();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  };
  MakeFloor();
  if (floorGo && floorGo->get_activeSelf() != (bool)(partsOn & kFloor)) floorGo->SetActive(partsOn & kFloor);
  partMs[0] += notesMs;
  partMs[1] += time([&] { FlyBombs(s, dt); });
  double slidersMs = time([&] { FlySliders(s); });
  partMs[2] += slidersMs * 0.5, partMs[3] += slidersMs * 0.5;
  partMs[4] += time([&] { FlyWalls(s); });
  partFrames++;
  if ((partLog -= dt) > 0) return;
  partLog = 30;
  std::string line;
  for (int i = 0; i < 5; i++) line += fmt::format("{}{} {:.3f}", i ? ", " : "", kPartNames[i], partMs[i] / std::max(1, partFrames));
  for (auto& m : partMs) m = 0;
  partFrames = 0;
}

void Report() {
  auto line = [](Sum const& s) {
    char b[160];
    std::snprintf(b, sizeof b, "%.2f ms a frame (%.1f fps), %.2f%% slow frames, longest %.0f ms, average %.1f companion notes (most %d)",
                  s.frames ? s.seconds * 1000 / s.frames : 0, s.seconds > 0 ? s.frames / s.seconds : 0, s.frames ? 100.0f * s.slow / s.frames : 0, s.longest * 1000,
                  s.frames ? s.notes / s.frames : 0, s.most);
    return std::string(b);
  };
}
void Measure(float dt) {
  block += dt;
  if (block > kSettle) {
    auto& s = sums[showing];
    s.seconds += dt, s.frames++, s.longest = std::max(s.longest, dt);
    s.slow += dt > 1 / 60.0f;
    s.notes += flying.size(), s.most = std::max(s.most, (int)flying.size());
  }
  if (block < kBlock) return;
  block = 0;
  if (!steady) showing = !showing;
  if (root) root->SetActive(showing);
  if (++blocksDone % 4 == 0) Report();
}
}

void Tick(float dt) {
  if (!on) return;
  bool fine = false;
  Guard("DuelLane", [&] {
    auto s = Song::Current();
    if (!s.active) {
      if (!parts.empty() && !duel) Report();
      if (!parts.empty()) Clear();
      fine = true;
      return;
    }
    if (s.time < lastTime - 0.5f) Clear();
    lastTime = s.time;
    if (!parts.empty() && !root) Clear();
    if (parts.empty()) {
      fine = true;
      if ((search -= dt) > 0) return;
      search = 0.5f;
      if (!Learn()) return;
      auto go = GameObject::New_ctor("PalSaberDuelLane");
      go->get_transform()->SetPositionAndRotation(Origin(side), Turn(side));
      root = go;
      sums[0] = sums[1] = Sum{};
      block = 0, blocksDone = 0, showing = true;
      partLog = 30, partFrames = 0;
      for (auto& m : partMs) m = 0;
    }
    fine = true;
    if (s.paused) return;
    if (duel) {
      if (Duel::HerFailed() && partsBeforeFail < 0) {
        partsBeforeFail = partsOn, partsOn &= kFloor | kSabers | kTrails;
      }
      auto t0 = std::chrono::steady_clock::now();
      Fly(s);
      DuelFrame(s, dt, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      return;
    }
    if (showing) Fly(s);
    else if (!flying.empty()) {
      for (auto& f : flying) GiveCopy(f);
      flying.clear();
    }
    if (!showing) upTo = -1;
    Measure(dt);
  });
  if (!fine) {
    on = false;
    Guard("DuelLane clear", [] { Clear(); });
    WARN("Duel: lane disabled after an error");
  }
}

int PartsOn() { return partsOn; }
void Start(int s) {
  Clear();
  on = true, duel = true, steady = true, showing = true, look = Look::Full, side = s, lastTime = 0, countFrom = 1e9f;
  if (partsBeforeFail >= 0) partsOn = partsBeforeFail, partsBeforeFail = -1;
}
int ChosenSide() {
  if (!chosen) chosen = Rng::Chance(0.5f) ? 1 : -1;
  return chosen;
}

void Stop() {
  if (!duel) return;
  on = false, duel = false;
  chosen = 0;
  if (partsBeforeFail >= 0) partsOn = partsBeforeFail, partsBeforeFail = -1;
  Guard("DuelLane stop", [] { Clear(); });
}
void Cut(int color, float time, int line, int layer, float timingError) {
  if (!duel) return;
  for (auto it = flying.begin(); it != flying.end(); ++it) {
    auto& f = *it;
    if (f.note.color != color || std::abs(f.note.time - time) > 0.002f || f.note.lineIndex != line || f.note.lineLayer != layer) continue;
    if (f.counted) return;
    f.counted = true;
    GiveCopy(f);
    flying.erase(it);
    return Duel::HerNote(true, timingError);
  }
}
void CountFrom(float t) { countFrom = t; }
void NoteColors(UnityEngine::Color& left, UnityEngine::Color& right) { left = colors[0], right = colors[1]; }

}
