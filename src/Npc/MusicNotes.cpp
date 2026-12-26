#include "Npc/MusicNotes.hpp"

#include <algorithm>
#include <cmath>

#include "Npc/Content.hpp"
#include "Npc/SoftSounds.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::MusicNotes {
using namespace M;
namespace {
constexpr int kPool = 12;
constexpr char const* kNames[] = {"note", "notepair"};

struct Note {
  SafePtrUnity<UnityEngine::GameObject> go;
  float left = 0, length = 1, size = 1, phase = 0;
  V3 at{0, 0, 0}, drift{0, 0, 0};
};
Note notes[kPool];
SafePtrUnity<UnityEngine::Material> paint[2];
V3 head{0, 0, 0}, away{1, 0, 0};
int last = 0;
}

void Preload() {
  SoftSounds::Preload();
  Guard("MusicNotes::Preload", [] {
    int made = 0;
    for (int i = 0; i < kPool; i++) {
      auto& n = notes[i];
      if (n.go) continue;
      auto prefab = Content::Prop(kNames[i % 2]);
      if (!prefab) return;
      auto go = UnityEngine::Object::Instantiate(prefab);
      go->set_name("PalSaberNote");
      UnityEngine::Object::DontDestroyOnLoad(go);
      go->SetActive(false);
      n.go = go;
      n.left = 0;
      made++;
      if (auto r = go->GetComponent<UnityEngine::Renderer*>()) {
        if (!paint[i % 2]) paint[i % 2] = r->get_material();
        else r->set_sharedMaterial(paint[i % 2].ptr());
      }
    }
    if (made) ((void)0);
  });
}

void Colour(float const (&c)[3]) {
  for (auto& p : paint)
    if (p) p->SetColor(StringW("_Color"), UnityEngine::Color(c[0], c[1], c[2], 1));
}

void Emit(bool small) {
  Note* n = nullptr;
  for (int k = 1; k <= kPool && !n; k++)
    if (auto& c = notes[(last + k) % kPool]; c.go && c.left <= 0) n = &c, last = (last + k) % kPool;
  if (!n) return;
  n->length = n->left = Rng::Range(1.3f, 1.9f);
  n->size = (small ? 0.75f : 1.15f) * Rng::Range(0.85f, 1.15f);
  n->phase = Rng::Range(0, 2 * PI);
  n->at = add(head, add(mul(away, Rng::Range(0.17f, 0.23f)), v3(0, Rng::Range(0.02f, 0.12f), 0)));
  n->drift = add(mul(away, Rng::Range(0.03f, 0.10f)), v3(0, Rng::Range(0.16f, 0.24f), 0));
  n->go->SetActive(true);
  SoftSounds::Chime(n->at);
}

void Clear() {
  for (auto& n : notes) {
    n.left = 0;
    if (n.go && n.go->get_activeSelf()) n.go->SetActive(false);
  }
}

void LateUpdate(V3 headNow, V3 player, bool inMap, float dt) {
  head = headNow;
  V3 to = norm(flat(sub(player, head)));
  away = inMap ? v3(head.x < 0 ? -1.0f : 1.0f, 0, 0) : v3(to.z, 0, -to.x);
  for (auto& n : notes) {
    if (n.left <= 0) continue;
    n.left -= dt;
    if (!n.go) continue;
    if (n.left <= 0) {
      n.go->SetActive(false);
      continue;
    }
    n.at = add(n.at, mul(n.drift, dt));
    float t = 1 - n.left / n.length, wave = std::sin(n.phase + t * 7);
    float s = n.size * smoothstep(std::min(t / 0.15f, (1 - t) / 0.45f));
    V3 across = v3(to.z, 0, -to.x), at = add(n.at, mul(across, 0.018f * wave));
    auto tr = n.go->get_transform();
    tr->SetPositionAndRotation(at, qmul(look(norm(sub(at, player))), euler(0, 0, 12 * wave)));
    tr->set_localScale(v3(s, s, s));
  }
}
}
