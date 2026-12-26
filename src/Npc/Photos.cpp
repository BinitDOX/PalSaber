#include "Core/Paths.hpp"
#include "Core/Seal.hpp"
#include "Core/SealedFiles.hpp"

#include <atomic>
#include <map>
#include <sstream>
#include "Npc/Photos.hpp"
#include "Npc/PlayerInput.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/PhotoUpright.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/StickMan.hpp"
#include "UnityEngine/AudioClip.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "Npc/VoiceLevel.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/CameraClearFlags.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/RenderTexture.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/StereoTargetEyeMask.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/Vector2.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Photos {
using namespace M;
using GlobalNamespace::OVRInput;
using UnityEngine::GameObject;
using UnityEngine::Material;

namespace {
constexpr float kScreenW = 0.0630f, kScreenH = 0.1380f, kFace = 0.0048f;
constexpr float kPhotoH = kScreenW * PhotoFile::kHeight / PhotoFile::kWidth;
constexpr float kGrab = 0.17f;
constexpr int kReadAfter = 3;
constexpr float kLiveEvery = 0.1f;
constexpr float kLiveFar = 30;
constexpr float kLiveNear = 8;

PhotoStore* store = nullptr;
bool opened = false;

SafePtrUnity<GameObject> camGo, man;
SafePtrUnity<UnityEngine::Camera> cam;
SafePtrUnity<UnityEngine::RenderTexture> view;
SafePtrUnity<UnityEngine::RenderTexture> liveView;
SafePtrUnity<UnityEngine::RenderTexture> viewWide, liveWide;
bool shotWide = false;
bool liveIsWide = false;
int liveMask = 0;
std::chrono::steady_clock::time_point liveLast;
bool shotOnScreen = false;
int liveDrawn = 0, liveSkipped = 0;
float liveMs = 0, liveMost = 0;
SafePtrUnity<UnityEngine::Texture2D> pages[2];
bool pageWide[2] = {false, false};
SafePtrUnity<GameObject> limbs[StickMan::kLimbs], dots[StickMan::kDots];
SafePtrUnity<GameObject> back, sheet[2];
SafePtrUnity<Material> sheetMat[2], backMat;
SafePtrUnity<GameObject> speaker;
SafePtrUnity<UnityEngine::AudioClip> click;

bool wanted = false, yours = false;
PhotoWho::Tag shotTag;
V3 herHead{0, 0, 0};
bool herHeadKnown = false;
int reading = 0;
int lastTaken = 0;
float readWait = 0;
float drawMs = 0, readMs = 0, longest = 0;
int watching = 0;
std::chrono::steady_clock::time_point lastFrame;
int open = 0, asked = 0, page = 0;
bool pageReady = false;
float slide = 1, flash = 0, markT = 0;
Mark mark = Mark::None;
bool live = false;
int menuFrames = 0;
constexpr int kMenuWarmAfter = 3;
float offer = 0;
int holder = -1, shots = 0;
bool selfie = false, full = false, gripWas[2] = {false, false}, near[2] = {false, false}, triggerWas = false, flipWas = false;
float openGrip = 0;
V3 heldAt{0, 0, 0};
Q heldTurn{0, 0, 0, 1};
Wish wish = Wish::None;

float Ms(std::chrono::steady_clock::time_point since) {
  return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - since).count();
}
bool Quiet(float seconds) {
  auto s = Song::Current();
  if (!s.active || s.paused) return true;
  float speed = std::max(0.3f, s.songSpeed), from = s.time - 0.06f * speed;
  return Song::TimeToNextNote(from) >= (0.06f + seconds) * speed;
}

