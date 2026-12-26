#include "Core/PrivateLog.hpp"
#include "Npc/DuelHud.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>

#include "Config.hpp"
#include "Core/Characters.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/ComboUIController.hpp"
#include "GlobalNamespace/GameEnergyUIPanel.hpp"
#include "GlobalNamespace/IScoreController.hpp"
#include "GlobalNamespace/ImmediateRankUIPanel.hpp"
#include "GlobalNamespace/ResultsViewController.hpp"
#include "GlobalNamespace/ScoreUIController.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "HMUI/Screen.hpp"
#include "HMUI/ViewController.hpp"
#include "Npc/Duel.hpp"
#include "Npc/Photos.hpp"
#include "System/Type.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TMP_Text.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "TMPro/TextMeshProUGUI.hpp"
#include "UnityEngine/Canvas.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Component.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/RenderMode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Graphic.hpp"
#include "UnityEngine/UI/Image.hpp"
#include "UnityEngine/Vector2.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Math.hpp"
#include "VRUIControls/VRGraphicRaycaster.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"
#include "logging.hpp"

namespace PalSaber::DuelHud {
using namespace M;
namespace {
using Tmp = TMPro::TextMeshProUGUI;

Characters::Profile Who() { return Characters::For(getPluginConfig().Character.GetValue()); }
std::string Upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return (char)std::toupper(ch); });
  return s;
}
std::string ColourHex() {
  auto who = Who();
  return who.colour && *who.colour ? std::string(who.colour) : std::string("#59F2E6");
}
UnityEngine::Color ColourOf(std::string const& hex) {
  if (hex.size() != 7 || hex[0] != '#') return UnityEngine::Color(0.35f, 0.95f, 0.9f, 1);
  auto h = [&](size_t i) { return (float)std::strtol(hex.substr(i, 2).c_str(), nullptr, 16) / 255.0f; };
  return UnityEngine::Color(h(1), h(3), h(5), 1);
}

struct Box {
  V3 c{0, 0, 0}, right{1, 0, 0}, up{0, 1, 0};
  float w = 0, h = 0;
  bool ok = false;
};
Box Measure(std::initializer_list<UnityEngine::GameObject*> gos) {
  Box b;
  ArrayW<UnityEngine::Vector3> k(il2cpp_array_size_t(4));
  bool axes = false;
  V3 o{0, 0, 0};
  float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  for (auto go : gos) {
    if (!go || !go->get_activeInHierarchy()) continue;
    for (auto r : go->GetComponentsInChildren<UnityEngine::RectTransform*>(false)) {
      auto s = r->get_rect();
      if (s.m_Width <= 0 || s.m_Height <= 0) continue;
      r->GetWorldCorners(k);
      V3 c0 = k[0], c1 = k[1], c3 = k[3];
      float w = len(sub(c3, c0)), h = len(sub(c1, c0));
      if (w > 3 || h > 3 || w < 0.001f || h < 0.001f) continue;
      if (!axes) axes = true, o = c0, b.right = norm(sub(c3, c0)), b.up = norm(sub(c1, c0));
      for (int i = 0; i < 4; i++) {
        V3 d = sub(k[i], o);
        x0 = std::min(x0, dot(d, b.right)), x1 = std::max(x1, dot(d, b.right)), y0 = std::min(y0, dot(d, b.up)), y1 = std::max(y1, dot(d, b.up));
      }
    }
  }
  if (!axes) return b;
  b.w = x1 - x0, b.h = y1 - y0;
  b.c = add(o, add(mul(b.right, (x0 + x1) / 2), mul(b.up, (y0 + y1) / 2)));
  b.ok = b.w > 0.01f && b.h > 0.01f;
  return b;
}

UnityEngine::GameObject* NewCanvas(char const* name, UnityEngine::UI::Graphic* like) {
  auto go = UnityEngine::GameObject::New_ctor(name);
  go->SetActive(false);
  auto canvas = go->AddComponent<UnityEngine::Canvas*>();
  canvas->set_renderMode(UnityEngine::RenderMode::WorldSpace);
  if (auto sc = like ? like->get_canvas().unsafePtr() : nullptr) {
    canvas->set_sortingLayerID(sc->get_sortingLayerID());
    canvas->set_sortingOrder(sc->get_sortingOrder());
    go->set_layer(sc->get_gameObject()->get_layer());
  }
  return go;
}

