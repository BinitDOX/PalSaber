#include "Core/PrivateLog.hpp"
#include "Npc/Tips.hpp"
#include "Interop/TriickSaber.hpp"
#include "Npc/TipCard.hpp"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#include "Config.hpp"
#include "Core/Characters.hpp"
#include "Core/Journal.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/Paths.hpp"
#include "GlobalNamespace/PauseController.hpp"
#include "GlobalNamespace/PauseMenuManager.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "HMUI/ImageView.hpp"
#include "Npc/Catch.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/Content.hpp"
#include "Npc/Photos.hpp"
#include "Npc/BubblePlace.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/SoftSounds.hpp"
#include "UI/SoftPanel.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Canvas.hpp"
#include "UnityEngine/FilterMode.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Sprite.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/TextureWrapMode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "UnityEngine/Vector3.hpp"
#include "UnityEngine/UI/Image.hpp"
#include "UnityEngine/Vector2.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Utils/Guard.hpp"
#include "Core/SealedFiles.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/Thread.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"
#include "logging.hpp"

namespace PalSaber::Tips {
using namespace M;
namespace {
std::string Path() { return Paths::Data() + "tips.json"; }
std::string JournalDir() { return Paths::Data() + "journal/"; }

constexpr float kUnit = 0.01f, kCardScale = 0.9f;
using namespace TipCard;
constexpr float kEdgeW = 0.4f;
constexpr int kOnTop = 32000;
constexpr float kTitleFont = 5.2f, kLineFont = 4.0f, kButtonFont = 3.8f;
constexpr float kNoteFont = 3.2f, kNoteH = 4.4f;
constexpr int kFrames = 20, kCols = 4, kFw = 192, kFh = 156;
constexpr float kTickFor = 1.5f;
constexpr float kAway = 1.4f, kBelow = 15;
constexpr float kAwayPause = 4;
constexpr float kPauseSettles = 0.6f;
constexpr float kBelowAsked = 10, kBesideAsked = 30;
constexpr float kOutOfView = 42, kOutFor = 1.0f, kGlideFor = 0.7f;
namespace SoftPanel = UI::SoftPanel;
const SoftPanel::Style kCardStyle{{0.105f, 0.122f, 0.200f, 0.85f}, {0.40f, 0.45f, 0.60f, 1}, 2.0f, kEdgeW};
const SoftPanel::Style kPicBoxStyle{{0.08f, 0.09f, 0.15f, 1}, {0, 0, 0, 0}, 1.2f, 0};
const SoftPanel::Style kButtonStyle{{0.20f, 0.25f, 0.42f, 1}, {0, 0, 0, 0}, 1.5f, 0};
const SoftPanel::Style kButtonHotStyle{{0.33f, 0.40f, 0.64f, 1}, {0, 0, 0, 0}, 1.5f, 0};
const UnityEngine::Color kTextC(1, 1, 1, 1), kLineC(0.85f, 0.87f, 0.92f, 1), kNoteC(0.98f, 0.85f, 0.45f, 1);

Book book;
bool ready = false;
std::atomic<bool> readOnly{false};
std::vector<std::string> early;
std::mutex fileLock;
std::atomic<bool> loadedFlag{false};
Book loadedBook;
std::map<std::string, int> loadedCounts;
bool countsWanted = false;

void Save() {
  if (!ready || readOnly) return;
  SealedFiles::Write(Path(), Tips::Save(book));
}

int Occurrences(std::string const& s, std::string const& what) {
  int n = 0;
  for (size_t p = s.find(what); p != std::string::npos; p = s.find(what, p + what.size())) n++;
  return n;
}
constexpr uintmax_t kMaxJournalFile = 64u << 20;
std::map<std::string, int> CountBefore(std::vector<std::string> const& sessions) {
  std::map<std::string, int> c;
  for (auto const& a : kAlready) {
    std::string key = a.count;
    if (key.rfind("feel:", 0) == 0) {
      std::string tag = "\"" + key.substr(5) + "\":";
      for (auto const& s : sessions) {
        size_t counts = s.find("\"counts\":{");
        size_t at = counts == std::string::npos ? std::string::npos : s.find(tag, counts);
        if (at != std::string::npos && std::atoi(s.c_str() + at + tag.size()) > 0) c[key]++;
      }
    } else if (key == "song:duel") {
      for (auto const& s : sessions) c[key] += Occurrences(s, "\"who\":\"duel\"");
    }
  }
  std::error_code e;
  for (std::filesystem::directory_iterator it(JournalDir(), e), end; !e && it != end; it.increment(e)) {
    std::string n = it->path().filename().string();
    if (n.rfind("journal_", 0) != 0) continue;
    std::string all;
    if (ReadUpTo(it->path().string(), kMaxJournalFile, all) != PalSaber::Read::Ok) continue;
    for (size_t at = 0, nl; at < all.size(); at = nl + 1) {
      nl = all.find('\n', at);
      if (nl == std::string::npos) nl = all.size();
      std::string_view line(all.data() + at, nl - at);
      if (line.empty() || (line.front() == '{' && line.find("doing") == std::string::npos)) continue;
      std::string plain = Journal::Unseal(line);
      if (plain.find("\"k\":\"doing\"") == std::string::npos) continue;
      for (auto const& a : kAlready)
        if (std::string_view(a.count).rfind("doing:", 0) == 0 && plain.find("\"what\":\"" + std::string(a.count + 6) + "\"") != std::string::npos) c[a.count]++;
    }
  }
  return c;
}

bool Load() {
  Seal::Loaded r;
  if (!SealedFiles::Take(Path(), r) || r.state == Seal::State::Locked) return false;
  Book b;
  readOnly = r.state == Seal::State::ReadOnly;
  if (readOnly) WARN("Tips: tips.json unreadable: read-only this session");
  if (!readOnly && !r.text.empty() && !Tips::Load(r.text, b)) {
    SealedFiles::SetAside(Path());
    WARN("Tips: tips.json corrupt: moved aside, reset");
    b = Book{};
  }
  std::lock_guard l(fileLock);
  loadedBook = std::move(b);
  loadedFlag = true;
  return true;
}

std::atomic<int> fillState{0};
float nextFill = 0;
int fillTries = 0;
constexpr int kFillTries = 10;
void StartFill() {
  fillState = 1;
  bool started = Detached("Tips: the back-fill", [] {
    std::map<std::string, int> counts;
    bool read = false;
    try {
      auto sessions = Journal::PastSessions();
      read = !sessions.empty();
      if (read) counts = CountBefore(sessions);
    } catch (std::exception const& x) {
      WARN("Tips: back-fill failed: {}", PrivateLog::Scrub(x.what()));
      counts.clear(), read = false;
    } catch (...) {
      WARN("Tips: back-fill failed");
      counts.clear(), read = false;
    }
    std::lock_guard l(fileLock);
    loadedCounts = std::move(counts), countsWanted = read;
    fillState = 2;
  });
  if (!started) fillState = 0;
}

struct Card {
  SafePtrUnity<UnityEngine::GameObject> screen;
  UnityEngine::UI::Image* button[2] = {nullptr, nullptr};
  UnityEngine::UI::Image* buttonHot[2] = {nullptr, nullptr};
  UnityEngine::UI::Image *panel = nullptr, *picBox = nullptr;
  float scale = 1;
  HMUI::ImageView* pic = nullptr;
  HMUI::ImageView* tick = nullptr;
  HMUI::CurvedTextMeshPro* title = nullptr;
  HMUI::CurvedTextMeshPro* line = nullptr;
  HMUI::CurvedTextMeshPro* note = nullptr;
  SafePtrUnity<UnityEngine::Texture2D> atlas, tickTex;
  std::vector<SafePtrUnity<UnityEngine::Sprite>> frames;
  SafePtrUnity<UnityEngine::Sprite> tickSprite;
} card;
int showing = -1;
bool showingAsk = false;
bool onRequest = false;
std::string request;
std::string hiddenFor;
std::string counted;
std::string lastIntention;
bool lastPhone = false, lastPop = false, wasCatching = false, lastPending = false;
std::string later;
float tickUntil = -1, frameClock = 0, started = -1;
bool lastPaused = false, forced = false;
bool aimed[2] = {false, false};
int hot = -1, hotHand = 0;
bool triggerWas[2] = {false, false};
float shownAt = -1, closedAt = -1e9f;
constexpr float kQuietAfterClose = 90;
constexpr float kNoPressFor = 0.5f;
V3 cardAt, cardFwd{0, 0, 1}, herAtPlace, lastHer, lastHead;
bool lastInSong = false;
bool lastHasHer = false;
struct Spot { float yaw = 0, down = 0, dist = 1.4f; };
Spot spotNow, glideFrom, glideTo;
float glideT = -1, outFor = 0;
bool inFront = false, glideFront = false;
std::atomic<int> bakeSeq{0};
std::mutex bakeLock;
TipDraw::Atlas baked;
int bakedFor = -1, bakedSeq = -1;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }
std::string Model() { return getPluginConfig().Character.GetValue(); }
std::string ShownName() { return Content::DisplayName(Model()); }

UnityEngine::RectTransform* RectOf(UnityEngine::Component* c) {
  return c ? il2cpp_utils::try_cast<UnityEngine::RectTransform>(c->get_transform().unsafePtr()).value_or(nullptr) : nullptr;
}
void Put(UnityEngine::Component* c, float x, float y, float w, float h) {
  if (auto r = RectOf(c)) r->set_anchorMin({0.5f, 0.5f}), r->set_anchorMax({0.5f, 0.5f}), r->set_pivot({0.5f, 0.5f}), r->set_sizeDelta({w, h}), r->set_anchoredPosition({x, y});
}
HMUI::CurvedTextMeshPro* Label(UnityEngine::Transform* parent, float size, float x, float y, float w, float h, bool bold, TMPro::TextAlignmentOptions align) {
  auto t = BSML::Lite::CreateText(parent, "", bold ? TMPro::FontStyles::Bold : TMPro::FontStyles::Normal, size, {0, 0}, {w, h});
  Put(t, x, y, w, h);
  t->set_alignment(align);
  t->set_richText(false);
  t->set_enableWordWrapping(true);
  t->set_enableAutoSizing(true);
  t->set_fontSizeMin(size * 0.75f), t->set_fontSizeMax(size);
  t->set_color(kTextC);
  return t;
}
void Hide();
void Later();
void Skip();
std::string NoteFor(Tip const& t);
void ShowHot() {
  for (int b : {0, 1}) {
    if (card.button[b]) card.button[b]->get_gameObject()->SetActive(b != hot);
    if (card.buttonHot[b]) card.buttonHot[b]->get_gameObject()->SetActive(b == hot);
  }
}
void FitPanels() {
  if (card.panel) SoftPanel::Fit(card.panel, kCardStyle);
  if (card.picBox) SoftPanel::Fit(card.picBox, kPicBoxStyle);
  for (int b : {0, 1}) {
    if (card.button[b]) SoftPanel::Fit(card.button[b], kButtonStyle);
    if (card.buttonHot[b]) SoftPanel::Fit(card.buttonHot[b], kButtonHotStyle);
  }
}

void Build() {
  if (card.screen) return;
  auto fs = BSML::Lite::CreateFloatingScreen({kWidth, kHeight}, v3(0, -10, 0), v3(0, 0, 0), 0, true, false);
  UnityEngine::Object::DontDestroyOnLoad(fs->get_gameObject());
  card.screen = fs->get_gameObject();
  auto tr = fs->get_transform();
  if (auto canvas = fs->get_gameObject()->GetComponent<UnityEngine::Canvas*>()) canvas->set_overrideSorting(true), canvas->set_sortingOrder(kOnTop);
  else WARN("Tips: card canvas missing: draw order not set");
  if (auto bg = fs->get_gameObject()->GetComponentInChildren<HMUI::ImageView*>(true)) bg->set_enabled(false);
  card.panel = SoftPanel::Panel(tr, kCardStyle, "PalSaberTipPanel");
  Put(card.panel, 0, 0, kWidth, kHeight);
  card.panel->set_raycastTarget(true);
  card.picBox = SoftPanel::Panel(tr, kPicBoxStyle, "PalSaberTipPictureBox");
  Put(card.picBox, kPicX, kPicY, kPicW + 1.6f, kPicH + 1.6f);
  card.pic = BSML::Lite::CreateImage(tr, nullptr, {0, 0}, {kPicW, kPicH});
  Put(card.pic, kPicX, kPicY, kPicW, kPicH);
  card.tick = BSML::Lite::CreateImage(tr, nullptr, {0, 0}, {16, 16});
  Put(card.tick, kPicX, kPicY, 16, 16);
  card.tick->get_gameObject()->SetActive(false);
  card.title = Label(tr, kTitleFont, kTextX, kTitleY, kTextW, kTitleH, true, TMPro::TextAlignmentOptions::Left);
  card.line = Label(tr, kLineFont, kTextX, (kLineTop + kLineBottom) / 2, kTextW, kLineTop - kLineBottom, false, TMPro::TextAlignmentOptions::TopLeft);
  card.line->set_color(kLineC);
  card.note = Label(tr, kNoteFont, kTextX, kLineBottom + kNoteH / 2, kTextW, kNoteH, false, TMPro::TextAlignmentOptions::BottomLeft);
  card.note->set_color(kNoteC);
  card.note->get_gameObject()->SetActive(false);
  char const* names[2] = {"Later", "Skip this"};
  float xs[2] = {kLaterX, kSkipX}, ws[2] = {kLaterW, kSkipW};
  for (int b : {0, 1}) {
    card.button[b] = SoftPanel::Panel(tr, kButtonStyle, b ? "PalSaberTipSkip" : "PalSaberTipLater");
    card.buttonHot[b] = SoftPanel::Panel(tr, kButtonHotStyle, b ? "PalSaberTipSkipHot" : "PalSaberTipLaterHot");
    Put(card.button[b], xs[b], kButtonY, ws[b], kButtonH), Put(card.buttonHot[b], xs[b], kButtonY, ws[b], kButtonH);
    card.buttonHot[b]->get_gameObject()->SetActive(false);
    auto l = Label(tr, kButtonFont, xs[b], kButtonY, ws[b], kButtonH, true, TMPro::TextAlignmentOptions::Center);
    l->set_enableWordWrapping(false);
    l->set_text(names[b]);
  }
  std::vector<uint8_t> px(64 * 64 * 4, 0);
  TipDraw::Canvas cv(px.data(), 64, 64, 64 * 4);
  TipDraw::Rgb green{0.45f, 0.95f, 0.55f};
  cv.Line(12, 64 - 34, 27, 64 - 48, 5, green), cv.Line(27, 64 - 48, 53, 64 - 16, 5, green);
  for (size_t i = 3; i < px.size(); i += 4) {
    px[i] = (uint8_t)std::min(255.0f, px[i - 2] / 0.95f);
    px[i - 3] = (uint8_t)(0.45f * 255), px[i - 2] = (uint8_t)(0.95f * 255), px[i - 1] = (uint8_t)(0.55f * 255);
  }
  auto t = UnityEngine::Texture2D::New_ctor(64, 64, UnityEngine::TextureFormat::RGBA32, false);
  t->set_wrapMode(UnityEngine::TextureWrapMode::Clamp);
  t->LoadRawTextureData(System::IntPtr(px.data()), (int)px.size());
  t->Apply(false, true);
  card.tickTex = t;
  t->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  card.tickSprite = UnityEngine::Sprite::Create(t, UnityEngine::Rect(0, 0, 64, 64), {0.5f, 0.5f}).unsafePtr();
  if (card.tickSprite) card.tickSprite->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  card.tick->set_sprite(card.tickSprite.ptr());
  card.screen->SetActive(false);
}

void DropAtlas() {
  for (auto& s : card.frames)
    if (s) UnityEngine::Object::Destroy(s.ptr());
  card.frames.clear();
  if (card.atlas) UnityEngine::Object::Destroy(card.atlas.ptr());
  card.atlas = nullptr;
}

void StartBake(int i, bool ask) {
  int seq = ++bakeSeq;
  TipDraw::Colours c;
  c.them = TipDraw::Hex(Characters::For(Model()).colour, c.them);
  Detached("Tips: drawing a card's loop", [i, ask, seq, c] {
    auto a = TipDraw::Bake(AnimFor(kTips[i], ask), c, kTips[i].look, kFrames, kCols, kFw, kFh);
    std::vector<uint8_t> row((size_t)a.w * 4);
    for (int y = 0; y < a.h / 2; y++) {
      uint8_t* top = a.rgba.data() + (size_t)y * a.w * 4;
      uint8_t* bottom = a.rgba.data() + (size_t)(a.h - 1 - y) * a.w * 4;
      std::copy(top, top + row.size(), row.data()), std::copy(bottom, bottom + row.size(), top), std::copy(row.begin(), row.end(), bottom);
    }
    std::lock_guard l(bakeLock);
    baked = std::move(a), bakedFor = i * 2 + (ask ? 1 : 0), bakedSeq = seq;
  });
}

void TakeBake() {
  std::lock_guard l(bakeLock);
  if (bakedSeq != bakeSeq.load() || bakedFor != showing * 2 + (showingAsk ? 1 : 0) || baked.rgba.empty()) return;
  DropAtlas();
  auto t = UnityEngine::Texture2D::New_ctor(baked.w, baked.h, UnityEngine::TextureFormat::RGBA32, false);
  t->set_filterMode(UnityEngine::FilterMode::Bilinear);
  t->set_wrapMode(UnityEngine::TextureWrapMode::Clamp);
  t->LoadRawTextureData(System::IntPtr(baked.rgba.data()), (int)baked.rgba.size());
  t->Apply(false, true);
  t->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  card.atlas = t;
  for (int f = 0; f < baked.frames; f++) {
    int col = f % baked.cols, row = f / baked.cols;
    float y = (float)(baked.h - (row + 1) * baked.fh);
    card.frames.push_back(UnityEngine::Sprite::Create(t, UnityEngine::Rect((float)(col * baked.fw), y, (float)baked.fw, (float)baked.fh), {0.5f, 0.5f}).unsafePtr());
    if (auto& s = card.frames.back()) s->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  }
  baked.rgba.clear(), baked.rgba.shrink_to_fit();
  if (!card.frames.empty()) card.pic->set_sprite(card.frames[0].ptr());
  card.pic->get_gameObject()->SetActive(true);
}

float YawOf(V3 d) { return std::atan2(d.x, d.z) * RAD; }
float AngleTo(float a, float b) { return std::remainder(b - a, 360.0f); }
struct PauseButtons { float lowest = -90, dist = 0; };
PauseButtons SeePauseButtons(V3 head) {
  static SafePtrUnity<GlobalNamespace::PauseController> pause;
  if (!pause) {
    auto all = UnityEngine::Object::FindObjectsOfType<GlobalNamespace::PauseController*>();
    if (all.size() > 0) pause = all[0];
  }
  PauseButtons r;
  if (!pause) return r;
  auto menu = pause->__cordl_internal_get__pauseMenuManager();
  if (!menu) return r;
  ArrayW<UnityEngine::Vector3> corners(il2cpp_array_size_t(4));
  for (auto b : {menu->__cordl_internal_get__backButton(), menu->__cordl_internal_get__restartButton(), menu->__cordl_internal_get__continueButton()}) {
    if (!b || !b->get_isActiveAndEnabled()) continue;
    auto rt = il2cpp_utils::try_cast<UnityEngine::RectTransform>(b->get_transform().unsafePtr()).value_or(nullptr);
    if (!rt) continue;
    rt->GetWorldCorners(corners);
    for (V3 c : corners) {
      V3 d = sub(c, head);
      r.lowest = std::max(r.lowest, std::atan2(-d.y, std::hypot(d.x, d.z)) * RAD), r.dist = std::max(r.dist, len(d));
    }
  }
  return r;
}
Spot Target(Frame const& f, bool front = false) {
  Spot s;
  V3 fwd = flat(f.forward);
  fwd = len(fwd) > 0.1f ? norm(fwd) : v3(0, 0, 1);
  s.dist = kAway;
  if (onRequest && f.hasHer && !front) {
    V3 to = flat(sub(f.her, f.head));
    float herYaw = YawOf(len(to) > 0.05f ? to : fwd);
    float a = herYaw + kBesideAsked, b = herYaw - kBesideAsked;
    s.yaw = std::abs(AngleTo(a, 0)) >= std::abs(AngleTo(b, 0)) ? a : b;
    s.down = kBelowAsked;
  } else {
    s.yaw = YawOf(fwd), s.down = kBelow;
  }
  if (lastPaused) {
    auto b = SeePauseButtons(f.head);
    if (b.dist > 0) s.dist = std::clamp(b.dist, kAway, kAwayPause);
    s.down = DownBelow(s.down, b.lowest, kUnit * BubblePlace::Scale(s.dist) * kCardScale, s.dist);
  }
  return s;
}
void Put(Frame const& f, Spot const& sp) {
  spotNow = sp;
  float y = sp.yaw * DEG, dn = sp.down * DEG;
  V3 dir = v3(std::sin(y) * std::cos(dn), -std::sin(dn), std::cos(y) * std::cos(dn));
  V3 at = add(f.head, mul(dir, sp.dist));
  cardAt = at;
  cardFwd = dir;
  float scale = BubblePlace::Scale(sp.dist) * kCardScale;
  card.scale = scale;
  auto t = card.screen->get_transform();
  t->set_position(at);
  t->set_localScale(v3(kUnit * card.scale, kUnit * card.scale, kUnit * card.scale));
  t->set_rotation(Q::LookRotation(cardFwd, v3(0, 1, 0)));
}
void Place(Frame const& f) {
  glideT = -1, outFor = 0, herAtPlace = f.her, inFront = false;
  Put(f, Target(f));
}
void Follow(Frame const& f, float dt, bool aimedAt) {
  if (glideT >= 0) {
    glideT = std::min(1.0f, glideT + dt / kGlideFor);
    float k = glideT * glideT * (3 - 2 * glideT);
    Spot sp;
    sp.yaw = glideFrom.yaw + AngleTo(glideFrom.yaw, glideTo.yaw) * k;
    sp.down = glideFrom.down + (glideTo.down - glideFrom.down) * k;
    sp.dist = glideFrom.dist + (glideTo.dist - glideFrom.dist) * k;
    Put(f, sp);
    if (glideT >= 1) glideT = -1, inFront = glideFront;
    return;
  }
  V3 fwd = flat(f.forward);
  bool out = len(fwd) > 0.1f && std::abs(AngleTo(YawOf(fwd), spotNow.yaw)) > kOutOfView;
  bool moved = !out && !inFront && onRequest && f.hasHer && len(sub(f.her, herAtPlace)) > 0.6f;
  outFor = out && !aimedAt ? outFor + dt : 0;
  if (ToFront(outFor, kOutFor, onRequest, [] { return LevelPicker::ResultsOpen(); }) || (moved && !aimedAt)) {
    glideFrom = spotNow, glideTo = Target(f, !moved), glideT = 0, outFor = 0, herAtPlace = f.her, glideFront = !moved;
  }
}

void Show(int i, bool asked, std::string const& req, Frame const& f, bool askVersion) {
  Build();
  bool ask = AskVariant(kTips[i], askVersion);
  if (showing != i || showingAsk != ask) {
    showing = i, showingAsk = ask;
    card.pic->get_gameObject()->SetActive(false);
    StartBake(i, ask);
  }
  onRequest = asked, request = req, tickUntil = -1, frameClock = 0;
  std::string name = ShownName();
  card.title->set_text(Text(kTips[i].title, name));
  card.line->set_text(Text(LineFor(kTips[i], askVersion), name));
  {
    std::string note = NoteFor(kTips[i]);
    card.note->get_gameObject()->SetActive(!note.empty());
    if (!note.empty()) card.note->set_text(note);
    float bottom = note.empty() ? kLineBottom : kLineBottom + kNoteH + 0.4f;
    Put(card.line, kTextX, (kLineTop + bottom) / 2, kTextW, kLineTop - bottom);
  }
  card.tick->get_gameObject()->SetActive(false);
  Place(f);
  if (!card.screen->get_activeSelf()) shownAt = Clock();
  card.screen->SetActive(true);
  FitPanels();
  if (asked && counted != req) ShownOnRequest(book, i), counted = req;
  else if (!forced) ShownByItself(book, i);
  Save();
}

void Hide() {
  if (card.screen) card.screen->SetActive(false);
  if (card.pic) card.pic->set_sprite(nullptr);
  forced = false;
  if (showing >= 0) DropAtlas();
  showing = -1, onRequest = false, request.clear(), tickUntil = -1, aimed[0] = aimed[1] = false, hot = -1;
  ShowHot();
}
void Later() {
  if (showing < 0) return;
  closedAt = Clock();
  if (onRequest) hiddenFor = request;
  else later += std::string("|") + kTips[showing].id + "|";
  Hide();
}
void Skip() {
  if (showing < 0) return;
  closedAt = Clock();
  Finish(book, kTips[showing].id, Status::Skipped);
  Save();
  Hide();
}
void Ticked(std::vector<std::string> const& ids) {
  for (auto const& id : ids) ((void)0);
  bool onCard = false;
  for (auto const& id : ids) onCard |= showing >= 0 && id == kTips[showing].id;
  if (!onCard && lastInSong)
    for (auto const& id : ids) {
      auto it = book.tips.find(id);
      if (it != book.tips.end() && (it->second.lastShown >= 0 || it->second.asked > 0)) {
        SoftSounds::Tick(lastHead);
        break;
      }
    }
  if (showing < 0) return;
  for (auto const& id : ids)
    if (id == kTips[showing].id && tickUntil < 0) {
      tickUntil = Clock() + kTickFor;
      card.tick->get_gameObject()->SetActive(true);
      SoftSounds::Tick(cardAt);
    }
}

Triick TriickNow() {
  using namespace Interop::TriickSaber;
  return Available() ? (Enabled() ? Triick::Ready : Triick::Off) : LoadedWithoutApi() ? Triick::Old : Triick::Missing;
}
constexpr uintmax_t kMaxTriickFile = 1u << 20;
std::string NoteFor(Tip const& t) {
  if (std::string_view(t.id) != "throw-saber") return "";
  std::string config;
  if (TriickNow() == Triick::Ready) {
    if (ReadUpTo(Paths::OtherConfig("TriickSaber"), kMaxTriickFile, config) != PalSaber::Read::Ok) config.clear();
  }
  return ThrowNote(TriickNow(), config);
}
bool Makes(Tip const& t, Frame const& f) {
  if (std::string_view(t.id) == "throw-saber" && TriickNow() != Triick::Ready) {
    auto it = book.tips.find(t.id);
    if (it != book.tips.end() && it->second.lastShown >= 0 && it->second.lastShown != book.session) return false;
  }
  switch (t.when) {
    case When::InReach: return f.hasHer && len(flat(sub(f.her, f.head))) < 2.6f && f.herToYou < 60;
    case When::FreeAndFacing: return f.hasHer && f.calm && f.herToYou < 45;
    case When::SongWithHerSaber: return f.paused;
    default: return true;
  }
}

void Aim() {
  aimed[0] = aimed[1] = false;
  int was = hot;
  hot = -1;
  bool trig[2], fresh[2];
  for (int i : {0, 1}) trig[i] = PlayerInput::Trigger(i), fresh[i] = trig[i] && !triggerWas[i], triggerWas[i] = trig[i];
  if (showing < 0 || !card.screen || !card.screen->get_activeSelf()) return;
  bool settled = Clock() - shownAt > kNoPressFor;
  int press = -1;
  for (int i : {0, 1}) {
    auto c = PlayerHands::Get(i);
    if (!c) continue;
    auto t = c->get_transform();
    V3 o = t->get_position(), d = t->get_forward();
    if (auto anchor = c->__cordl_internal_get__viewAnchorTransform()) o = anchor->get_position(), d = anchor->get_forward();
    auto h = TipCard::Test(o, d, cardAt, cardFwd, kUnit * card.scale);
    aimed[i] = h.onCard;
    if (h.onCard) MenuLaser::BlockClicks(i);
    if (fresh[i] && h.onCard)
      ((void)0);
    if (h.button >= 0) {
      hot = h.button, hotHand = i;
      if (fresh[i] && settled) press = h.button;
    }
  }
  if (hot != was) {
    ShowHot();
    if (hot >= 0) HandHaptics::Tap(hotHand, false);
    if (hot >= 0) ((void)0);
  }
  if (press >= 0) HandHaptics::Tap(hotHand, true);
  if (press >= 0) ((void)0);
  if (press == 0 && tickUntil < 0) Guard("Tips: Later", Later);
  else if (press == 1 && tickUntil < 0) Guard("Tips: Skip", Skip);
}
}