GameObject* Piece(UnityEngine::PrimitiveType type, char const* name, UnityEngine::Transform* parent) {
  auto go = GameObject::CreatePrimitive(type);
  if (auto c = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(c);
  go->set_name(name);
  if (parent) go->get_transform()->SetParent(parent, false);
  else UnityEngine::Object::DontDestroyOnLoad(go);
  return go;
}
Material* Copy(Material* m, UnityEngine::Color c) {
  auto n = Material::New_ctor(m);
  n->set_color(c);
  UnityEngine::Object::DontDestroyOnLoad(n);
  return n;
}

void MakeCamera() {
  if (!view) {
    auto rt = UnityEngine::RenderTexture::New_ctor(PhotoFile::kWidth, PhotoFile::kHeight, 24);
    rt->set_antiAliasing(2);
    rt->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
    view = rt;
  }
  if (!liveView) {
    auto rt = UnityEngine::RenderTexture::New_ctor(PhotoFile::kWidth / 2, PhotoFile::kHeight / 2, 16);
    rt->set_antiAliasing(1);
    rt->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
    liveView = rt;
  }
  if (cam) return;
  auto go = GameObject::New_ctor("PalSaberPhoneCamera");
  UnityEngine::Object::DontDestroyOnLoad(go);
  auto c = go->AddComponent<UnityEngine::Camera*>();
  c->set_enabled(false);
  c->set_stereoTargetEye(UnityEngine::StereoTargetEyeMask::None);
  camGo = go, cam = c;
}
UnityEngine::RenderTexture* Target(bool liveFrame, bool wide) {
  if (!wide) return liveFrame ? liveView.ptr() : view.ptr();
  auto& rt = liveFrame ? liveWide : viewWide;
  if (!rt) {
    int w = PhotoFile::W(true), h = PhotoFile::H(true);
    auto t = liveFrame ? UnityEngine::RenderTexture::New_ctor(w / 2, h / 2, 16) : UnityEngine::RenderTexture::New_ctor(w, h, 24);
    t->set_antiAliasing(liveFrame ? 1 : 2);
    t->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
    rt = t;
  }
  return rt.ptr();
}

void MakeMan(Material* like) {
  if (man) return;
  auto root = GameObject::New_ctor("PalSaberStickman");
  UnityEngine::Object::DontDestroyOnLoad(root);
  root->SetActive(false);
  man = root;
  auto light = Copy(like, {0.96f, 0.96f, 0.98f, 0}), dark = Copy(like, {0.10f, 0.09f, 0.13f, 0});
  for (auto m : {light, dark}) {
    m->SetFloat("_OutlineWidth", m == light ? 0.006f : 0.0f);
    m->SetFloat("_Ambient", 0.6f);
  }
  auto t = root->get_transform();
  for (auto& l : limbs) {
    l = Piece(UnityEngine::PrimitiveType::Cylinder, "Limb", t);
    l->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(light);
  }
  auto kinds = StickMan::Make({}).dots;
  for (size_t i = 0; i < kinds.size() && i < StickMan::kDots; i++) {
    dots[i] = Piece(UnityEngine::PrimitiveType::Sphere, "Dot", t);
    dots[i]->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(kinds[i].dark ? dark : light);
  }
}

bool Hand(int h, V3& at, Q& turn, bool& grip) {
  auto c = PlayerHands::Get(h);
  if (!c) return false;
  auto t = c->get_transform();
  at = t->get_position(), turn = t->get_rotation();
  grip = PlayerInput::Grip(h);
  return true;
}

void PoseMan(float floorY) {
  StickMan::Input in;
  YourHead(in.head, in.forward);
  in.floorY = floorY;
  for (int h : {0, 1}) {
    Q q;
    bool g;
    in.hand[h] = Hand(h, in.handAt[h], q, g);
  }
  auto f = StickMan::Make(in);
  for (size_t i = 0; i < f.limbs.size() && i < StickMan::kLimbs; i++) {
    auto& l = f.limbs[i];
    if (!limbs[i]) continue;
    V3 d = sub(l.to, l.from);
    auto t = limbs[i]->get_transform();
    t->SetPositionAndRotation(lerp(l.from, l.to, 0.5f), len(d) > 1e-3f ? Q::FromToRotation(v3(0, 1, 0), d) : euler(0, 0, 0));
    t->set_localScale(v3(2 * l.radius, 0.5f * len(d), 2 * l.radius));
  }
  for (size_t i = 0; i < f.dots.size() && i < StickMan::kDots; i++) {
    if (!dots[i]) continue;
    auto t = dots[i]->get_transform();
    t->set_position(f.dots[i].at);
    t->set_localScale(mul(v3(1, 1, 1), 2 * f.dots[i].radius));
  }
}

void Draw(V3 from, Q turn, float fov, bool withYou, float floorY, bool liveFrame = false, bool wide = false) {
  auto main = UnityEngine::Camera::get_main();
  if (!cam || !main) return;
  auto target = Target(liveFrame, wide);
  if (!target) return;
  if (liveFrame) liveIsWide = wide;
  else shotWide = wide;
  int mask = main->get_cullingMask();
  cam->set_cullingMask(liveFrame && liveMask ? (mask & liveMask) : mask);
  cam->set_clearFlags(main->get_clearFlags());
  cam->set_backgroundColor(main->get_backgroundColor());
  cam->set_fieldOfView(fov);
  cam->set_nearClipPlane(0.06f);
  cam->set_farClipPlane(liveFrame ? kLiveFar : 80);
  camGo->get_transform()->SetPositionAndRotation(from, turn);
  bool shown = withYou && man;
  struct Off {
    bool on;
    ~Off() {
      try {
        if (on && man) man->SetActive(false);
        if (cam) cam->set_targetTexture(nullptr);
      } catch (...) {
      }
    }
  } off{shown};
  if (shown) PoseMan(floorY), man->SetActive(true);
  if (!liveFrame) {
    V3 you, fwd;
    YourHead(you, fwd);
    float tv = std::tan(fov * 0.5f * DEG);
    float th = tv * (wide ? (float)PhotoFile::kHeight / PhotoFile::kWidth : (float)PhotoFile::kWidth / PhotoFile::kHeight);
    auto in = [&](V3 p) {
      V3 d = rot(inv(turn), sub(p, from));
      return d.z > 0.15f && d.z < 8 && std::abs(d.y) <= tv * d.z + 0.08f && std::abs(d.x) <= th * d.z + 0.08f ? 1 : 0;
    };
    shotTag = {getPluginConfig().Character.GetValue(), yours, herHeadKnown ? in(herHead) : -1, shown ? in(you) : 0};
  }
  cam->set_targetTexture(target);
  cam->Render();
}

void LiveMask() {
  liveMask = 0;
  V3 head, fwd;
  YourHead(head, fwd);
  int near = 0, all = 0;
  auto rs = UnityEngine::Object::FindObjectsOfType<UnityEngine::Renderer*>();
  for (auto r : rs) {
    if (!r || !r->get_enabled()) continue;
    all++;
    auto b = r->get_bounds();
    V3 c = b.get_center(), e = b.get_extents();
    V3 d = v3(std::max(0.0f, std::abs(c.x - head.x) - e.x), std::max(0.0f, std::abs(c.y - head.y) - e.y), std::max(0.0f, std::abs(c.z - head.z) - e.z));
    if (len(d) > kLiveNear) continue;
    near++;
    liveMask |= 1 << r->get_gameObject()->get_layer();
  }
  if (man) liveMask |= 1 << man->get_layer();
  liveMask |= 1 << 5;
  if (!liveMask) liveMask = ~0;
}

bool ScreenSeen(V3 phone, Q turn) {
  V3 head, fwd;
  YourHead(head, fwd);
  V3 to = sub(phone, head);
  float d = len(to);
  if (d < 1e-3f) return true;
  to = mul(to, 1 / d);
  return dot(fwd, to) > 0.45f && dot(rot(turn, v3(0, 0, 1)), mul(to, -1)) > 0.15f;
}

void DrawFromHer(V3 phone, float floorY) {
  V3 head, fwd;
  YourHead(head, fwd);
  float tall = std::max(0.8f, head.y - floorY);
  V3 mid = v3(head.x, floorY + 0.54f * tall, head.z);
  V3 to = sub(mid, phone);
  float dist = std::max(0.5f, len(to));
  if (dist < 1.3f) mid.y = floorY + 0.72f * tall, to = sub(mid, phone);
  float half = dist < 1.3f ? 0.38f * tall : 0.60f * tall;
  float fov = std::clamp(2 * std::atan(half / dist) * RAD * Rng::Range(0.95f, 1.2f), 36.0f, 82.0f);
  to = add(norm(to), v3(Rng::Jitter(0.04f), Rng::Jitter(0.03f), Rng::Jitter(0.04f)));
  Q turn = qmul(look(to), euler(0, 0, Rng::Jitter(6)));
  Draw(add(phone, mul(norm(to), 0.09f)), turn, fov, true, floorY);
}
void DrawFromYou(V3 phone, Q turn, float floorY, bool liveFrame = false) {
  V3 out = rot(turn, v3(0, 0, 1)), up = rot(turn, v3(0, 1, 0));
  V3 lens = add(phone, mul(up, 0.052f)), fwd = selfie ? out : mul(out, -1);
  auto way = PhotoUpright::For(fwd, up, liveIsWide);
  Draw(add(lens, mul(out, selfie ? 0.02f : -0.03f)), Q::LookRotation(fwd, way.up), PhotoUpright::Fov(selfie, way.wide), selfie, floorY,
       liveFrame, way.wide);
}

void MakeClick() {
  if (!click) {
    constexpr int kRate = 44100, kN = kRate * 16 / 100;
    ArrayW<float> data(kN);
    unsigned seed = 12345;
    float low = 0, last = 0;
    for (int i = 0; i < kN; i++) {
      seed = seed * 1103515245u + 12345u;
      float n = ((seed >> 16) & 0x7fff) / 16384.0f - 1, t = i / (float)kRate, u = t - 0.065f;
      low += (n - low) * 0.35f;
      float high = n - last;
      last = n;
      float v = 0.55f * low * std::exp(-t * 150) + 0.10f * std::sin(2 * PI * 1900 * t) * std::exp(-t * 190);
      if (u > 0) v += 0.30f * high * std::exp(-u * 130) + 0.14f * std::sin(2 * PI * 2900 * u) * std::exp(-u * 160);
      data[i] = std::clamp(v, -1.0f, 1.0f);
    }
    auto clip = UnityEngine::AudioClip::Create("PalSaberShutter", kN, 1, kRate, false).unsafePtr();
    if (!clip || !clip->SetData(data, 0)) return;
    clip->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
    click = clip;
  }
  if (!speaker) {
    auto go = GameObject::New_ctor("PalSaberShutter");
    UnityEngine::Object::DontDestroyOnLoad(go);
    auto a = go->AddComponent<UnityEngine::AudioSource*>();
    a->set_playOnAwake(false);
    a->set_spatialBlend(1);
    a->set_dopplerLevel(0);
    a->set_minDistance(0.8f);
    a->set_maxDistance(8);
    a->set_priority(250);
    speaker = go;
  }
}
void Click(V3 at) {
  auto& c = getPluginConfig();
  if (!c.VoiceSounds.GetValue() || c.VoiceVolume.GetValue() <= 0.001f) return;
  MakeClick();
  if (!click || !speaker) return;
  speaker->get_transform()->set_position(at);
  auto a = speaker->GetComponent<UnityEngine::AudioSource*>();
  a->set_clip(click.ptr());
  a->set_volume(std::min(1.0f, 0.7f * Voice::Slider(c.VoiceVolume.GetValue())));
  a->Play();
}

UnityEngine::Texture2D* Page(int i, bool wide) {
  if (pages[i] && pageWide[i] != wide) {
    UnityEngine::Object::Destroy(pages[i].ptr());
    pages[i] = (UnityEngine::Texture2D*)nullptr;
  }
  if (!pages[i]) {
    auto t = UnityEngine::Texture2D::New_ctor(PhotoFile::W(wide), PhotoFile::H(wide), UnityEngine::TextureFormat::RGB24, false);
    t->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
    pages[i] = t, pageWide[i] = wide;
  }
  return pages[i].ptr();
}
UnityEngine::Texture2D* Page(int i) { return pages[i] ? pages[i].ptr() : Page(i, false); }

void ReadBack() {
  auto started = std::chrono::steady_clock::now();
  struct Active {
    UnityW<UnityEngine::RenderTexture> was = UnityEngine::RenderTexture::get_active();
    ~Active() { UnityEngine::RenderTexture::set_active(was); }
  } active;
  bool wide = shotWide;
  auto src = Target(false, wide);
  if (!src) return;
  auto tex = Page(1 - page, wide);
  UnityEngine::RenderTexture::set_active(src);
  tex->ReadPixels(UnityEngine::Rect(0, 0, PhotoFile::W(wide), PhotoFile::H(wide)), 0, 0);
  auto raw = tex->GetRawTextureData();
  if (raw.size() != PhotoFile::kBytes) return WARN("Photos: {} bytes instead of {}: discarded", raw.size(), PhotoFile::kBytes);
  readMs = Ms(started);
  lastTaken = store->Add(PhotoFile::Bytes(raw.begin(), raw.end()), yours, wide);
  if (lastTaken) {
    store->Took(lastTaken, shotTag);
  }
  if (yours || !lastTaken) return;
  tex->Apply(false);
  page = 1 - page, open = asked = lastTaken, pageReady = true, slide = 1, mark = Mark::None;
}

void MakeScreen(UnityEngine::Transform* phone) {
  if (back && sheet[0] && sheet[1]) return;
  auto mats = phone->GetComponent<UnityEngine::Renderer*>()->get_sharedMaterials();
  if (mats.size() < 2) return;
  auto quad = [&](float z) {
    auto q = Piece(UnityEngine::PrimitiveType::Quad, "PalSaberScreen", phone);
    auto t = q->get_transform();
    t->set_localPosition(v3(0, 0, z));
    t->set_localRotation(euler(0, 180, 0));
    q->SetActive(false);
    return q;
  };
  backMat = Copy(mats[1], {0.05f, 0.05f, 0.07f, 0});
  back = quad(kFace + 0.0010f);
  back->get_transform()->set_localScale(v3(kScreenW, kScreenH, 1));
  back->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(backMat.ptr());
  for (int i : {0, 1}) {
    sheetMat[i] = Copy(mats[1], {1, 1, 1, 0});
    sheet[i] = quad(kFace + 0.0016f);
    sheet[i]->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(sheetMat[i].ptr());
  }
}

void PutSheet(int i, UnityEngine::Texture* tex, float at, float from, float width, bool mirrored, float size, float bright,
              bool wide = false, float turn = 0) {
  bool on = tex && width > 0.01f && size > 0.02f;
  if (sheet[i]->get_activeSelf() != on) sheet[i]->SetActive(on);
  if (!on) return;
  auto t = sheet[i]->get_transform();
  bool across = std::abs(std::remainder(turn, 180.0f)) > 45;
  float aspect = (float)PhotoFile::W(wide) / PhotoFile::H(wide), boxW = across ? kScreenH : kScreenW, boxH = across ? kScreenW : kScreenH;
  float w = std::min(boxW, boxH * aspect), h = w / aspect;
  if (!wide && !across) w = kScreenW, h = kPhotoH;
  t->set_localPosition(v3(-(at + width / 2 - 0.5f) * w * size, 0, kFace + 0.0016f));
  t->set_localRotation(qmul(euler(0, 0, turn), euler(0, 180, 0)));
  t->set_localScale(v3(w * width * size, h * size, 1));
  auto m = sheetMat[i].ptr();
  m->set_mainTexture(tex);
  m->set_mainTextureScale({mirrored ? -width : width, 1});
  m->set_mainTextureOffset({mirrored ? 1 - from : from, 0});
  m->set_color({bright, bright, bright, 0});
}

void StepScreen(UnityEngine::Transform* phone, float dt) {
  int id;
  PhotoFile::Bytes rgb;
  bool wide = false;
  while (store->Loaded(id, rgb, &wide)) {
    if (id != asked) continue;
    if (live || reading > 0) {
      asked = open;
      continue;
    }
    auto tex = Page(1 - page, wide);
    tex->LoadRawTextureData(System::IntPtr(rgb.data()), (int)rgb.size());
    tex->Apply(false);
    page = 1 - page, open = id, slide = pageReady ? 0 : 1, pageReady = true, mark = Mark::None;
  }
  slide = std::min(1.0f, slide + dt / 0.28f);
  flash = std::max(0.0f, flash - dt / 0.22f);
  markT += dt;
  MakeScreen(phone);
  if (!back || !sheet[0] || !sheet[1]) return;
  bool on = live || pageReady;
  if (back->get_activeSelf() != on) back->SetActive(on);
  bool glows = mark == Mark::Kept && markT < 2.2f;
  backMat->set_color(glows ? UnityEngine::Color(1.0f, 0.45f, 0.65f, 0) : UnityEngine::Color(0.05f, 0.05f, 0.07f, 0));
  float bright = 1 + 2.5f * flash * flash;
  if (live) {
    bool fresh = liveView && !shotOnScreen, wide = fresh ? liveIsWide : shotWide;
    auto tex = Target(fresh, wide);
    float turn = PhotoUpright::ScreenTurn(rot(inv(phone->get_rotation()), v3(0, 1, 0)), wide);
    PutSheet(0, tex, 0, 0, 1, selfie, 1, bright, wide, turn);
    PutSheet(1, nullptr, 0, 0, 0, false, 0, 1);
    return;
  }
  float p = smoothstep(slide), size = mark == Mark::Deleted ? 1 - smoothstep(markT / 0.45f) : 1;
  PutSheet(0, pageReady ? Page(page) : nullptr, 1 - p, 0, p, false, size, bright, pageWide[page]);
  PutSheet(1, pageReady && p < 1 ? Page(1 - page) : nullptr, 0, p, 1 - p, false, 1, 1, pageWide[1 - page]);
}

void LetGo(char const* why) {
  if (holder < 0) return;
  holder = -1, live = false, openGrip = 0;
}

void StepHands(UnityEngine::Transform* phone, bool shown, float dt) {
  offer -= dt;
  V3 at = phone ? phone->get_position() : v3(0, 0, 0);
  bool trigger = false, flip = false;
  for (int h : {0, 1}) {
    V3 p;
    Q q;
    bool grip = false, found = Hand(h, p, q, grip);
    float d = found && shown ? len(sub(p, at)) : 9;
    bool may = offer > 0 && shown && holder < 0;
    if (may && !near[h] && d < kGrab) HandHaptics::Tap(h, false);
    near[h] = may && d < (near[h] ? kGrab + 0.05f : kGrab);
    bool was = std::exchange(gripWas[h], grip), pressed = grip && !was;
    if (near[h] && pressed && holder < 0) {
      holder = h, shots = 0, openGrip = 0;
      liveLast = {}, shotOnScreen = false, liveDrawn = liveSkipped = 0, liveMs = liveMost = 0;
      Guard("Photos live mask", [] { LiveMask(); });
      selfie = full = false;
      live = true;
      triggerWas = flipWas = true;
      near[0] = near[1] = false;
      HandHaptics::Tap(h, true);
    }
    if (holder != h) continue;
    if (found) {
      V3 fwd = rot(q, v3(0, 0, 1)), up = rot(q, v3(0, 1, 0));
      heldAt = add(p, add(mul(fwd, 0.02f), mul(up, 0.085f)));
      heldTurn = Q::LookRotation(mul(fwd, -1), up);
    }
    openGrip = found && grip ? 0 : openGrip + dt;
    trigger = PlayerInput::Trigger(h), flip = PlayerInput::Down(h, PlayerInput::Button::A);
  }
  if (holder < 0) return;
  if (openGrip > (PlayerHands::Get(holder) ? 0.12f : 0.8f)) return LetGo("released");
  if (offer <= 0 || !shown) return LetGo("offer ended");
  bool press = trigger && !triggerWas, turnIt = flip && !flipWas;
  triggerWas = trigger, flipWas = flip;
  if (turnIt) {
    selfie = !selfie;
    HandHaptics::Tap(holder, false);
  }
  if (press && !Shooting()) {
    if (!store->Room()) full = true;
    else wanted = yours = true;
  }
}

void Step(UnityEngine::Transform* phone, bool shown, float floorY, float dt) {
  StepHands(phone, shown, dt);
  if (watching > 0) {
    longest = std::max(longest, Ms(lastFrame));
    if (reading == 0 && --watching == 0) ((void)0);
  }
  if (reading > 1) reading--;
  else if (reading == 1 && ((readWait += dt) > 1.5f || Quiet(0.10f))) reading = 0, ReadBack();
  if (!shown || !phone) {
    if (wanted) ((void)0);
    wanted = false;
    return;
  }
  V3 at = phone->get_position();
  if (wanted && reading == 0) {
    wanted = false;
    auto started = std::chrono::steady_clock::now();
    if (yours && holder >= 0) DrawFromYou(at, phone->get_rotation(), floorY), shots++, shotOnScreen = true;
    else if (!yours) DrawFromHer(at, floorY);
    else return;
    drawMs = Ms(started), longest = 0, watching = 4;
    reading = kReadAfter, readWait = 0;
    flash = 1;
    Click(at);
    if (holder >= 0) HandHaptics::Tap(holder, true);
  } else if (live && reading == 0 && Ms(liveLast) >= 1000 * kLiveEvery) {
    liveLast = std::chrono::steady_clock::now();
    Q turn = phone->get_rotation();
    if (ScreenSeen(at, turn)) {
      auto started = std::chrono::steady_clock::now();
      DrawFromYou(at, turn, floorY, true), liveDrawn++, shotOnScreen = false;
      float ms = Ms(started);
      liveMs += ms, liveMost = std::max(liveMost, ms);
    }
    else liveSkipped++;
  }
  StepScreen(phone, dt);
}
}