bool PathTo(UnityEngine::Transform* root, UnityEngine::Transform* t, std::vector<int>& path) {
  path.clear();
  for (auto x = t; x; x = x->get_parent().unsafePtr()) {
    if (x == root) {
      std::reverse(path.begin(), path.end());
      return true;
    }
    path.push_back(x->GetSiblingIndex());
  }
  return false;
}
template <typename T>
T* Same(UnityEngine::GameObject* src, UnityEngine::GameObject* copy, UnityEngine::Component* part) {
  std::vector<int> p;
  if (!part || !PathTo(src->get_transform(), part->get_transform(), p)) return nullptr;
  UnityEngine::Transform* x = copy->get_transform();
  for (int i : p) {
    if (!x || i >= x->get_childCount()) return nullptr;
    x = x->GetChild(i);
  }
  return x ? x->GetComponent<T*>() : nullptr;
}

UnityEngine::GameObject* CopyOf(UnityEngine::GameObject* src, UnityEngine::Transform* canvas, V3 shift) {
  auto rt = il2cpp_utils::try_cast<UnityEngine::RectTransform>(src->get_transform().unsafePtr()).value_or(nullptr);
  if (!rt) return nullptr;
  auto copy = UnityEngine::Object::Instantiate(src, canvas, false);
  auto keep = [](std::string const& n) {
    return n == "Transform" || n == "RectTransform" || n == "CanvasRenderer" || n == "TextMeshProUGUI" || n == "CurvedTextMeshPro" ||
           n == "TMP_SubMeshUI" || n == "Image" || n == "ImageView" || n == "RawImage";
  };
  auto others = [&] {
    std::vector<UnityEngine::Component*> v;
    for (auto x : copy->GetComponentsInChildren<UnityEngine::Component*>(true))
      if (x && !keep(static_cast<std::string>(x->GetType()->get_Name()))) v.push_back(x);
    return v;
  };
  for (int i = 0, gone = 1; i < 5 && gone > 0; i++) {
    auto off = others();
    for (auto x : off) UnityEngine::Object::DestroyImmediate(x);
    gone = (int)off.size() - (int)others().size();
  }
  auto crt = il2cpp_utils::try_cast<UnityEngine::RectTransform>(copy->get_transform().unsafePtr()).value_or(nullptr);
  if (!crt) return copy;
  auto size = rt->get_rect();
  crt->set_anchorMin(UnityEngine::Vector2(0.5f, 0.5f));
  crt->set_anchorMax(UnityEngine::Vector2(0.5f, 0.5f));
  crt->set_pivot(rt->get_pivot());
  crt->set_sizeDelta(UnityEngine::Vector2(size.m_Width, size.m_Height));
  crt->set_position(add(rt->get_position(), shift));
  crt->set_rotation(rt->get_rotation());
  crt->set_localScale(rt->get_lossyScale());
  copy->SetActive(true);
  return copy;
}

void Tint(UnityEngine::GameObject* copy, UnityEngine::Color c) {
  for (auto g : copy->GetComponentsInChildren<UnityEngine::UI::Graphic*>(true)) {
    bool text = il2cpp_utils::try_cast<TMPro::TMP_Text>(g).value_or(nullptr) != nullptr;
    auto was = g->get_color();
    g->set_color(UnityEngine::Color(c.r, c.g, c.b, text ? 1.0f : was.a));
  }
}

void OnlyTexts(UnityEngine::GameObject* copy, std::initializer_list<UnityEngine::Component*> keep) {
  if (!copy) return;
  for (auto g : copy->GetComponentsInChildren<UnityEngine::UI::Graphic*>(true)) {
    bool kept = false;
    for (auto k : keep) kept |= k && k == static_cast<UnityEngine::Component*>(g);
    if (!kept) g->set_enabled(false);
  }
}

UnityEngine::RectTransform* PlainRect(UnityEngine::Transform* parent, char const* name, UnityEngine::Color c) {
  auto go = UnityEngine::GameObject::New_ctor(name);
  auto rt = go->AddComponent<UnityEngine::RectTransform*>();
  rt->SetParent(parent, false);
  go->AddComponent<UnityEngine::UI::Image*>()->set_color(c);
  return rt;
}

