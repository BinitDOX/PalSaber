#include "Npc/SpeechBubble.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "Config.hpp"
#include "Core/Characters.hpp"
#include "Core/MenuUi.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "HMUI/ImageView.hpp"
#include "Npc/BubblePlace.hpp"
#include "Npc/PhotoWall.hpp"
#include "Npc/Voice.hpp"
#include "TMPro/FontStyles.hpp"
#include "UnityEngine/Time.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "UnityEngine/CanvasGroup.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Image.hpp"
#include "UnityEngine/Vector2.hpp"
#include "VRUIControls/VRGraphicRaycaster.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"
#include "UI/SoftPanel.hpp"
#include "Utils/Guard.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;
namespace BP = BubblePlace;
namespace SoftPanel = UI::SoftPanel;

namespace {
constexpr float kFont = 4.0f, kFontMin = 3.0f, kTextMaxW = 40, kPadX = 3.2f, kPadY = 2.0f, kMinW = 12;
constexpr float kLineH = kFont * 1.25f;
constexpr float kFadeIn = 0.15f, kFadeOut = 0.3f, kVoiceHoldMost = 6;
const SoftPanel::Style kStyle{{0.12f, 0.12f, 0.17f, 1}, {0.50f, 0.52f, 0.62f, 1}, 1.9f, 0.35f};
const UnityEngine::Color kWhite(1, 1, 1, 1);
constexpr float kTailW = 3.6f, kTailH = 2.2f;

std::vector<BP::Box> screens;

UnityEngine::Color ColourOf(std::string const& hex) {
  if (hex.size() != 7 || hex[0] != '#') return UnityEngine::Color(0.35f, 0.95f, 0.9f, 1);
  auto h = [&](size_t i) { return (float)std::strtol(hex.substr(i, 2).c_str(), nullptr, 16) / 255.0f; };
  return UnityEngine::Color(h(1), h(3), h(5), 1);
}
std::string HerColour() {
  auto who = Characters::For(getPluginConfig().Character.GetValue());
  return who.colour && *who.colour ? std::string(who.colour) : std::string("#59F2E6");
}
BP::P3 P(V3 v) { return {v.x, v.y, v.z}; }
V3 V(BP::P3 p) { return v3(p.x, p.y, p.z); }
UnityEngine::RectTransform* Rect(UnityEngine::Component* c) {
  return c ? il2cpp_utils::try_cast<UnityEngine::RectTransform>(c->get_transform().unsafePtr()).value_or(nullptr) : nullptr;
}
}

void SpeechBubble::Show(std::string const& what) {
  if (what.empty()) return;
  words = what;
  life = BP::Seconds(what);
  age = 0, hold = 0;
  fresh = true;
  voiced = false;
  wasBusy = Voice::Busy();
}

void SpeechBubble::Make() {
  auto fs = BSML::Lite::CreateFloatingScreen({w, h}, v3(0, -50, 0), v3(0, 0, 0), 0, true, false);
  UnityEngine::Object::DontDestroyOnLoad(fs->get_gameObject());
  screen = fs->get_gameObject();
  if (auto ray = fs->get_gameObject()->GetComponent<VRUIControls::VRGraphicRaycaster*>()) ray->set_enabled(false);
  group = fs->get_gameObject()->AddComponent<UnityEngine::CanvasGroup*>();
  auto img = fs->get_gameObject()->GetComponentInChildren<HMUI::ImageView*>(true);
  if (img) img->set_enabled(false), bg = img;
  inner = SoftPanel::Panel(fs->get_transform(), kStyle, "PalSaberBubblePanel");
  tail = SoftPanel::Tail(fs->get_transform(), kStyle, kTailW, kTailH, "PalSaberBubbleTail");
  colour = HerColour();
  accent = SoftPanel::Flat(fs->get_transform(), ColourOf(colour), "PalSaberBubbleAccent");
  auto t = BSML::Lite::CreateText(fs->get_transform(), "", TMPro::FontStyles::Normal, kFont, {0, 0}, {kTextMaxW, kLineH * 2});
  t->set_alignment(TMPro::TextAlignmentOptions::Center);
  t->set_richText(false);
  t->set_enableWordWrapping(true);
  t->set_color(kWhite);
  t->set_fontSizeMax(kFont);
  t->set_fontSizeMin(kFontMin);
  label = t;
  shown.clear();
  active = true;
}

