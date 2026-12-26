#include "Core/Paths.hpp"
#include "Npc/PhotoWall.hpp"
#include "Npc/MenuBlocks.hpp"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>

#include "Core/Context.hpp"
#include "Core/Milestones.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "VRUIControls/VRGraphicRaycaster.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"
#include "Npc/Content.hpp"
#include "Npc/PhotoStore.hpp"
#include "Npc/Photos.hpp"
#include "Npc/PropPaint.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/FilterMode.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/TextureWrapMode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/Thread.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "custom-types/shared/macros.hpp"
#include "logging.hpp"

DECLARE_CLASS_CODEGEN(PalSaber, PhotoWallKeeper, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_METHOD(void, Update);
};
DEFINE_TYPE(PalSaber, PhotoWallKeeper);

namespace PalSaber::PhotoWall {
using namespace M;
using UnityEngine::GameObject;
using UnityEngine::Material;
namespace {
constexpr int kW = PhotoFile::kWidth / 2, kH = PhotoFile::kHeight / 2;
constexpr float kBoardW = 0.52f, kBoardH = 0.48f, kBoardY = 1.22f, kPicW = 0.13f, kPicH = 0.195f;
constexpr float kWideScale = 0.75f;
float PicW(bool wide) { return wide ? kPicH * kWideScale : kPicW; }
float PicH(bool wide) { return wide ? kPicW * kWideScale : kPicH; }
float FrameW(bool wide) { return PicW(wide) + 0.018f; }
float FrameH(bool wide) { return PicH(wide) + 0.045f; }

struct Got {
  int id = 0;
  std::vector<uint8_t> rgb;
  bool wide = false;
};
struct Shared {
  std::mutex m;
  bool listed = false;
  std::vector<int> kept;
  std::vector<Got> done;
  std::atomic<bool> busy{false};
};
std::shared_ptr<Shared> shared = std::make_shared<Shared>();

SafePtrUnity<GameObject> keeperGo, root, chair, sofa;
SafePtrUnity<Material> corkMat, woodMat, frameMat, pinMat, photoBase;
struct Slot {
  SafePtrUnity<GameObject> frame, pic, pin;
  bool wide = false, nextWide = false;
  SafePtrUnity<Material> mat;
  SafePtrUnity<UnityEngine::Texture2D> tex;
  int id = 0;
  int shown = 0;
  float tilt = 0;
  float point = 0;
  float lift = 0;
  float upFor = 0;
  SafePtrUnity<UnityEngine::Texture2D> nextTex;
  int staged = 0;
  float swapT = -1, swapLen = 1.4f, newTilt = 0;
  bool posed = false;
};
Slot slots[kSlots];
Swap plan;
constexpr float kRotateAfter = 420;
std::vector<int> want;
std::vector<int> bad;
float askTimer = 0;
bool wantLoaded = false;
float findTimer = 0, lookTimer = 0, listTimer = 0;
V3 spot{0, 0, 0}, facing{0, 0, 1};
bool placed = false;
int lastTicked = 0;

float Real() { return UnityEngine::Time::get_realtimeSinceStartup(); }

Material* Plain(UnityEngine::Color c) {
  for (auto name : {"Standard", "Legacy Shaders/Diffuse"}) {
    auto s = UnityEngine::Shader::Find(name);
    if (!s) continue;
    auto m = Material::New_ctor(s);
    m->set_color(c);
    UnityEngine::Object::DontDestroyOnLoad(m);
    return m;
  }
  return nullptr;
}
Material* PhotoMaterial() {
  if (!photoBase) {
    if (auto phone = Content::Prop("phone"))
      if (auto r = phone->GetComponent<UnityEngine::Renderer*>()) {
        auto mats = r->get_sharedMaterials();
        if (mats.size() > 1 && mats[1]) photoBase = mats[1];
      }
    if (!photoBase) photoBase = Plain({1, 1, 1, 0});
  }
  if (!photoBase) return nullptr;
  auto m = Material::New_ctor(photoBase.ptr());
  m->set_color({1, 1, 1, 0});
  UnityEngine::Object::DontDestroyOnLoad(m);
  return m;
}
GameObject* Piece(UnityEngine::PrimitiveType type, char const* name, UnityEngine::Transform* parent, Material* mat) {
  auto go = GameObject::CreatePrimitive(type);
  if (auto c = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(c);
  go->set_name(name);
  go->get_transform()->SetParent(parent, false);
  if (mat) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(mat);
  return go;
}

V3 SlotAt(int i) {
  if (i < 3) return v3((i - 1) * (kPicW + 0.03f), kBoardY + 0.115f, 0.016f);
  return v3((i == 3 ? -0.5f : 0.5f) * (kPicW + 0.05f), kBoardY - 0.12f, 0.016f);
}

void Shape(Slot& s) {
  float fw = FrameW(s.wide), fh = FrameH(s.wide);
  s.frame->get_transform()->set_localScale(v3(fw, fh, 0.003f));
  auto pt = s.pic->get_transform();
  pt->set_localScale(v3(PicW(s.wide) / fw, PicH(s.wide) / fh, 1));
  pt->set_localPosition(v3(0, 0.012f / fh, 0.6f));
  s.pin->get_transform()->set_localScale(v3(0.012f / fw, 0.012f / fh, 3));
  s.pin->get_transform()->set_localPosition(v3(0, 0.46f, 2.5f));
  s.posed = false;
}

void Build() {
  if (root) return;
  corkMat = PropPaint::Make({0.62f, 0.45f, 0.30f, 1});
  woodMat = PropPaint::Make({0.36f, 0.24f, 0.15f, 1});
  frameMat = PropPaint::Make({0.95f, 0.94f, 0.90f, 1});
  pinMat = PropPaint::Make({0.85f, 0.18f, 0.25f, 1});
  auto go = GameObject::New_ctor("PalSaberPhotoWall");
  UnityEngine::Object::DontDestroyOnLoad(go);
  root = go;
  auto t = go->get_transform();
  for (float s : {-1.0f, 1.0f}) {
    auto leg = Piece(UnityEngine::PrimitiveType::Cube, "Leg", t, woodMat.ptr());
    auto lt = leg->get_transform();
    lt->set_localScale(v3(0.025f, 1.45f, 0.025f));
    lt->set_localPosition(v3(s * 0.2f, 0.72f, -0.05f));
    lt->set_localRotation(euler(-6, 0, s * 3));
  }
  auto board = Piece(UnityEngine::PrimitiveType::Cube, "Board", t, corkMat.ptr());
  board->get_transform()->set_localScale(v3(kBoardW, kBoardH, 0.025f));
  board->get_transform()->set_localPosition(v3(0, kBoardY, 0));
  for (int i = 0; i < kSlots; i++) {
    auto& s = slots[i];
    s.tilt = Rng::Jitter(6), s.posed = false;
    s.frame = Piece(UnityEngine::PrimitiveType::Cube, "Polaroid", t, frameMat.ptr());
    s.pic = Piece(UnityEngine::PrimitiveType::Quad, "Picture", s.frame->get_transform().ptr(), nullptr);
    s.pic->get_transform()->set_localRotation(euler(0, 180, 0));
    s.pin = Piece(UnityEngine::PrimitiveType::Sphere, "Pin", s.frame->get_transform().ptr(), pinMat.ptr());
    Shape(s);
    s.frame->SetActive(false);
  }
  go->SetActive(false);
}

void Look(std::vector<int> load) {
  if (shared->busy.exchange(true)) return;
  bool started = Detached("Photo wall: reading the kept pictures", [sh = shared, load = std::move(load), kept = Paths::Data() + "photos/kept/"] {
    struct Done {
      std::shared_ptr<Shared> s;
      ~Done() { s->busy = false; }
    } done{sh};
    std::vector<int> ids;
    std::error_code e;
    for (std::filesystem::directory_iterator it(kept, e), end; !e && it != end; it.increment(e)) {
      std::string n = it->path().filename().string();
      int id = 0;
      char back[32];
      if (std::sscanf(n.c_str(), "photo_%d.png", &id) != 1 || id <= 0) continue;
      std::snprintf(back, sizeof back, "photo_%05d.png", id);
      if (n == back) ids.push_back(id);
    }
    std::vector<Got> got;
    for (int id : load) {
      char name[32];
      std::snprintf(name, sizeof name, "photo_%05d.png", id);
      PhotoFile::Bytes file, rgb;
      bool wide = false, ok = ReadUpTo(kept + name, PhotoStore::kMaxFile, file) == PalSaber::Read::Ok && PhotoFile::Decode(file, rgb, &wide);
      got.push_back({id, ok ? Halve(rgb, PhotoFile::W(wide), PhotoFile::H(wide)) : std::vector<uint8_t>{}, wide});
    }
    std::lock_guard l(sh->m);
    sh->kept = std::move(ids), sh->listed = true;
    for (auto& g : got) sh->done.push_back(std::move(g));
  });
  if (!started) shared->busy = false;
}

void Place() {
  float sx = sofa ? sofa->get_transform()->get_position().x : 0, cx = chair ? chair->get_transform()->get_position().x : 0;
  float gap = -99;
  for (float round : {100.0f, 104.0f, 108.0f, 112.0f, 116.0f}) {
    V3 at = Spot(sx, cx, round), way = norm(flat(sub(v3(0, 0, 0.3f), at)));
    float g = MenuBlocks::Gap(MenuBlocks::Board(at, std::atan2(way.x, way.z) * RAD), MenuBlocks::Now());
    if (g > gap) gap = g, spot = at, facing = way;
    if (g >= MenuBlocks::kWallGap) break;
  }
  root->get_transform()->set_position(spot);
  root->get_transform()->set_rotation(Q::LookRotation(facing, v3(0, 1, 0)));
  placed = true;
}

bool IsBad(int id) { return std::find(bad.begin(), bad.end(), id) != bad.end(); }
std::vector<int> Missing() {
  std::vector<int> out;
  for (int i = 0; i < kSlots && i < (int)want.size(); i++)
    if (want[i] > 0 && slots[i].shown != want[i] && !IsBad(want[i])) out.push_back(want[i]);
  if (plan.slot >= 0 && slots[plan.slot].staged != plan.id && !IsBad(plan.id)) out.push_back(plan.id);
  return out;
}

UnityEngine::Texture2D* NewTexture(bool wide) {
  auto t = UnityEngine::Texture2D::New_ctor(wide ? kH : kW, wide ? kW : kH, UnityEngine::TextureFormat::RGB24, false);
  t->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  t->set_wrapMode(UnityEngine::TextureWrapMode::Clamp);
  t->set_filterMode(UnityEngine::FilterMode::Bilinear);
  return t;
}
void Fit(SafePtrUnity<UnityEngine::Texture2D>& t, bool& isWide, bool wide) {
  if (t && isWide != wide) UnityEngine::Object::Destroy(t.ptr()), t = (UnityEngine::Texture2D*)nullptr;
  if (!t) t = NewTexture(wide);
  isWide = wide;
}
void Stage(Slot& s, Got const& g) {
  if (g.rgb.size() != (size_t)kW * kH * 3) return;
  Fit(s.nextTex, s.nextWide, g.wide);
  s.nextTex->LoadRawTextureData(System::IntPtr((void*)g.rgb.data()), (int)g.rgb.size());
  s.nextTex->Apply(false);
  s.staged = g.id;
}

void Show(Slot& s, Got const& g) {
  if (!s.mat) {
    s.mat = PhotoMaterial();
    if (s.mat) s.pic->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(s.mat.ptr());
  }
  if (g.rgb.size() != (size_t)kW * kH * 3 || !s.mat) return;
  bool was = s.wide;
  Fit(s.tex, s.wide, g.wide);
  if (s.wide != was) Shape(s);
  s.tex->LoadRawTextureData(System::IntPtr((void*)g.rgb.data()), (int)g.rgb.size());
  s.tex->Apply(false);
  s.mat->set_mainTexture(s.tex.ptr());
  s.shown = g.id, s.upFor = 0;
}

void SwapIn(int i) {
  auto& s = slots[i];
  if (!s.nextTex || !s.mat || s.staged != plan.id) return;
  UnityEngine::Texture2D* was = s.tex ? s.tex.ptr() : nullptr;
  s.tex = s.nextTex.ptr();
  s.nextTex = was;
  std::swap(s.wide, s.nextWide);
  if (s.wide != s.nextWide) Shape(s);
  s.mat->set_mainTexture(s.tex.ptr());
  want[i] = s.shown = plan.id, s.staged = 0, s.upFor = 0, s.tilt = s.newTilt;
  plan = Swap{};
}

void Arrange(float dt) {
  for (int i = 0; i < kSlots; i++) {
    auto& s = slots[i];
    bool on = i < (int)want.size() && s.shown == want[i] && s.shown > 0;
    if (s.frame->get_activeSelf() != on) s.frame->SetActive(on);
    if (!on) {
      s.swapT = -1, s.posed = false;
      continue;
    }
    s.upFor += dt;
    s.point = std::max(0.0f, s.point - dt);
    s.lift += ((s.point > 0 ? 1.0f : 0.0f) - s.lift) * std::min(1.0f, dt * 5);
    if (s.lift < 0.001f && s.point <= 0 && s.lift != 0) s.lift = 0;
    SwapPose sw;
    float tilt = s.tilt;
    if (s.swapT >= 0) {
      s.swapT += dt;
      float u = s.swapT / s.swapLen;
      sw = SwapAt(u);
      if (sw.newOn && plan.slot == i) SwapIn(i);
      if (!sw.newOn) tilt = s.tilt * (1 - sw.off);
      else tilt = s.tilt * (1 - sw.off) + std::sin(u * 26) * 2.5f * sw.off * (1 - u);
      if (u >= 1) s.swapT = -1, sw = SwapPose{};
    }
    bool still = s.swapT < 0 && s.point <= 0 && s.lift == 0;
    if (still && s.posed) continue;
    auto ft = s.frame->get_transform();
    float k = std::max(smoothstep(s.lift), sw.off);
    V3 at = SlotAt(i);
    at.z += 0.03f * smoothstep(s.lift) + 0.09f * sw.off;
    ft->set_localPosition(at);
    ft->set_localRotation(euler(0, sw.turn, s.swapT >= 0 ? tilt : tilt * (1 - 0.7f * k)));
    float grow = 1 + 0.12f * smoothstep(s.lift) + 0.04f * sw.off;
    ft->set_localScale(v3(FrameW(s.wide) * grow, FrameH(s.wide) * grow, 0.003f));
    s.posed = still;
  }
}

void Merge(std::vector<int> kept) {
  std::erase_if(kept, [](int id) { return IsBad(id); });
  auto in = [](std::vector<int> const& v, int id) { return std::find(v.begin(), v.end(), id) != v.end(); };
  bool empty = std::none_of(want.begin(), want.end(), [](int id) { return id > 0; });
  std::vector<int> next;
  if (empty) {
    std::vector<uint32_t> rolls;
    for (int i = 0; i < kSlots; i++) rolls.push_back((uint32_t)Rng::RangeInt(0, 1 << 30));
    next = Choose(kept, rolls);
  } else {
    next = want;
    next.resize(kSlots, 0);
    for (int& id : next)
      if (id > 0 && !in(kept, id)) id = 0;
    std::vector<int> off;
    for (int id : kept)
      if (!in(next, id)) off.push_back(id);
    std::sort(off.rbegin(), off.rend());
    size_t o = 0;
    for (int& id : next)
      if (id <= 0 && o < off.size()) id = off[o++];
    while (!next.empty() && next.back() <= 0) next.pop_back();
  }
  if (next != want) ((void)0);
  want = std::move(next);
  if (plan.slot >= 0 && (plan.slot >= (int)want.size() || want[plan.slot] != plan.over || !in(kept, plan.id) || in(want, plan.id))) {
    if (plan.slot < kSlots) slots[plan.slot].swapT = -1;
    plan = Swap{};
  }
  if (plan.slot < 0 && (int)want.size() == kSlots) {
    std::vector<float> up;
    for (int i = 0; i < kSlots; i++) up.push_back(slots[i].upFor);
    plan = PlanSwap(want, up, kept, bad, true, kRotateAfter, (uint32_t)Rng::RangeInt(0, 1 << 30));
    if (plan.slot >= 0) ((void)0);
  }
}

void Step(float dt) {
  if (!chair && Context::Current() == GameContext::Menu && (findTimer -= dt) <= 0) {
    findTimer = 2;
    if (auto c = GameObject::Find("PalSaberChair")) chair = c;
    if (auto s = GameObject::Find("PalSaberSofa")) sofa = s;
  }
  bool on = chair && chair->get_activeInHierarchy() && Context::Current() == GameContext::Menu;
  if (!on) {
    if (root && root->get_activeSelf()) root->SetActive(false), placed = false;
    return;
  }
  Build();
  if (!root) return;
  if (!placed) Place();
  if (!root->get_activeSelf()) root->SetActive(true);
  if (!wantLoaded && (lookTimer -= dt) <= 0) {
    lookTimer = 0.25f;
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    V3 to = sub(add(spot, v3(0, kBoardY, 0)), head);
    if (len(to) > 0.1f && dot(norm(fwd), norm(to)) > 0.35f) wantLoaded = true;
  }
  {
    std::vector<Got> done;
    std::vector<int> kept;
    bool listed = false;
    {
      std::lock_guard l(shared->m);
      done.swap(shared->done);
      if (shared->listed) kept = shared->kept, listed = true, shared->listed = false;
    }
    if (listed) Merge(std::move(kept));
    for (auto& g : done) {
      int id = g.id;
      if (g.rgb.empty()) {
        if (!IsBad(id)) WARN("Photo wall: picture {} unreadable: ignored", id), bad.push_back(id), listTimer = 0;
        if (plan.id == id) plan = Swap{};
        continue;
      }
      for (int i = 0; i < kSlots && i < (int)want.size(); i++)
        if (want[i] == id) Show(slots[i], g);
      if (plan.slot >= 0 && plan.id == id && slots[plan.slot].swapT < 0) Stage(slots[plan.slot], g);
    }
  }
  askTimer += dt;
  if ((listTimer -= dt) <= 0 && !shared->busy) {
    listTimer = 90, askTimer = 0;
    Look(wantLoaded ? Missing() : std::vector<int>{});
  } else if (wantLoaded && !shared->busy && askTimer > 2 && !Missing().empty()) {
    askTimer = 0;
    Look(Missing());
  }
  Arrange(dt);
}
}

void Install() {
  Context::Subscribe([](GameContext, GameContext now) {
    if (now != GameContext::Menu || keeperGo) return;
    Guard("Photo wall install", [&] {
      auto go = GameObject::New_ctor("PalSaberPhotoWallKeeper");
      UnityEngine::Object::DontDestroyOnLoad(go);
      go->AddComponent<PhotoWallKeeper*>();
      keeperGo = go;
    });
  });
}

SafePtrUnity<GameObject> note, noteScreen;
SafePtrUnity<UnityEngine::Component> noteText;
SafePtrUnity<Material> paperMat;
std::string noteShown;
float noteTimer = 0;
constexpr float kNoteW = 0.105f, kNoteH = 0.06f, kNoteScale = 0.2f;
void MakeNote() {
  auto t = root->get_transform();
  V3 at = v3(kBoardW / 2 - 0.02f, kBoardY - 0.13f, 0.024f);
  float tilt = 7;
  paperMat = PropPaint::Make({0.98f, 0.95f, 0.80f, 1});
  auto card = Piece(UnityEngine::PrimitiveType::Cube, "MilestoneNote", t, paperMat.ptr());
  card->get_transform()->set_localScale(v3(kNoteW, kNoteH, 0.002f));
  card->get_transform()->set_localPosition(at);
  card->get_transform()->set_localRotation(euler(0, 0, tilt));
  auto pin = Piece(UnityEngine::PrimitiveType::Sphere, "Pin", card->get_transform().ptr(), pinMat.ptr());
  pin->get_transform()->set_localScale(v3(0.011f / kNoteW, 0.011f / kNoteH, 4));
  pin->get_transform()->set_localPosition(v3(0, 0.38f, 3));
  note = card;
  float w = kNoteW / (0.02f * kNoteScale), h = kNoteH / (0.02f * kNoteScale);
  auto fs = BSML::Lite::CreateFloatingScreen({w, h}, v3(0, 0, 0), v3(0, 0, 0), 0, false, false);
  auto ft = fs->get_transform();
  ft->SetParent(t, false);
  ft->set_localScale(mul(ft->get_localScale(), kNoteScale));
  ft->set_localPosition(add(at, v3(0, -0.004f, 0.0025f)));
  ft->set_localRotation(euler(0, 180, -tilt));
  auto text = BSML::Lite::CreateText(ft, "", TMPro::FontStyles::Italic, h * 0.3f, {0, 0}, {w - 1.5f, h - 1});
  text->set_alignment(TMPro::TextAlignmentOptions::Center);
  text->set_enableWordWrapping(false);
  text->set_richText(false);
  text->set_color({0.25f, 0.17f, 0.10f, 1});
  if (auto ray = fs->get_gameObject()->GetComponent<VRUIControls::VRGraphicRaycaster*>()) ray->set_enabled(false);
  noteScreen = fs->get_gameObject();
  noteText = text;
}
void NoteTick(float dt) {
  if ((noteTimer -= dt) > 0 || !root || !root->get_activeSelf()) return;
  noteTimer = 2;
  std::string text;
  bool on = Milestones::CardNow(text);
  if (on && !note) MakeNote();
  if (!note) return;
  if (on && text != noteShown && noteText) reinterpret_cast<HMUI::CurvedTextMeshPro*>(noteText.ptr())->set_text(text), noteShown = text;
  if (note->get_activeSelf() != on) note->SetActive(on), noteScreen->SetActive(on);
}

void Tick(float dt) {
  Step(dt);
  NoteTick(dt);
}

bool Where(V3& middle, V3& face) {
  if (!root || !root->get_activeSelf() || want.empty()) return false;
  middle = add(spot, v3(0, kBoardY, 0)), face = facing;
  return true;
}
int Pictures() {
  int n = 0;
  for (int i = 0; i < kSlots && i < (int)want.size(); i++) n += slots[i].shown == want[i] && want[i] > 0;
  return n;
}
bool Picture(int i, V3& at) {
  int n = 0;
  for (int k = 0; k < kSlots && k < (int)want.size(); k++) {
    if (slots[k].shown != want[k] || want[k] <= 0) continue;
    if (n++ != i) continue;
    at = slots[k].frame->get_transform()->get_position();
    return true;
  }
  return false;
}
int PictureId(int i) {
  int n = 0;
  for (int k = 0; k < kSlots && k < (int)want.size(); k++) {
    if (slots[k].shown != want[k] || want[k] <= 0) continue;
    if (n++ == i) return want[k];
  }
  return 0;
}
void Point(int i, float seconds) {
  int n = 0;
  for (int k = 0; k < kSlots && k < (int)want.size(); k++) {
    if (slots[k].shown != want[k] || want[k] <= 0) continue;
    if (n++ == i) slots[k].point = seconds;
  }
}
void Prepare() { wantLoaded = true; }

int Waiting() { return plan.slot < 0 ? 0 : plan.fresh ? 2 : 1; }
bool SwapReady(int& i) {
  if (plan.slot < 0 || plan.slot >= (int)want.size() || slots[plan.slot].staged != plan.id) return false;
  if (slots[plan.slot].shown != want[plan.slot] || want[plan.slot] <= 0 || want[plan.slot] != plan.over) return false;
  int n = 0;
  for (int k = 0; k < plan.slot; k++) n += slots[k].shown == want[k] && want[k] > 0;
  i = n;
  return true;
}
bool StartSwap(float seconds) {
  int i;
  if (Swapping() || !SwapReady(i)) return false;
  auto& s = slots[plan.slot];
  s.swapT = 0, s.swapLen = std::max(0.6f, seconds), s.newTilt = Rng::Jitter(6), s.point = 0;
  return true;
}
bool Swapping() {
  for (auto& s : slots)
    if (s.swapT >= 0) return true;
  return false;
}

}

void PalSaber::PhotoWallKeeper::Update() {
  Guard("Photo wall", [&] { PhotoWall::Tick(UnityEngine::Time::get_unscaledDeltaTime()); });
}