Tmp* Label(Tmp* like, UnityEngine::Transform* canvas, V3 at, float sizeOf, TMPro::TextAlignmentOptions align, float px, float py) {
  if (!like) return nullptr;
  auto go = CopyOf(like->get_gameObject(), canvas, v3(0, 0, 0));
  auto t = go ? go->GetComponent<Tmp*>() : nullptr;
  if (!t) return nullptr;
  auto rt = t->get_rectTransform();
  auto sd = rt->get_sizeDelta();
  rt->set_pivot(UnityEngine::Vector2(px, py));
  rt->set_sizeDelta(UnityEngine::Vector2(std::max(sd.x, 1.0f) * 4, sd.y * 1.5f));
  rt->set_position(at);
  t->set_fontSize(like->get_fontSize() * sizeOf);
  t->set_alignment(align);
  t->set_enableWordWrapping(false);
  t->set_richText(true);
  t->set_text("");
  return t;
}

SafePtrUnity<UnityEngine::GameObject> hudCanvas;
SafePtrUnity<Tmp> herCombo, herScore, herPercent, herRank;
SafePtrUnity<Tmp> scoreLabelYou, scoreLabelHer, barLabelHer;
template <class T> T* Ptr(SafePtrUnity<T> const& x) { return x ? const_cast<SafePtrUnity<T>&>(x).ptr() : nullptr; }
bool shownFailed = false;
SafePtrUnity<UnityEngine::RectTransform> herFill;
SafePtrUnity<UnityEngine::UI::Image> herFillImage;
SafePtrUnity<GlobalNamespace::ScoreUIController> yourScore;
SafePtrUnity<Tmp> yourScoreText, yourPercentText;
SafePtrUnity<UnityEngine::GameObject> spareScreen;
SafePtrUnity<UnityEngine::Component> spareText;
bool tried = false, made = false, fillByAmount = false;
char groupSep = 0;
bool sepKnown = false;
int pctDecimals = 1;
int shownCombo = -1, shownScore = -1, shownLead = 9, spareShown = -1, spareScore = -1;
int attempts = 0;
float shownEnergy = -1;
std::string name = "HER", colour = "#59F2E6";

SafePtrUnity<UnityEngine::GameObject> board;
float boardUntil = -1;
V3 boardAt{0, 0, 0};

float Deg(float rad) { return rad * 57.2958f; }

std::string Grouped(int v) {
  std::string s = std::to_string(v);
  if (!groupSep) return s;
  for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, 1, groupSep);
  return s;
}
char const* RankOf(float pct) { return pct > 90 ? "SS" : pct > 80 ? "S" : pct > 65 ? "A" : pct > 50 ? "B" : pct > 35 ? "C" : pct > 20 ? "D" : "E"; }
int MostSoFar(int notes) {
  int most = 0, m = 1, e = 0;
  for (int i = 0; i < notes; i++) {
    most += 115 * m;
    if (m < 8 && ++e >= m * 2) m *= 2, e = 0;
  }
  return most;
}

void LogActive(UnityEngine::GameObject* root) {
  V3 head, fwd;
  Photos::YourHead(head, fwd);
  ArrayW<UnityEngine::Vector3> k(il2cpp_array_size_t(4));
  int n = 0;
  for (auto g : root->GetComponentsInChildren<UnityEngine::UI::Graphic*>(false)) {
    if (!g->get_enabled() || !g->get_gameObject()->get_activeInHierarchy()) continue;
    std::string path;
    for (auto t = g->get_transform(); t && t != root->get_transform(); t = t->get_parent()) path = std::string(t->get_gameObject()->get_name()) + (path.empty() ? "" : "/" + path);
    g->get_rectTransform()->GetWorldCorners(k);
    V3 c0 = k[0], c1 = k[1], c3 = k[3], c = mul(add(add(c0, c1), add(k[2], c3)), 0.25f), d = sub(c, head);
    std::string text;
    if (auto t = il2cpp_utils::try_cast<TMPro::TMP_Text>(g).value_or(nullptr)) {
      text = std::string(t->get_text());
      for (auto& ch : text) if (ch == '\n' || ch == '\r') ch = '|';
      if (text.size() > 40) text = text.substr(0, 40) + "...";
    }
    auto col = g->get_color();
    n++;
  }
}

void LogWhere(char const* what, Box const& b) {
  V3 head, fwd;
  Photos::YourHead(head, fwd);
  V3 d = sub(b.c, head);
  float dist = std::max(0.01f, len(d));
}

V3 Inwards(Box const& b) {
  V3 head, fwd;
  Photos::YourHead(head, fwd);
  return dot(b.right, sub(b.c, head)) > 0 ? mul(b.right, -1) : b.right;
}