std::atomic<bool> whoLocked{false};
void SealWho(PhotoStore& s) {
  s.readWho = [](std::string const& path, std::string& text) {
    auto r = Seal::Load(path);
    whoLocked = r.state == Seal::State::Locked;
    if (r.state == Seal::State::ReadOnly) return false;
    if (!whoLocked) text = r.text;
    return true;
  };
  s.writeWho = [](std::string const& path, std::string const& text) {
    if (!whoLocked) return Seal::Save(path, text);
    Seal::Update(path, [text](std::string const& stored) {
      std::map<int, std::string> lines;
      for (std::string const* from : {&stored, &text}) {
        std::istringstream in(*from);
        std::string line;
        PhotoWho::Tag tag;
        for (int id; std::getline(in, line);)
          if (PhotoWho::Read(line, id, tag)) lines[id] = line;
      }
      std::string all;
      for (auto& [id, line] : lines) all += line + "\n";
      return all;
    });
    return true;
  };
}

void Preload(UnityEngine::Transform* phone) {
  if (!store) store = new PhotoStore;
  if (!opened && !SealedFiles::Plain()) SealWho(*store);
  if (!opened && SealedFiles::SealedFolder())
    store->readWho = [](std::string const&, std::string&) { return false; },
    store->writeWho = [](std::string const&, std::string const&) { return false; };
  if (!std::exchange(opened, true)) store->Open(Paths::Data() + "photos/", [](std::string const& s) { });
  Guard("Photos::Preload", [&] {
    MakeCamera();
    MakeClick();
    Page(0), Page(1);
    if (!phone) return;
    MakeScreen(phone);
    auto mats = phone->GetComponent<UnityEngine::Renderer*>()->get_sharedMaterials();
    if (mats.size() > 0) MakeMan(mats[0]);
  });
}
PhotoStore& Store() {
  if (!store) store = new PhotoStore;
  return *store;
}
bool QuietFor(float seconds) { return Quiet(seconds); }
static std::string Scenery() {
  std::string found;
  Guard("Photos scenery", [&] {
    int n = UnityEngine::SceneManagement::SceneManager::get_sceneCount();
    for (int i = 0; i < n && found.empty(); i++) {
      std::string name = UnityEngine::SceneManagement::SceneManager::GetSceneAt(i).get_name();
      if (name.size() > 11 && name.compare(name.size() - 11, 11, "Environment") == 0) found = name;
    }
  });
  return found;
}
static std::vector<std::string> warmed;

