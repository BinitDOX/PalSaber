#include "Npc/ChristmasTree.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/Festive.hpp"
#include "Core/Journal.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Content.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/PropPaint.hpp"
#include "Npc/SoftSounds.hpp"
#include "Npc/TreePlay.hpp"
#include "Npc/TreeShape.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/FilterMode.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Rendering/ShadowCastingMode.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/TextureWrapMode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "custom-types/shared/macros.hpp"
#include "logging.hpp"

DECLARE_CLASS_CODEGEN(PalSaber, ChristmasTreeKeeper, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_METHOD(void, Update);
};
DEFINE_TYPE(PalSaber, ChristmasTreeKeeper);

namespace PalSaber::ChristmasTree {
using namespace M;
using UnityEngine::GameObject;
using UnityEngine::Material;
namespace {
SafePtrUnity<GameObject> keeperGo, sofaGo, root;
SafePtrUnity<UnityEngine::Transform> starT;
SafePtrUnity<Material> glowMat[2], starMat;
SafePtrUnity<UnityEngine::Mesh> glowMesh[2];
SafePtrUnity<GameObject> glowGo[2];
SafePtrUnity<UnityEngine::Texture2D> strip;
TreeShape::Glow glows[2];
bool hidden = false;
bool waits = false;
float lastTouch = -100, answerUntil = -1;
struct Bauble {
  SafePtrUnity<UnityEngine::Transform> t;
  V3 hang{0, 0, 0};
  TreePlay::Swing swing;
  float tune = 1;
  bool on[2] = {false, false};
};
std::vector<Bauble> baubles;
bool failed = false, up = false;
V3 foot{0, 0, 0};
Q turn{0, 0, 0, 1};
V3 handWas[2]{};
bool ours[2] = {false, false};
bool handKnown[2] = {false, false}, starOn[2] = {false, false}, triggerWas[2] = {true, true};
int handGen[2] = {-1, -1};
float starGrow = 0, blinkTimer = 0, clock_ = 0, lastLog = -100;
int mode = 0, touches = 0;
V3 touchedAt{0, 0, 0};

V3 World(V3 local) { return add(foot, rot(turn, local)); }

UnityEngine::Mesh* MeshOf(TreeShape::Mesh const& m) {
  ArrayW<V3> v(m.v.size()), n(m.n.size());
  ArrayW<int> t(m.t.size());
  std::copy(m.v.begin(), m.v.end(), v.begin()), std::copy(m.n.begin(), m.n.end(), n.begin()), std::copy(m.t.begin(), m.t.end(), t.begin());
  auto mesh = UnityEngine::Mesh::New_ctor();
  mesh->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  mesh->set_vertices(v);
  mesh->set_normals(n);
  mesh->SetTriangles(t, 0);
  mesh->RecalculateBounds();
  return mesh;
}
GameObject* Piece(char const* name, UnityEngine::Transform* parent, UnityEngine::Mesh* mesh, Material* paint) {
  auto go = GameObject::New_ctor(name);
  go->get_transform()->SetParent(parent, false);
  go->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(mesh);
  auto r = go->AddComponent<UnityEngine::MeshRenderer*>();
  r->set_sharedMaterial(paint);
  r->set_shadowCastingMode(UnityEngine::Rendering::ShadowCastingMode::Off);
  r->set_receiveShadows(false);
  return go;
}
Material* Toon(UnityEngine::Color c) {
  if (auto sofa = Content::Prop("sofa"))
    if (auto r = sofa->GetComponent<UnityEngine::Renderer*>())
      if (Material* like = r->get_sharedMaterial()) {
        auto m = Material::New_ctor(like);
        m->set_color(c);
        UnityEngine::Object::DontDestroyOnLoad(m);
        return m;
      }
  return PropPaint::Make(c);
}

void PaintLights(bool fresh) {
  if (strip) {
    for (int g = 0; g < TreeShape::kLightGroups; g++) {
      auto c = TreePlay::Light(mode, g, clock_);
      strip->SetPixel(TreeShape::kBulb + g, 0, {c.r, c.g, c.b, 1});
    }
    strip->Apply(false);
  }
  for (int h : {0, 1}) {
    if (!glowMat[h]) continue;
    glowMat[h]->set_color({1, 1, 1, TreePlay::Light(mode, 2 * h, clock_).glow});
    if (!fresh || !glowMesh[h] || !glowGo[h]) continue;
    glowGo[h]->SetActive(mode != TreePlay::kOff);
    int colours = mode == TreePlay::kTwinkle ? TreePlay::kColours : mode;
    ArrayW<UnityEngine::Color> at(glows[h].group.size());
    for (size_t i = 0; i < glows[h].group.size(); i++) {
      auto c = glows[h].group[i] < 0 ? TreePlay::Rgb{1.0f, 0.86f, 0.45f, 1} : TreePlay::Light(colours, glows[h].group[i], 0);
      at[i] = {c.r, c.g, c.b, 0.60f * glows[h].bright[i]};
    }
    glowMesh[h]->set_colors(at);
  }
  if (fresh && starMat) starMat->SetFloat(StringW("_Glow"), mode == TreePlay::kOff ? 0.0f : 0.35f);
}

bool Build() {
  if (root) return true;
  if (failed) return false;
  failed = true;
  auto go = GameObject::New_ctor("PalSaberChristmasTree");
  UnityEngine::Object::DontDestroyOnLoad(go);
  go->SetActive(false);
  UnityEngine::Transform* t = go->get_transform();
  auto paint = Toon({1, 1, 1, 1});
  if (!paint) return WARN("Christmas tree: material unavailable"), false;
  paint->SetColor(StringW("_ShadeColor"), {0.55f, 0.66f, 0.74f, 1});
  paint->SetFloat(StringW("_ShadeSoftness"), 0.35f);
  strip = UnityEngine::Texture2D::New_ctor(TreeShape::kCells, 1, UnityEngine::TextureFormat::RGBA32, false);
  strip->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  strip->set_filterMode(UnityEngine::FilterMode::Point);
  strip->set_wrapMode(UnityEngine::TextureWrapMode::Clamp);
  strip->SetPixel(TreeShape::kGreen, 0, {0.17f, 0.50f, 0.32f, 1});
  strip->SetPixel(TreeShape::kPot, 0, {0.80f, 0.22f, 0.24f, 1});
  strip->SetPixel(TreeShape::kTrunk, 0, {0.50f, 0.33f, 0.20f, 1});
  paint->set_mainTexture(strip.ptr());
  auto body = TreeShape::Body();
  auto mesh = MeshOf(body.mesh);
  ArrayW<UnityEngine::Vector2> uv(body.cell.size());
  for (size_t i = 0; i < body.cell.size(); i++) uv[i] = {(body.cell[i] + 0.5f) / TreeShape::kCells, 0.5f};
  mesh->set_uv(uv);
  Piece("Tree", t, mesh, paint);
  starMat = PropPaint::Make({1.0f, 0.84f, 0.30f, 1});
  auto star = Piece("Star", t, MeshOf(TreeShape::Star()), starMat.ptr());
  star->get_transform()->set_localPosition(v3(0, TreeShape::kStarY, 0));
  starT = star->get_transform();
  if (auto soft = UnityEngine::Shader::Find("Sprites/Default")) {
    for (int h : {0, 1}) {
      glows[h] = TreeShape::Glows(h);
      glowMat[h] = Material::New_ctor(soft);
      UnityEngine::Object::DontDestroyOnLoad(glowMat[h].ptr());
      glowMesh[h] = MeshOf(glows[h].mesh);
      glowGo[h] = Piece("Glow", t, glowMesh[h].ptr(), glowMat[h].ptr());
    }
  } else {
    WARN("Christmas tree: glow shader unavailable");
  }
  Material* colour[2] = {PropPaint::Make({0.90f, 0.18f, 0.22f, 1}), PropPaint::Make({1.0f, 0.76f, 0.28f, 1})};
  auto ball = MeshOf(TreeShape::Bauble());
  baubles.clear();
  int i = 0;
  for (auto& h : TreeShape::Baubles()) {
    auto b = Piece("Bauble", t, ball, colour[h.colour]);
    b->get_transform()->set_localPosition(h.at);
    Bauble made;
    made.t = b->get_transform(), made.hang = h.at;
    constexpr int kNotes[] = {0, 4, 7, 2, 9, 12};
    made.tune = std::pow(2.0f, (kNotes[i++ % 6] - 6 + h.tier) / 12.0f);
    baubles.push_back(made);
  }
  mode = std::clamp(getPluginConfig().TreeLights.GetValue(), 0, (int)TreePlay::kModes - 1);
  PaintLights(true);
  root = go;
  failed = false;
  return true;
}

void Touched(V3 at, char const* what, int hand, float strength) {
  touches++, touchedAt = at;
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (TreePlay::NewBout(now, lastTouch) && Rng::Chance(0.6f)) {
    answerUntil = now + TreePlay::kAnswerIn;
    if (auto c = Companion::Instance()) c->WakeBrain();
  }
  lastTouch = now;
  if (now - lastLog < 1.5f) return;
  lastLog = now;
}
void HitBauble(int i, V3 from, V3 v, int hand) {
  auto& b = baubles[i];
  V3 ball = TreePlay::Ball(b.hang, b.swing);
  float s = TreePlay::Strength(len(v));
  TreePlay::Hit(b.swing, b.hang, ball, from, v);
  SoftSounds::Jingle(World(ball), 0.45f + 0.55f * s, b.tune);
  if (hand >= 0) HandHaptics::Tap(hand, false);
  Touched(World(ball), "a bauble", hand, s);
}
void NextLights(int hand) {
  mode = TreePlay::NextMode(mode);
  getPluginConfig().TreeLights.SetValue(mode);
  blinkTimer = 0, starGrow = 1;
  PaintLights(true);
  V3 at = StarAt();
  constexpr float kNote[] = {1.0f, 1.26f, 1.5f, 0.75f};
  SoftSounds::Jingle(at, 0.8f, kNote[mode]);
  if (hand >= 0) HandHaptics::Tap(hand, true);
  Touched(at, "the star", hand, 1);
  Journal::Event("tree_lights", {Journal::F("mode", mode)});
}

int AimedAt(V3 o, V3 d, V3& from, V3& way, float* away = nullptr) {
  Q back = inv(turn);
  from = rot(back, sub(o, foot)), way = rot(back, norm(d));
  V3 mid = v3(0, TreeShape::kHeight / 2, 0);
  if (len(sub(mid, add(from, mul(way, dot(sub(mid, from), way))))) > TreeShape::kHeight * 0.65f) return TreePlay::kNothing;
  std::vector<V3> balls;
  for (auto& b : baubles) balls.push_back(TreePlay::Ball(b.hang, b.swing));
  float far = 0;
  int hit = TreePlay::Aimed(from, way, balls, &far);
  if (away) *away = far;
  if (hit != TreePlay::kNothing && sofaGo) {
    auto t = sofaGo->get_transform();
    if (TreePlay::ToSofa(o, d, t->get_position(), t->get_eulerAngles().y) < far) return TreePlay::kNothing;
  }
  return hit;
}

void Hands(float dt) {
  PlayerHands::Update();
  bool free = !MenuLaser::PointersTaken();
  Q back = inv(turn);
  for (int h : {0, 1}) {
    auto c = MenuHandles::Hers(h) ? nullptr : PlayerHands::Get(h);
    if (!c) {
      handKnown[h] = false, triggerWas[h] = true;
      continue;
    }
    auto view = c->__cordl_internal_get__viewAnchorTransform();
    V3 o = view ? V3(view->get_position()) : V3(c->get_position()), d = view ? V3(view->get_forward()) : V3(c->get_forward());
    V3 at = rot(back, sub(add(o, mul(d, 0.03f)), foot));
    bool same = handKnown[h] && handGen[h] == PlayerHands::Generation(h) && len(sub(at, handWas[h])) < 0.4f;
    V3 v = same && dt > 1e-4f ? mul(sub(at, handWas[h]), 1 / dt) : v3(0, 0, 0);
    handWas[h] = at, handKnown[h] = true, handGen[h] = PlayerHands::Generation(h);
    bool trigger = PlayerInput::Trigger(h), pressed = trigger && !triggerWas[h];
    triggerWas[h] = trigger;
    if (len(flat(at)) < 0.95f) {
      for (int i = 0; i < (int)baubles.size(); i++) {
        auto& b = baubles[i];
        float gap = len(sub(at, TreePlay::Ball(b.hang, b.swing))) - TreeShape::kBaubleR;
        if (gap > TreePlay::kLeave) b.on[h] = false;
        else if (gap < TreePlay::kTouch && !b.on[h]) {
          b.on[h] = true;
          if (same) HitBauble(i, at, v, h);
        }
      }
      float star = len(sub(at, v3(0, TreeShape::kStarY, 0)));
      if (star > TreePlay::kStarLeave) starOn[h] = false;
      else if (star < TreePlay::kStarTouch && !starOn[h]) {
        starOn[h] = true;
        if (same) NextLights(h);
      }
      continue;
    }
    starOn[h] = false;
    if (ours[h] && trigger) MenuLaser::BlockClicks(h);
    else ours[h] = false;
    if (!free || (trigger && !pressed)) continue;
    V3 from, way;
    float away = 0;
    int hit = AimedAt(o, d, from, way, &away);
    if (hit == TreePlay::kNothing) continue;
    if (MenuLaser::OnMenu(h, away)) {
      if (pressed) ((void)0);
      continue;
    }
    if (pressed && MenuLaser::ModalOpen()) {
      continue;
    }
    if (!pressed) {
      MenuLaser::BlockClicks(h);
      continue;
    }
    ours[h] = true;
    MenuLaser::BlockClicks(h);
    if (hit == TreePlay::kStar) NextLights(h);
    else HitBauble(hit, from, mul(way, 0.9f), h);
  }
}

void Step(float dt) {
  bool on = sofaGo && sofaGo->get_activeInHierarchy() && Context::Current() == GameContext::Menu && !Song::Current().active && Wanted() && (up || !waits);
  if (on != up) {
    if (on && !Build()) return;
    up = on;
    if (root) root->SetActive(on && !hidden);
    handKnown[0] = handKnown[1] = false, triggerWas[0] = triggerWas[1] = true;
    if (on) ((void)0);
  }
  if (!up || !root) return;
  clock_ += dt;
  Hands(dt);
  for (auto& b : baubles) {
    if (b.swing.Still() || !b.t) continue;
    b.swing.Step(dt);
    b.t->set_localRotation(TreePlay::Turn(b.hang, b.swing));
  }
  if (mode == TreePlay::kTwinkle && (blinkTimer -= dt) <= 0) blinkTimer = 0.05f, PaintLights(false);
  if (starGrow > 0 && starT) {
    starGrow = std::max(0.0f, starGrow - dt / 0.45f);
    float k = 1 + 0.22f * std::sin(starGrow * PI) * starGrow;
    starT->set_localScale(v3(k, k, k));
  }
}
}

void Install() {
  Context::Subscribe([](GameContext, GameContext now) {
    if (now != GameContext::Menu || keeperGo) return;
    Guard("Christmas tree install", [&] {
      auto go = GameObject::New_ctor("PalSaberChristmasTreeKeeper");
      UnityEngine::Object::DontDestroyOnLoad(go);
      go->AddComponent<ChristmasTreeKeeper*>();
      keeperGo = go;
    });
  });
}

void BesideSofa(GameObject* sofa) {
  sofaGo = sofa;
  if (!sofa) return;
  V3 at = sofa->get_transform()->get_position();
  foot = TreeShape::Spot(at.x);
  turn = Q::LookRotation(norm(mul(foot, -1)), v3(0, 1, 0));
  handKnown[0] = handKnown[1] = false;
  if (!Wanted() || !Build()) return;
  root->get_transform()->SetPositionAndRotation(foot, turn);
}

void Tick(float dt) {
  if (root && !up) root->get_transform()->SetPositionAndRotation(foot, turn);
  Step(dt);
  if (root && up) {
    V3 p = root->get_transform()->get_position();
    if (len(sub(p, foot)) > 0.001f) root->get_transform()->SetPositionAndRotation(foot, turn);
  }
}

bool Wanted() { return Festive::Decorated("tree", getPluginConfig().FestiveOutfits.GetValue()); }
bool PointedAt(V3 from, V3 way) {
  V3 a, b;
  return up && AimedAt(from, way, a, b) != TreePlay::kNothing;
}
bool Where(V3& f) {
  if (!up || !root) return false;
  return f = foot, true;
}
void Wait(bool chairThere) { waits = chairThere; }
bool WantsAnswer() { return up && UnityEngine::Time::get_realtimeSinceStartup() < answerUntil; }
void Answered() { answerUntil = -1; }
bool LastTouch(V3& at) { return at = touchedAt, up && touches > 0; }
V3 StarAt() { return World(v3(0, TreeShape::kStarY, 0)); }
int NearestBauble(V3 to) {
  int best = -1;
  float d = 1e9f;
  for (int i = 0; up && i < (int)baubles.size(); i++)
    if (float l = len(sub(World(baubles[i].hang), to)); l < d) d = l, best = i;
  return best;
}
bool BaubleAt(int i, V3& at) {
  if (!up || i < 0 || i >= (int)baubles.size()) return false;
  return at = World(TreePlay::Ball(baubles[i].hang, baubles[i].swing)), true;
}
void HangCrooked(int i) {
  if (i < 0 || i >= (int)baubles.size()) return;
  baubles[i].swing.rest = i % 2 ? 0.45f : -0.45f;
}
void SetRight(int i, bool jingle) {
  if (i < 0 || i >= (int)baubles.size()) return;
  auto& s = baubles[i].swing;
  s.rest = 0, s.Push(0.5f, s.side > 0 ? -1.2f : 1.2f);
  if (jingle) SoftSounds::Jingle(World(TreePlay::Ball(baubles[i].hang, s)), 0.4f, baubles[i].tune);
}

}

void PalSaber::ChristmasTreeKeeper::Update() {
  Guard("Christmas tree", [&] { ChristmasTree::Tick(std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f)); });
}