void Make() {
  tried = true;
  auto who = Who();
  name = Upper(who.name && *who.name ? std::string(who.name) : std::string("Her"));
  colour = ColourHex();
  auto herC = ColourOf(colour), white = UnityEngine::Color(1, 1, 1, 1);
  auto combo = UnityEngine::Object::FindObjectOfType<GlobalNamespace::ComboUIController*>();
  auto score = UnityEngine::Object::FindObjectOfType<GlobalNamespace::ScoreUIController*>();
  auto rank = UnityEngine::Object::FindObjectOfType<GlobalNamespace::ImmediateRankUIPanel*>();
  auto energy = UnityEngine::Object::FindObjectOfType<GlobalNamespace::GameEnergyUIPanel*>();
  if (combo && !combo->get_gameObject()->get_activeInHierarchy()) combo = nullptr;
  if (score && !score->get_gameObject()->get_activeInHierarchy()) score = nullptr;
  if (energy && !energy->get_gameObject()->get_activeInHierarchy()) energy = nullptr;
  if ((!combo || !score) && ++attempts < 72) {
    tried = false;
    return;
  }
  Tmp* comboText = combo ? combo->_comboText.unsafePtr() : nullptr;
  Tmp* scoreText = score ? score->_scoreText.unsafePtr() : nullptr;
  if (rank && (!rank->get_gameObject()->get_activeInHierarchy() || !scoreText ||
               len(sub(rank->get_transform()->get_position(), scoreText->get_transform()->get_position())) > 1.5f))
    rank = nullptr;
  Tmp* labelLike = nullptr;
  float labelSize = 1;
  if (combo)
    for (auto t : combo->GetComponentsInChildren<Tmp*>(false))
      if (t != comboText) {
        labelLike = t;
        break;
      }
  if (!labelLike && comboText) labelLike = comboText, labelSize = 0.45f;
  if (!labelLike && scoreText) labelLike = scoreText, labelSize = 0.45f;
  auto canvasGo = NewCanvas("PalSaberDuelHud", labelLike);
  hudCanvas = canvasGo;
  auto cv = canvasGo->get_transform();
  auto labelOver = [&](Box const& b, std::string const& text, UnityEngine::Color c) -> Tmp* {
    auto t = Label(labelLike, cv, add(b.c, mul(b.up, b.h / 2 + 0.02f)), labelSize, TMPro::TextAlignmentOptions::Bottom, 0.5f, 0);
    if (t) t->set_text(text), t->set_color(c);
    return t;
  };
  V3 blockShift{0, 0, 0};
  bool beside = false;
  {
    Box all = Measure({combo ? combo->get_gameObject() : nullptr, score ? score->get_gameObject() : nullptr, rank ? rank->get_gameObject() : nullptr});
    if (all.ok) {
      constexpr float kBottomAtLeast = 13, kMiddleAtMost = 25, kLabelRoom = 0.55f;
      V3 head, fwd;
      Photos::YourHead(head, fwd);
      auto up = [&](V3 p) { V3 d = sub(p, head); return Deg(std::atan2(d.y, std::max(0.1f, len(flat(d))))); };
      float lift = all.h + kLabelRoom;
      for (int i = 0; i < 40 && up(add(all.c, mul(all.up, lift - all.h / 2))) < kBottomAtLeast; i++) lift += 0.1f;
      float middle = up(add(all.c, mul(all.up, lift)));
      if (middle <= kMiddleAtMost) {
        blockShift = mul(all.up, lift);
      } else {
        beside = true;
      }
    }
  }
  if (combo && comboText) {
    Box b = Measure({combo->get_gameObject()});
    if (b.ok) {
      V3 shift = beside ? mul(Inwards(b), -b.w * 1.15f) : blockShift;
      if (auto copy = CopyOf(combo->get_gameObject(), cv, shift)) {
        Tint(copy, herC);
        herCombo = Same<Tmp>(combo->get_gameObject(), copy, comboText);
        OnlyTexts(copy, {Ptr(herCombo), Same<Tmp>(combo->get_gameObject(), copy, labelLike)});
        if (herCombo) herCombo->set_text("0");
        Box h = b;
        h.c = add(b.c, shift);
        scoreLabelYou = labelOver(b, "YOU", white);
        scoreLabelHer = labelOver(h, name, herC);
        LogWhere("player combo panel", b);
        LogWhere("companion combo panel", h);
      }
    }
  }
  if (score && scoreText) {
    yourScore = score, yourScoreText = scoreText;
    if (rank) yourPercentText = rank->_relativeScoreText.unsafePtr();
    Box b = Measure({score->get_gameObject(), rank ? rank->get_gameObject() : nullptr});
    if (b.ok) {
      V3 shift = beside ? mul(Inwards(b), -b.w * 1.15f) : blockShift;
      bool inside = rank && rank->get_transform()->IsChildOf(score->get_transform());
      auto scoreCopy = CopyOf(score->get_gameObject(), cv, shift);
      if (scoreCopy) {
        Tint(scoreCopy, herC);
        herScore = Same<Tmp>(score->get_gameObject(), scoreCopy, scoreText);
        if (herScore) herScore->set_text("0");
      }
      UnityEngine::GameObject* rankSrc = inside ? score->get_gameObject() : rank ? rank->get_gameObject() : nullptr;
      UnityEngine::GameObject* rankCopy = inside ? scoreCopy : rank ? CopyOf(rank->get_gameObject(), cv, shift) : nullptr;
      if (rankSrc && rankCopy) {
        if (!inside) Tint(rankCopy, herC);
        herPercent = Same<Tmp>(rankSrc, rankCopy, rank->_relativeScoreText.unsafePtr());
        herRank = Same<Tmp>(rankSrc, rankCopy, rank->_rankText.unsafePtr());
        if (herPercent) herPercent->set_text("");
        if (herRank) herRank->set_text("");
        if (!inside) OnlyTexts(rankCopy, {Ptr(herPercent), Ptr(herRank)});
      }
      OnlyTexts(scoreCopy, {Ptr(herScore), inside ? Ptr(herPercent) : nullptr, inside ? Ptr(herRank) : nullptr});
      Box h = b;
      h.c = add(b.c, shift);
      LogWhere("player score panel", b);
      LogWhere("companion score panel", h);
    }
  }
  if (energy) {
    Box b = Measure({energy->get_gameObject()});
    if (b.ok) {
      V3 shift = mul(b.up, -b.h * 1.25f);
      auto yourFill = energy->_energyBarRectTransform.unsafePtr();
      auto track = yourFill ? yourFill->get_parent().unsafePtr() : nullptr;
      ArrayW<UnityEngine::Vector3> k(il2cpp_array_size_t(4));
      if (auto trt = track ? il2cpp_utils::try_cast<UnityEngine::RectTransform>(track).value_or(nullptr) : nullptr) {
        trt->GetWorldCorners(k);
        V3 c0 = k[0], c1 = k[1], c3 = k[3];
        float w = len(sub(c3, c0)), hh = len(sub(c1, c0));
        if (w > 0.05f && hh > 0.005f && w < 4) {
          V3 at = add(mul(add(add(c0, c1), add(k[2], c3)), 0.25f), shift);
          auto back = PlainRect(cv, "HerBar", UnityEngine::Color(herC.r * 0.25f, herC.g * 0.25f, herC.b * 0.25f, 0.6f));
          back->set_sizeDelta(UnityEngine::Vector2(w, std::max(hh, 0.03f)));
          back->set_position(at);
          back->set_rotation(trt->get_rotation());
          auto fill = PlainRect(back, "Fill", herC);
          fill->set_anchorMin(UnityEngine::Vector2(0, 0));
          fill->set_anchorMax(UnityEngine::Vector2(0.5f, 1));
          fill->set_pivot(UnityEngine::Vector2(0, 0.5f));
          fill->set_sizeDelta(UnityEngine::Vector2(0, 0));
          fill->set_anchoredPosition(UnityEngine::Vector2(0, 0));
          herFill = fill, fillByAmount = false;
        }
      }
      {
        Box h = b;
        h.c = add(b.c, shift);
        auto beside = [&](Box const& x, std::string const& text, UnityEngine::Color c) -> Tmp* {
          auto t = Label(labelLike, cv, add(x.c, mul(x.right, -(x.w / 2 + 0.05f))), labelSize, TMPro::TextAlignmentOptions::Right, 1, 0.5f);
          if (t) t->set_text(text), t->set_color(c);
          return t;
        };
        beside(b, "YOU", white);
        barLabelHer = beside(h, name, herC);
        LogWhere("player energy bar", b);
        LogWhere("companion energy bar", h);
      }
    }
  }
  canvasGo->SetActive(true);
  LogActive(canvasGo);
  if (!herCombo || !herScore) {
    auto cs = BSML::Lite::CreateFloatingScreen({50, 24}, v3(0, 0.4f, 2.4f), v3(0, 0, 0), 0, false, false);
    if (auto ray = cs->get_gameObject()->GetComponent<VRUIControls::VRGraphicRaycaster*>()) ray->set_enabled(false);
    spareScreen = cs->get_gameObject();
    auto ct = BSML::Lite::CreateText(cs->get_transform(), "", TMPro::FontStyles::Bold, 7.0f, {0, 0}, {50, 24});
    ct->set_alignment(TMPro::TextAlignmentOptions::Center);
    ct->set_richText(true);
    spareText = ct;
  }
  made = true;
  shownCombo = shownScore = spareShown = spareScore = -1, shownLead = 9, shownEnergy = -1;
}

