#include "UI/SoftPanel.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "UI/SoftPanelDraw.hpp"
#include "UnityEngine/FilterMode.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Canvas.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/Sprite.hpp"
#include "UnityEngine/SpriteMeshType.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/TextureWrapMode.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector4.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/Helpers/getters.hpp"

namespace PalSaber::UI::SoftPanel {
namespace {
using D = SoftPanelDraw::Rgba;
constexpr int kR = 32;

D Of(UnityEngine::Color c) { return {c.r, c.g, c.b, c.a}; }
std::map<std::string, SafePtrUnity<UnityEngine::Sprite>> sprites;
UnityEngine::Sprite* Picture(std::string const& key, int w, int h, std::vector<uint8_t> const& px, float border) {
  auto& s = sprites[key];
  if (s) return s.ptr();
  auto t = UnityEngine::Texture2D::New_ctor(w, h, UnityEngine::TextureFormat::RGBA32, false);
  t->set_wrapMode(UnityEngine::TextureWrapMode::Clamp);
  t->set_filterMode(UnityEngine::FilterMode::Bilinear);
  t->LoadRawTextureData(System::IntPtr(const_cast<uint8_t*>(px.data())), (int)px.size());
  t->Apply(false, true);
  t->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  auto sp = UnityEngine::Sprite::Create(t, UnityEngine::Rect(0, 0, (float)w, (float)h), {0.5f, 0.5f}, 100, 0, UnityEngine::SpriteMeshType::FullRect,
                                        UnityEngine::Vector4(border, border, border, border));
  sp->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  s = sp.unsafePtr();
  return s.ptr();
}
std::string Key(char const* what, UnityEngine::Color a, UnityEngine::Color b, float x, float y, float z) {
  char k[200];
  std::snprintf(k, sizeof k, "%s %.3f %.3f %.3f %.3f|%.3f %.3f %.3f %.3f|%.2f %.2f %.2f", what, a.r, a.g, a.b, a.a, b.r, b.g, b.b, b.a, x, y, z);
  return k;
}
UnityEngine::UI::Image* NewImage(UnityEngine::Transform* parent, char const* name) {
  auto go = UnityEngine::GameObject::New_ctor(name);
  auto rt = go->AddComponent<UnityEngine::RectTransform*>();
  rt->SetParent(parent, false);
  auto im = go->AddComponent<UnityEngine::UI::Image*>();
  if (auto m = BSML::Helpers::GetUINoGlowMat()) im->set_material(m);
  im->set_color({1, 1, 1, 1});
  im->set_raycastTarget(false);
  return im;
}
}

UnityEngine::UI::Image* Panel(UnityEngine::Transform* parent, Style const& s, char const* name) {
  float e = kR * s.edgeW / s.radius;
  auto im = NewImage(parent, name);
  im->set_sprite(Picture(Key("panel", s.fill, s.edge, s.radius, s.edgeW, 0), SoftPanelDraw::PanelSize(kR), SoftPanelDraw::PanelSize(kR),
                         SoftPanelDraw::Panel(kR, e, Of(s.fill), s.edgeW > 0 ? Of(s.edge) : Of(s.fill)), kR));
  im->set_type(UnityEngine::UI::Image::Type::Sliced);
  im->set_fillCenter(true);
  Fit(im, s);
  return im;
}

void Fit(UnityEngine::UI::Image* panel, Style const& s) {
  if (!panel || s.radius <= 0 || !panel->get_canvas()) return;
  float ppu = panel->get_pixelsPerUnit();
  if (ppu <= 0) return;
  float want = kR / (ppu * s.radius);
  if (std::fabs(panel->get_pixelsPerUnitMultiplier() - want) > 1e-4f * want) panel->set_pixelsPerUnitMultiplier(want);
}

UnityEngine::UI::Image* Tail(UnityEngine::Transform* parent, Style const& s, float w, float h, char const* name) {
  constexpr float kPx = 16;
  int pw = std::max(8, (int)std::lround(w * kPx)), ph = std::max(6, (int)std::lround(h * kPx));
  auto im = NewImage(parent, name);
  im->set_sprite(Picture(Key("tail", s.fill, s.edge, w, h, s.edgeW), pw, ph, SoftPanelDraw::Tail(pw, ph, s.edgeW * kPx, Of(s.fill), s.edgeW > 0 ? Of(s.edge) : Of(s.fill)), 0));
  im->set_type(UnityEngine::UI::Image::Type::Simple);
  if (auto r = il2cpp_utils::try_cast<UnityEngine::RectTransform>(im->get_transform().unsafePtr()).value_or(nullptr)) r->set_sizeDelta({w, h});
  return im;
}

void SetFlat(UnityEngine::UI::Image* im, UnityEngine::Color c) {
  if (!im) return;
  std::vector<uint8_t> px(4 * 4 * 4);
  for (int i = 0; i < 16; i++) SoftPanelDraw::Put(px, i * 4, Of(c), 1);
  im->set_sprite(Picture(Key("flat", c, c, 0, 0, 0), 4, 4, px, 0));
}
UnityEngine::UI::Image* Flat(UnityEngine::Transform* parent, UnityEngine::Color c, char const* name) {
  auto im = NewImage(parent, name);
  SetFlat(im, c);
  im->set_type(UnityEngine::UI::Image::Type::Simple);
  return im;
}
}
