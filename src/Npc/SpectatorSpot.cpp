#include "Npc/SpectatorSpot.hpp"
#include "Npc/PlayerInput.hpp"

#include <vector>

#include "Core/Song.hpp"
#include "GlobalNamespace/CoreGameHUDController.hpp"
#include "Npc/SpectatorChoice.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/UI/Graphic.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "logging.hpp"

namespace PalSaber::SpectatorSpot {
using namespace M;

namespace {
struct Corners {
  V3 at[4];
};
std::vector<Corners> panels;
std::vector<SpectatorChoice::Box> boxes;

V3 Head() {
  V3 at;
  return PlayerInput::Head(at) ? at : v3(0, 1.6f, 0);
}

std::vector<SpectatorChoice::Panel> Seen(V3 head) {
  std::vector<SpectatorChoice::Panel> out;
  for (auto& c : panels) {
    SpectatorChoice::Panel p{180, -180, 90, -90};
    bool ahead = true;
    for (V3 w : c.at) {
      V3 d = sub(w, head);
      ahead = ahead && d.z > 1;
      float yaw = std::atan2(d.x, d.z) * RAD, up = std::atan2(d.y, std::hypot(d.x, d.z)) * RAD;
      p.left = std::min(p.left, yaw), p.right = std::max(p.right, yaw);
      p.low = std::min(p.low, up), p.high = std::max(p.high, up);
    }
    if (ahead && p.right - p.left < 25) out.push_back(p);
  }
  return out;
}
}

void Look(UnityEngine::Transform* self) {
  panels.clear();
  boxes.clear();
  Guard("SpectatorSpot panels", [&] {
    auto hud = UnityEngine::Object::FindObjectOfType<GlobalNamespace::CoreGameHUDController*>();
    if (!hud) return;
    for (auto g : hud->get_gameObject()->GetComponentsInChildren<UnityEngine::UI::Graphic*>()) {
      if (!g || !g->get_enabled()) continue;
      auto rt = g->get_rectTransform();
      if (!rt) continue;
      ArrayW<UnityEngine::Vector3> w(il2cpp_array_size_t(4));
      rt->GetWorldCorners(w);
      Corners c;
      for (int i = 0; i < 4; i++) c.at[i] = w[i];
      panels.push_back(c);
    }
  });
  Guard("SpectatorSpot surroundings", [&] {
    for (auto r : UnityEngine::Object::FindObjectsOfType<UnityEngine::MeshRenderer*>()) {
      if (!r || !r->get_enabled()) continue;
      auto b = r->get_bounds();
      V3 c = b.get_center(), e = b.get_extents();
      if (std::abs(c.x) < 0.8f || std::abs(c.x) - e.x > 3.2f || c.z - e.z > 3.2f || c.z + e.z < 0.3f) continue;
      if (c.y + e.y < 0.3f || c.y - e.y > 2 || e.x > 1.2f || e.z > 1.5f) continue;
      if (self && r->get_transform()->IsChildOf(self)) continue;
      boxes.push_back({c.x, c.y, c.z, e.x, e.y, e.z});
    }
  });
  float left = 0, right = 0;
  for (auto& p : Seen(Head())) left = std::min(left, p.left), right = std::max(right, p.right);
}

Spot Pick(float side) {
  V3 head = Head();
  bool wide = Song::Current().customGeometry;
  auto c = SpectatorChoice::Choose(head.x, head.y, head.z, side, wide, Seen(head), boxes,
                                   [](float a, float b) { return Rng::Range(a, b); });
  V3 p = v3(c.x, 0, c.z);
  V3 you = v3(std::clamp(head.x, -0.4f, 0.4f), 0, std::clamp(head.z, -0.4f, 0.4f));
  return {p, std::atan2(you.x - p.x, you.z - p.z) * RAD + Rng::Jitter(8)};
}
bool Good(V3 pos) {
  V3 head = Head();
  auto c = SpectatorChoice::Judge(head.x, head.y, head.z, pos.x, pos.z, false, Seen(head), boxes);
  if (c.blocked || c.covers > 2)
    ((void)0);
  return !c.blocked && c.covers <= 2;
}
}