int YourScore() {
  if (!yourScore) return 0;
  auto c = yourScore->_scoreController;
  return c ? c->get_multipliedScore() : 0;
}
void LearnFormat() {
  if (sepKnown || !yourScoreText) return;
  std::string s = static_cast<std::string>(yourScoreText->get_text());
  int digits = (int)std::count_if(s.begin(), s.end(), [](char ch) { return std::isdigit((unsigned char)ch); });
  if (digits < 4) return;
  sepKnown = true, groupSep = 0;
  for (size_t i = 1; i + 1 < s.size(); i++)
    if (!std::isdigit((unsigned char)s[i]) && std::isdigit((unsigned char)s[i - 1])) {
      groupSep = (unsigned char)s[i] < 0x80 ? s[i] : ' ';
      break;
    }
  if (yourPercentText) {
    std::string p = static_cast<std::string>(yourPercentText->get_text());
    auto at = p.find_first_of(".,");
    int n = 0;
    if (at != std::string::npos)
      for (size_t i = at + 1; i < p.size() && std::isdigit((unsigned char)p[i]); i++) n++;
    pctDecimals = std::clamp(n, 0, 2);
  }
  shownScore = -1;
}
}

std::string HerName() {
  auto who = Who();
  return who.name && *who.name ? std::string(who.name) : std::string("Her");
}