bool WarmUpScenery(V3 from) {
  std::string here = Scenery();
  if (!here.empty() && std::find(warmed.begin(), warmed.end(), here) != warmed.end()) {
    return false;
  }
  if (!opened || !cam || !view || Shooting() || holder >= 0) return false;
  WarmUp(from);
  if (!here.empty()) warmed.push_back(here);
  return true;
}

void WarmUp(V3 from) {
  if (!opened || !cam || !view || Shooting() || holder >= 0) return;
  Guard("Photos warm-up", [&] {
    float floorY = 0;
    auto started = std::chrono::steady_clock::now();
    DrawFromHer(from, floorY);
  });
}
bool Shooting() { return wanted || reading > 0; }
bool CanTake() { return getPluginConfig().TakesPhotos.GetValue() && opened && store->Room() && !Shooting() && cam && view; }
int LastTaken() { return lastTaken; }

void HerHead(V3 at) { herHead = at, herHeadKnown = true; }
void YourHead(V3& at, V3& forward) {
  at = v3(0, 1.6f, 0), forward = v3(0, 0, 1);
  if (auto main = UnityEngine::Camera::get_main()) {
    auto t = main->get_transform();
    at = t->get_position(), forward = t->get_forward();
  }
}

bool Shoot() {
  if (!CanTake() || holder >= 0) return false;
  wanted = true, yours = false;
  return true;
}

