#include "Npc/PlayerHands.hpp"

#include "Npc/PlayerInput.hpp"

#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::PlayerHands {
namespace {
using GlobalNamespace::VRController;
constexpr float kScanEvery = 1.0f;

SafePtrUnity<VRController> hands[2];
bool live[2] = {false, false};
int generation[2] = {0, 0};
int lastFrame = -1;
float nextScan = 0;

bool Usable(SafePtrUnity<VRController>& c) { return c && c->get_isActiveAndEnabled(); }
}

void Update() {
  int frame = UnityEngine::Time::get_frameCount();
  if (frame == lastFrame) return;
  lastFrame = frame;
  bool was[2] = {live[0], live[1]};
  bool replaced[2] = {false, false};
  for (int h : {0, 1}) {
    live[h] = Usable(hands[h]);
  }
  if (!live[0] || !live[1]) {
    float now = UnityEngine::Time::get_realtimeSinceStartup();
    if (now >= nextScan) {
      nextScan = now + kScanEvery;
      for (auto c : UnityEngine::Object::FindObjectsOfType<VRController*>()) {
        if (!c || !c->get_isActiveAndEnabled()) continue;
        int node = c->get_node().value__;
        int h = node == UnityEngine::XR::XRNode::RightHand.value__  ? 1
                : node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0
                                                                    : -1;
        if (h < 0 || live[h]) continue;
        hands[h] = c;
        live[h] = replaced[h] = true;
      }
    }
  }
  for (int h : {0, 1}) {
    if (live[h] == was[h] && !replaced[h]) continue;
    generation[h]++;
  }
}

VRController* Get(int hand) {
  if (hand < 0 || hand > 1 || !live[hand]) return nullptr;
  if (!hands[hand]) return nullptr;
  return hands[hand].ptr();
}

int Generation(int hand) { return hand < 0 || hand > 1 ? 0 : generation[hand]; }
}