void Update() {
  Guard("DuelHud", [] {
    if (!tried) Make();
    if (!made) return;
    auto s = Duel::HerScore();
    LearnFormat();
    float e = std::clamp(s.energy, 0.0f, 1.0f);
    if (herFill && std::abs(e - shownEnergy) > 0.002f) {
      bool wasOut = shownEnergy == 0;
      shownEnergy = e;
      if (fillByAmount && herFillImage) herFillImage->set_fillAmount(e);
      else herFill->set_anchorMax(UnityEngine::Vector2(e, herFill->get_anchorMax().y));
      if (barLabelHer && (e <= 0) != wasOut && !s.failed)
        barLabelHer->set_text(e <= 0 ? fmt::format("{} <size=70%>{}</size>", name, Duel::NoFail() ? "NF" : "OUT") : name);
    }
    if (s.failed && !shownFailed) {
      shownFailed = true;
      auto failed = fmt::format("{} <size=80%>FAILED</size>", name);
      for (auto t : {Ptr(scoreLabelHer), Ptr(barLabelHer)})
        if (t) t->set_text(failed);
      if (herCombo) herCombo->set_text("FAILED");
      if (spareText) reinterpret_cast<HMUI::CurvedTextMeshPro*>(spareText.ptr())->set_text(fmt::format("<color={}>{}</color>", colour, failed));
      if (hudCanvas) LogActive(hudCanvas.ptr());
    }
    if (shownFailed) return;
    if (herCombo && s.combo != shownCombo) shownCombo = s.combo, herCombo->set_text(std::to_string(s.combo));
    if (s.score != shownScore) {
      shownScore = s.score;
      if (herScore) herScore->set_text(Grouped(s.score));
      int notes = s.hits + s.misses;
      float pct = notes > 0 ? 100.0f * (float)s.score / (float)std::max(1, MostSoFar(notes)) : 100.0f;
      if (herPercent) herPercent->set_text(notes > 0 ? fmt::format("{:.{}f}%", pct, pctDecimals) : std::string(""));
      if (herRank) herRank->set_text(notes > 0 ? RankOf(pct) : "");
    }
    int yours = YourScore(), lead = s.score == 0 && yours == 0 ? 9 : s.score > yours ? 1 : s.score < yours ? -1 : 0;
    if (lead != shownLead) {
      shownLead = lead;
      if (scoreLabelYou) scoreLabelYou->set_text(lead == -1 ? "YOU <size=70%>AHEAD</size>" : "YOU");
      if (scoreLabelHer) scoreLabelHer->set_text(lead == 1 ? fmt::format("{} <size=70%>AHEAD</size>", name) : name);
    }
    if (spareText) {
      int packed = s.combo * 4 + (lead == 1 ? 1 : 0);
      if (packed != spareShown || s.score != spareScore) {
        spareShown = packed, spareScore = s.score;
        reinterpret_cast<HMUI::CurvedTextMeshPro*>(spareText.ptr())
            ->set_text(fmt::format("<color={}>{}{}\n<size=60%>COMBO</size> {}   {}</color>", colour, name, lead == 1 ? " <size=60%>AHEAD</size>" : "", s.combo,
                                   Grouped(s.score)));
      }
    }
  });
}