void Open(int id) {
  if (!id || id == asked) return;
  asked = id;
  Store().Load(id);
}
int Opened() { return pageReady ? open : 0; }
void Close() { open = asked = 0, pageReady = false, mark = Mark::None; }
void Show(Mark m) { mark = m, markT = 0; }

void Offer() { offer = 0.3f; }
bool Offered() { return offer > 0; }
int Holder() { return holder; }
bool Near(int h) { return h >= 0 && h < 2 && (holder == h || near[h]); }
bool Selfie() { return holder >= 0 && selfie; }
void TakeBack() { LetGo("taken back"); }
int Shots() { return shots; }
bool Full() { return std::exchange(full, false); }
bool HeldPose(V3& at, Q& turn) {
  at = heldAt, turn = heldTurn;
  return holder >= 0;
}

void LateUpdate(UnityEngine::Transform* phone, bool shown, float floorY, float dt) {
  if (!opened) return;
  if (Context::Current() != GameContext::Menu) menuFrames = 0;
  else if (menuFrames <= kMenuWarmAfter && ++menuFrames == kMenuWarmAfter && cam && view && phone) {
    V3 head, fwd;
    YourHead(head, fwd);
    V3 at = phone->get_position();
    if (len(sub(at, head)) > 6) at = add(head, mul(norm(v3(fwd.x, 0, fwd.z + 1e-3f)), 1.2f)), at.y = head.y - 0.25f;
    WarmUp(at);
  }
  if (!shown && holder < 0 && reading == 0 && watching == 0 && !wanted && offer <= 0) return;
  struct Stamp {
    ~Stamp() { lastFrame = std::chrono::steady_clock::now(); }
  } stamp;
  Guard("Photos", [&] {
    if (shown && phone && !man) {
      auto mats = phone->GetComponent<UnityEngine::Renderer*>()->get_sharedMaterials();
      if (mats.size() > 0) MakeMan(mats[0]);
    }
    if (!cam || !view) MakeCamera();
    Step(phone, shown, floorY, dt);
  });
}

Wish TakeWish() { return std::exchange(wish, Wish::None); }
}