void Hook(std::string_view signal) {
  if (!ready) {
    if (early.size() < 64) early.emplace_back(signal);
    return;
  }
  auto ids = Signal(book, signal, lastPaused);
  if (ids.empty()) return;
  Save();
  Ticked(ids);
}

void Update(Frame const& given) {
  Guard("Tips::Update", [&] {
    Frame f = given;
    lastHer = f.her, lastHasHer = f.hasHer, lastHead = f.head, lastInSong = f.song;
    f.asking.popper = Confetti::YoursOffered();
    f.asking.phone = Photos::Offered() && Photos::Holder() < 0;
    f.phoneHeld = Photos::Holder() >= 0, f.popped = Confetti::YourPopWaiting();
    float now = Clock();
    if (started < 0) started = now;
    lastPaused = f.paused;
    if (!ready && loadedFlag.load()) {
      std::lock_guard l(fileLock);
      book = std::move(loadedBook);
      NewSession(book);
      ready = true;
      Save();
      for (auto const& s : early) Hook(s);
      early.clear();
    }
    if (!ready) {
      static float nextLook = 0;
      if (now >= nextLook) nextLook = now + 1, Load();
      return;
    }
    if (!book.filled) {
      if (fillState == 0 && now >= nextFill && fillTries < kFillTries && Journal::PastReady()) fillTries++, StartFill();
      if (fillState == 2) {
        std::lock_guard l(fileLock);
        fillState = 0;
        if (countsWanted) {
          int n = Fill(book, loadedCounts);
          std::string list;
          for (auto& [k, v] : loadedCounts) list += fmt::format(" {}={}", k, v);
          Save();
        } else {
          nextFill = now + 60;
        }
      }
    }
    if (f.intention != lastIntention) {
      lastIntention = f.intention;
      if (!f.intention.empty()) Hook("doing:" + f.intention);
      if (f.intention == "play-catch" && Catch::Playing() && !Catch::AsksYou()) Hook("yours:play-catch");
    }
    if (f.phoneHeld && !lastPhone) Hook("held:phone");
    {
      bool catching = HandOver::Catching(), pending = HandOver::HasPending();
      if (pending && !lastPending && wasCatching) Hook("caught:throw");
      wasCatching = catching, lastPending = pending;
    }
    if (f.popped && !lastPop) Hook("popped");
    lastPhone = f.phoneHeld, lastPop = f.popped;
    bool on = getPluginConfig().ShowTips.GetValue();
    char const* req = RequestNow(f.intention, f.asking);
    std::string r = req ? req : "";
    if (r != hiddenFor) hiddenFor.clear();
    if (r != counted) counted.clear();
    static float pausedAt = -1;
    if (!f.paused) pausedAt = -1;
    else if (pausedAt < 0) pausedAt = now;
    bool canShow = on && (f.menu || (f.paused && now - pausedAt > kPauseSettles)) && f.intention != kNoCardWhile;
    if (tickUntil >= 0) {
      if (now >= tickUntil) Hide();
    } else if (showing >= 0 && !forced) {
      bool keep = canShow;
      if (onRequest) keep = keep && r == request && hiddenFor.empty();
      else keep = keep && f.paused == (kTips[showing].where == Where::Pause) && !(req && ForRequest(book, r) >= 0) &&
                  (f.paused || !LevelPicker::ResultsOpen());
      if (!book.Open(kTips[showing].id)) keep = false;
      if (!keep) Hide();
    }
    if (canShow && req && hiddenFor.empty() && tickUntil < 0 && !forced) {
      int i = ForRequest(book, r);
      if (i >= 0 && (showing != i || !onRequest)) Show(i, true, r, f, true);
    }
    if (canShow && showing < 0 && !req && Clock() - closedAt > kQuietAfterClose) {
      Now n{now - started, f.paused, f.song, f.calm, f.gentle};
      int i = ByItself(book, n, [&](Tip const& t) { return Makes(t, f); }, later, [] { return LevelPicker::ResultsOpen(); });
      if (i >= 0) Show(i, false, "", f, false);
    }
    if (showing < 0) return;
    TakeBake();
    Follow(f, UnityEngine::Time::get_unscaledDeltaTime(), aimed[0] || aimed[1]);
    FitPanels();
    Aim();
    if (showing < 0) return;
    frameClock += UnityEngine::Time::get_unscaledDeltaTime();
    if (!card.frames.empty()) {
      int k = (int)std::floor(frameClock / LoopFor(kTips[showing], showingAsk) * kFrames) % (int)card.frames.size();
      if (auto& s = card.frames[k]) {
        card.pic->set_sprite(s.ptr());
      } else {
        WARN("Tips: picture of \"{}\" missing: redrawn", kTips[showing].id);
        DropAtlas();
        StartBake(showing, showingAsk);
      }
    }
  });
}