void Hide() {
  if (!tried) return;
  Guard("DuelHud hide", [] {
    if (hudCanvas) UnityEngine::Object::Destroy(hudCanvas.ptr());
    if (spareScreen) UnityEngine::Object::Destroy(spareScreen.ptr());
  });
  hudCanvas = nullptr, spareScreen = nullptr, spareText = nullptr;
  herCombo = nullptr, herScore = nullptr, herPercent = nullptr, herRank = nullptr;
  scoreLabelYou = nullptr, scoreLabelHer = nullptr, barLabelHer = nullptr, shownFailed = false;
  herFill = nullptr, herFillImage = nullptr, yourScore = nullptr, yourScoreText = nullptr, yourPercentText = nullptr;
  groupSep = 0, sepKnown = false, pctDecimals = 1, attempts = 0;
  tried = made = false;
}

namespace {
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
std::string Pct(float p, bool failed) { return failed ? std::string("failed") : p >= 0 ? fmt::format("{:.1f}%", p) : std::string("--"); }

bool OtherScreenNear(V3 at, float within, HMUI::Screen* mine) {
  for (auto sc : UnityEngine::Object::FindObjectsOfType<HMUI::Screen*>()) {
    if (!sc || sc == mine || !sc->get_isActiveAndEnabled() || !sc->_rootViewController) continue;
    auto vc = sc->_rootViewController.unsafePtr();
    if (!vc->get_isActivated()) continue;
    Box b = Measure({vc->get_gameObject()});
    if (b.ok && len(sub(b.c, at)) < within + std::max(b.w, b.h) / 2) return true;
  }
  return false;
}
}

namespace {
float herRanOutAt = -1;
bool herFailed = false;
float youSoFar = -1, youStoppedAt = -1;
std::string Clock(float s) {
  int at = (int)std::lround(std::max(0.0f, s));
  return fmt::format("{}:{:02}", at / 60, at % 60);
}
}
void HerRanOut(float at, bool failed) { herRanOutAt = at, herFailed = failed; }
void YouFailedAt(float soFar, float at) { youSoFar = soFar, youStoppedAt = at; }

constexpr float kWaitForResults = 3.0f;
struct PendingBoard {
  bool on = false;
  float you = 0, her = 0, until = 0;
  bool youFailed = false;
  std::string verdict;
};
PendingBoard pendingBoard;
GlobalNamespace::ResultsViewController* ResultsUp() {
  auto rv = UnityEngine::Object::FindObjectOfType<GlobalNamespace::ResultsViewController*>();
  return rv && rv->get_isActivated() && rv->get_gameObject()->get_activeInHierarchy() ? rv : nullptr;
}
void BuildResult(float you, bool youFailed, float her, std::string const& verdict);

void ShowResult(float you, bool youFailed, float her, std::string const& verdict) {
  HideResult();
  pendingBoard = {true, you, her, Now() + kWaitForResults, youFailed, verdict};
}

