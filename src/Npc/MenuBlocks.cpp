#include "Npc/MenuBlocks.hpp"

#include "GlobalNamespace/MenuEnvironmentManager.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::MenuBlocks {
namespace {
using namespace M;
SafePtrUnity<GlobalNamespace::MenuEnvironmentManager> readFrom;
std::vector<Block> const measured = Measured();
std::vector<Block> blocks = measured;

bool IsBlock(V3 mid, V3 half) {
  float most = std::max({half.x, half.y, half.z}), least = std::min({half.x, half.y, half.z});
  return most < 0.6f && least > 0.12f && mid.y - half.y < 0.9f && mid.y + half.y > 0.05f && len(flat(mid)) < 5;
}

int Read(GlobalNamespace::MenuEnvironmentManager* env) {
  blocks = measured;
  int seen = 0, logged = 0, found = 0;
  for (auto part : env->____data) {
    auto go = part ? part->____wrapper : nullptr;
    if (!go || !go->get_activeInHierarchy()) continue;
    for (auto r : go->GetComponentsInChildren<UnityEngine::MeshRenderer*>(false)) {
      if (!r || !r->get_enabled()) continue;
      seen++;
      auto w = r->get_bounds();
      V3 mid = w.m_Center, half = w.m_Extents;
      if (!IsBlock(mid, half)) {
        if (logged < 12 && mid.y - half.y < 0.9f && len(flat(mid)) - std::max(half.x, half.z) < 3.5f && std::max({half.x, half.y, half.z}) > 0.3f)
          logged++, ((void)0);
        continue;
      }
      Block b = Box(mid, v3(half.x, 0, 0), v3(0, half.y, 0), v3(0, 0, half.z));
      auto f = r->GetComponent<UnityEngine::MeshFilter*>();
      if (auto mesh = f ? f->get_sharedMesh() : nullptr) {
        auto m = mesh->get_bounds();
        auto t = r->get_transform();
        V3 c = m.m_Center, e = m.m_Extents, at = t->TransformPoint(c);
        if (len(sub(at, mid)) < 0.05f) {
          auto axis = [&](V3 d) { return sub(V3(t->TransformPoint(add(c, d))), at); };
          b = Box(at, axis(v3(e.x, 0, 0)), axis(v3(0, e.y, 0)), axis(v3(0, 0, e.z)));
        }
      }
      blocks.push_back(b);
      if (++found <= 40) ((void)0);
    }
  }
  return found;
}
}

std::vector<Block> const& Now() {
  Guard("Menu blocks", [&] {
    static int lookedAt = -1;
    int frame = UnityEngine::Time::get_frameCount();
    if (readFrom || frame == lookedAt) return;
    lookedAt = frame;
    auto env = UnityEngine::Object::FindObjectOfType<GlobalNamespace::MenuEnvironmentManager*>();
    if (!env) return;
    if (Read(env)) readFrom = env;
  });
  return blocks;
}
}