float ExtraWaitFor(char const* request) {
  if (!ready || !request || !getPluginConfig().ShowTips.GetValue()) return 0;
  int i = ForRequest(book, request);
  if (i < 0) return 0;
  auto it = book.tips.find(kTips[i].id);
  Entry e = it == book.tips.end() ? Entry{} : it->second;
  if (counted != request) e.asked++;
  return Tips::ExtraWait(e);
}
void Off() {
  if (showing >= 0) Hide();
  lastIntention.clear();
}
bool Aimed(int hand) { return hand >= 0 && hand < 2 && aimed[hand]; }

void ShowAgain() {
  if (!ready) return;
  Again(book);
  later.clear();
  Save();
}

void Destroy() {
  Hide();
  if (card.screen) UnityEngine::Object::Destroy(card.screen.ptr());
  if (card.tickSprite) UnityEngine::Object::Destroy(card.tickSprite.ptr());
  if (card.tickTex) UnityEngine::Object::Destroy(card.tickTex.ptr());
  card.screen = nullptr, card.tickSprite = nullptr, card.tickTex = nullptr;
  card.pic = card.tick = nullptr, card.title = card.line = card.note = nullptr, card.button[0] = card.button[1] = card.buttonHot[0] = card.buttonHot[1] = card.panel = card.picBox = nullptr;
}
void Preload() { SealedFiles::Preload(Path()); }
}