void BuildResult(float you, bool youFailed, float her, std::string const& verdict) {
  Guard("DuelHud result", [&] {
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    constexpr float kW = 80, kH = 34, kUnit = 0.02f;
    float bw = kW * kUnit, bh = kH * kUnit;
    V3 ahead = flat(fwd);
    ahead = len(ahead) > 0.1f ? norm(ahead) : v3(0, 0, 1);
    constexpr float kLeft = 50 / RAD;
    boardAt = add(head, v3(-2.4f * std::sin(kLeft), -0.1f, 2.4f * std::cos(kLeft)));
    char const* where = "left of the menu centre, no results screen within 3 s";
    if (auto rv = ResultsUp()) {
      Box r = Measure({rv->get_gameObject()});
      HMUI::Screen* mine = rv->get_screen().unsafePtr();
      if (r.ok) {
        V3 left = add(r.c, mul(r.right, -(r.w / 2 + 0.25f + bw / 2)));
        V3 right = add(r.c, mul(r.right, r.w / 2 + 0.12f + bw / 2));
        V3 below = add(r.c, mul(r.up, -(r.h / 2 + 0.1f + bh / 2)));
        if (!OtherScreenNear(left, bw / 2, mine)) boardAt = left, where = "left of the results";
        else if (!OtherScreenNear(right, bw / 2, mine)) boardAt = right, where = "right of the results";
        else boardAt = below, where = "under the results";
      }
    }
    V3 toBoard = sub(boardAt, head);
    Q turn = Q::LookRotation(len(flat(toBoard)) > 0.1f ? norm(flat(toBoard)) : ahead, v3(0, 1, 0));
    auto fs = BSML::Lite::CreateFloatingScreen({kW, kH}, boardAt, v3(0, 0, 0), 0, false, false);
    if (auto ray = fs->get_gameObject()->GetComponent<VRUIControls::VRGraphicRaycaster*>()) ray->set_enabled(false);
    fs->get_transform()->set_rotation(turn);
    board = fs->get_gameObject();
    bool herIn = her >= 0 && !herFailed;
    bool youWon = !youFailed && you >= 0 && (!herIn || you > her + 0.15f), herWon = herIn && (youFailed || you < 0 || her > you + 0.15f);
    if (youFailed && herFailed && youStoppedAt >= 0 && herRanOutAt >= 0)
      youWon = youStoppedAt > herRanOutAt + 0.5f, herWon = herRanOutAt > youStoppedAt + 0.5f;
    auto column = [&](float x, std::string const& who, std::string const& pct, bool won, std::string const& c, std::string const& under = "") {
      auto t = BSML::Lite::CreateText(fs->get_transform(),
                                      fmt::format("<color={}><size=55%>{}{}</size>\n{}{}</color>", c, who, won ? (who == "YOU" ? " WIN" : " WINS") : "", pct, under.empty() ? "" : "\n<size=40%>" + under + "</size>"),
                                      TMPro::FontStyles::Bold, 8.0f, {x, 4}, {38, 22});
      t->set_alignment(TMPro::TextAlignmentOptions::Center);
      t->set_richText(true);
      t->set_enableWordWrapping(false);
    };
    std::string youUnder = youFailed && youSoFar >= 0 ? fmt::format("{:.1f}% at {}", youSoFar, Clock(youStoppedAt)) : std::string();
    std::string herUnder = herFailed ? fmt::format("{:.1f}% at {}", std::max(0.0f, her), Clock(herRanOutAt))
                           : herRanOutAt >= 0 ? "ran out at " + Clock(herRanOutAt) : std::string();
    std::string ranOut = herUnder;
    column(-20, "YOU", Pct(you, youFailed), youWon, "#FFFFFF", youUnder);
    column(20, Upper(HerName()), herFailed ? std::string("failed") : Pct(her, false), herWon, ColourHex(), herUnder);
    herRanOutAt = -1, herFailed = false, youSoFar = -1, youStoppedAt = -1;
    auto v = BSML::Lite::CreateText(fs->get_transform(), verdict, TMPro::FontStyles::Bold, 4.5f, {0, -12}, {kW - 4, 8});
    v->set_alignment(TMPro::TextAlignmentOptions::Center);
    v->set_enableWordWrapping(false);
    boardUntil = Now() + kResultFor;
    UnityEngine::Object::Destroy(board.ptr(), kResultFor + 1);
  });
}

void TickResult() {
  if (pendingBoard.on) {
    if (Song::Current().active) pendingBoard.on = false;
    else if (ResultsUp() || Now() > pendingBoard.until) {
      auto pb = pendingBoard;
      pendingBoard.on = false;
      BuildResult(pb.you, pb.youFailed, pb.her, pb.verdict);
    }
  }
  if (!board) return;
  if (Now() > boardUntil || Song::Current().active) {
    HideResult();
  }
}

bool ResultShowing(V3* where) {
  if (!board) return false;
  if (where) *where = boardAt;
  return true;
}

void HideResult() {
  if (board) Guard("DuelHud result hide", [] { UnityEngine::Object::Destroy(board.ptr()); });
  board = nullptr, boardUntil = -1;
  pendingBoard.on = false;
}
}