void SpeechBubble::Fit() {
  auto t = reinterpret_cast<HMUI::CurvedTextMeshPro*>(label.ptr());
  t->set_enableAutoSizing(false);
  t->set_fontSize(kFont);
  t->set_text(words);
  auto pref = t->GetPreferredValues(words, kTextMaxW, 0);
  float tw = std::clamp(pref.x, kMinW - 2 * kPadX, kTextMaxW), th = std::min(pref.y, kLineH * 2);
  if (pref.y > kLineH * 2 + 0.5f) t->set_enableAutoSizing(true);
  w = tw + 2 * kPadX, h = th + 2 * kPadY;
  if (auto fs = screen->GetComponent<BSML::FloatingScreen*>()) fs->set_ScreenSize({w, h + kTailH});
  if (auto r = Rect(t)) r->set_sizeDelta({tw + 0.5f, th + 0.5f}), r->set_anchoredPosition({0, kTailH / 2});
  if (auto r = Rect(inner.ptr())) {
    r->set_anchorMin({0, 0}), r->set_anchorMax({1, 1});
    r->set_offsetMin({0, kTailH}), r->set_offsetMax({0, 0});
  }
  SoftPanel::Fit(static_cast<UnityEngine::UI::Image*>(inner.ptr()), kStyle);
  if (auto r = Rect(accent.ptr())) {
    r->set_anchorMin({0.5f, 0.5f}), r->set_anchorMax({0.5f, 0.5f});
    r->set_sizeDelta({0.7f, std::max(1.5f, h - 2 * kStyle.radius - 0.6f)}), r->set_anchoredPosition({-w / 2 + kStyle.edgeW + 1.2f, kTailH / 2});
  }
  PlaceTail(tailAt, true);
  shown = words;
}

void SpeechBubble::PlaceTail(float x, bool force) {
  if (!force && std::fabs(x - tailAt) < 0.2f) return;
  tailAt = x;
  if (auto r = Rect(tail.ptr())) {
    r->set_anchorMin({0.5f, 0.5f}), r->set_anchorMax({0.5f, 0.5f});
    r->set_sizeDelta({kTailW, kTailH}), r->set_anchoredPosition({x, kTailH / 2 - h / 2 - kTailH / 2 + kStyle.edgeW});
  }
}

void SpeechBubble::Update(bool may, V3 herHead, float floorY, bool low, V3 eyes, V3 lookDir, bool inMap, float dt) {
  if (life > 0) {
    age += dt;
    bool busy = Voice::Busy();
    if (!busy) wasBusy = false;
    if (age < 1.5f && busy && !wasBusy) voiced = true;
    bool held = voiced && busy && age > life && hold < kVoiceHoldMost;
    if (held) hold += dt, age = life;
    else if (age > life) voiced = false;
    if (age >= life + kFadeOut) life = 0;
  }
  bool want = may && life > 0;
  if (!want) {
    if (screen && active) screen->SetActive(false), active = false;
    alpha = 0;
    return;
  }
  Guard("Speech bubble", [&] {
    if (!screen) Make();
    if (!label) return;
    if (!active) screen->SetActive(true), active = true;
    if (std::string c = HerColour(); c != colour && accent) colour = c, SoftPanel::SetFlat(static_cast<UnityEngine::UI::Image*>(accent.ptr()), ColourOf(c));
    if (fresh || words != shown) Fit(), fresh = false;
    screensAt -= dt;
    if (screensAt <= 0) {
      screensAt = 0.5f;
      screens.clear();
      if (!inMap)
        for (auto& s : MenuUi::Screens(eyes)) screens.push_back({s.yawMin, s.yawMax, s.distance});
    }
    BP::In in;
    in.herHead = P(herHead), in.floorY = floorY, in.low = low, in.eyes = P(eyes), in.look = P(lookDir), in.inMap = inMap;
    in.heightUnits = h + kTailH, in.widthUnits = w;
    in.screens = screens.data(), in.nScreens = (int)screens.size();
    V3 wm, wf;
    if (!inMap && PhotoWall::Where(wm, wf)) in.wall = true, in.wallMid = P(wm), in.wallFacing = P(wf);
    auto o = BP::Place(in);
    PlaceTail(o.tailX, false);
    float target = !o.show ? 0.0f : age > life ? std::max(0.0f, 1 - (age - life) / kFadeOut) : 1.0f;
    alpha = target > alpha ? std::min(target, alpha + dt / kFadeIn) : std::max(target, alpha - dt / kFadeOut);
    if (group) static_cast<UnityEngine::CanvasGroup*>(group.ptr())->set_alpha(alpha);
    SoftPanel::Fit(static_cast<UnityEngine::UI::Image*>(inner.ptr()), kStyle);
    auto tr = screen->get_transform();
    tr->set_position(V(o.at));
    top = o.at.y + 0.5f * (h + kTailH) * BP::kUnit * o.scale;
    tr->set_localScale(v3(BP::kUnit * o.scale, BP::kUnit * o.scale, BP::kUnit * o.scale));
    V3 away = sub(V(o.at), eyes);
    if (len(away) > 0.05f) tr->set_rotation(M::look(away));
  });
}

void SpeechBubble::Destroy() {
  if (screen) UnityEngine::Object::Destroy(screen.ptr());
  screen = nullptr;
  active = false;
}
}
