#include "Npc/HandHaptics.hpp"

#include <algorithm>
#include <utility>

#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/OculusVRHelper.hpp"
#include "GlobalNamespace/UnityXRHelper.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "Npc/HeadShape.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "metacore/shared/input.hpp"
#include "logging.hpp"

namespace PalSaber::HandHaptics {
namespace {
constexpr float kRearm = 0.33f;
constexpr float kFrequency = 0.5f;
constexpr float kClickTime = 0.035f, kClickStrength = 0.35f;
constexpr float kHeadTime = 0.07f, kHeadStrength = 0.6f;
constexpr float kPatTime = 0.10f, kPatStrength = 0.8f, kPatGap = 0.06f;
constexpr float kPatHold = 0.25f;
constexpr float kHoldPulse = 0.12f, kHoldEvery = 0.08f, kHoldStrength = 0.15f;
constexpr float kTugMin = 0.15f, kTugTime = 0.07f, kTugEvery = 0.45f;
constexpr float kYankTime = 0.12f, kYankStrength = 0.6f;
constexpr float kHoldMax = 0.5f;
constexpr float kAccentTime = 0.18f, kAccentStrength = 0.9f, kAccentGap = 0.15f;

bool inRange[2] = {false, false}, headRange[2] = {false, false};
int lastHolding = -1;
float nextHold = 0, nextTug = 0;
float activeUntil[2] = {0, 0};
float stopAt[2] = {0, 0};

SafePtrUnity<GlobalNamespace::UnityXRHelper> unityXr;
SafePtrUnity<GlobalNamespace::OculusVRHelper> oculus;
float nextLookup = 0;
bool loggedHelper = false;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

UnityEngine::XR::XRNode Node(int c) {
  return c == 0 ? UnityEngine::XR::XRNode::LeftHand : UnityEngine::XR::XRNode::RightHand;
}
GlobalNamespace::OVRInput::Controller Ctrl(int c) {
  return c == 0 ? GlobalNamespace::OVRInput::Controller::LTouch : GlobalNamespace::OVRInput::Controller::RTouch;
}

void FindHelper() {
  if ((unityXr && unityXr->get_isActiveAndEnabled()) || (oculus && oculus->get_isActiveAndEnabled())) return;
  float now = Now();
  if (now < nextLookup) return;
  nextLookup = now + 2;
  unityXr.clear();
  oculus.clear();
  for (auto h : UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::UnityXRHelper*>())
    if (h && h->get_isActiveAndEnabled()) {
      unityXr = static_cast<GlobalNamespace::UnityXRHelper*>(h);
      break;
    }
  if (!unityXr)
    for (auto h : UnityEngine::Resources::FindObjectsOfTypeAll<GlobalNamespace::OculusVRHelper*>())
      if (h && h->get_isActiveAndEnabled()) {
        oculus = static_cast<GlobalNamespace::OculusVRHelper*>(h);
        break;
      }
  if (!loggedHelper) {
    loggedHelper = true;
  }
}

void Pulse(int c, float duration, float strength, char const* what = nullptr) {
  if (c < 0 || c > 1) return;
  if (what) {
    bool off = MetaCore::Input::IsHapticsDisabled();
  }
  Guard("HandHaptics pulse", [&] {
    FindHelper();
    float now = Now();
    if (unityXr) {
      unityXr->TriggerHapticPulse(Node(c), duration, strength, kFrequency);
    } else {
      if (oculus) oculus->TriggerHapticPulse(Node(c), duration, strength, kFrequency);
      else GlobalNamespace::OVRInput::SetControllerVibration(kFrequency, strength, Ctrl(c));
      stopAt[c] = now + duration;
    }
    activeUntil[c] = now + duration;
  });
}

void Stop(int c) {
  if (c < 0 || c > 1 || activeUntil[c] <= 0) return;
  activeUntil[c] = 0;
  stopAt[c] = 0;
  Guard("HandHaptics stop", [&] {
    if (unityXr) unityXr->StopHaptics(Node(c));
    else if (oculus) oculus->StopHaptics(Node(c));
    else GlobalNamespace::OVRInput::SetControllerVibration(0, 0, Ctrl(c));
  });
}
}

static bool Held(int holding, int c) { return holding == c || holding == 2; }

void Update(float const nearDist[2], float const nearHead[2], int holding, float tug, bool pat, float level) {
  float now = Now();
  for (int c = 0; c < 2; c++) {
    if (stopAt[c] > 0 && now >= stopAt[c]) Stop(c);
    else if (stopAt[c] <= 0 && activeUntil[c] > 0 && now > activeUntil[c] + 0.5f) activeUntil[c] = 0;
    auto entered = [&](bool& in, float dist, float enter, float leave) {
      float d = Held(holding, c) ? 0 : dist;
      if (d < 0) return false;
      bool now = in ? d <= leave : d < enter;
      return std::exchange(in, now) != now && now && !Held(holding, c);
    };
    bool head = entered(headRange[c], nearHead[c], HeadShape::kTouch, HeadShape::kLeft);
    bool hand = entered(inRange[c], nearDist[c], kGrabRange, kRearm);
    if (now < activeUntil[c]) continue;
    if (head) Pulse(c, kHeadTime, kHeadStrength, "head touch");
    else if (hand) Pulse(c, kClickTime, kClickStrength, "companion hand in reach");
  }

  if (holding != lastHolding) {
    for (int c = 0; c < 2; c++)
      if (Held(lastHolding, c) && !Held(holding, c)) Stop(c);
    bool more = holding == 2 && lastHolding >= 0;
    lastHolding = holding;
    if (!more) nextHold = 0, nextTug = now + 0.3f;
    if (pat && (holding == 0 || holding == 1)) {
      Pulse(holding, kPatTime, kPatStrength, "a pat");
      nextHold = now + kPatTime + kPatGap;
    }
  }
  if (holding < 0 || holding > 2) return;
  if (tug > kTugMin && now >= nextTug) {
    for (int c = 0; c < 2; c++)
      if (Held(holding, c)) Pulse(c, kTugTime, 0.15f + 0.3f * std::min(tug, 1.0f));
    nextTug = now + kTugEvery;
    nextHold = now + kTugTime;
  } else if (now >= nextHold) {
    float base = pat ? kPatHold : kHoldStrength;
    for (int c = 0; c < 2; c++)
      if (Held(holding, c)) Pulse(c, kHoldPulse, base + (kHoldMax - base) * std::clamp(level, 0.0f, 1.0f));
    nextHold = now + kHoldEvery;
  }
}

void Accent(int controller) {
  if (controller < 0 || controller > 1) return;
  Pulse(controller, kAccentTime, kAccentStrength);
  nextHold = nextTug = Now() + kAccentTime + kAccentGap;
}

void Release(int controller, bool yanked) {
  if (controller < 0 || controller > 1) return;
  if (yanked) Pulse(controller, kYankTime, kYankStrength);
  else Stop(controller);
  if (lastHolding == controller) lastHolding = -1;
  else if (lastHolding == 2) lastHolding = 1 - controller;
}

void Clap(int controller, float strength) {
  strength = std::clamp(strength, 0.0f, 1.0f);
  Pulse(controller, 0.10f + 0.05f * strength, 0.85f + 0.15f * strength, "a clap or a catch");
}

void Tap(int controller, bool firm) {
  if (Held(lastHolding, controller)) return;
  Pulse(controller, firm ? 0.14f : 0.05f, firm ? 0.6f : 0.35f);
}

void Squeeze(int controller, float strength) {
  static float next = 0;
  static int frameOf = -1;
  if (controller < 0 || controller > 1) return;
  float now = Now();
  bool begins = now - next > 0.3f || frameOf != controller;
  if (!begins && now < next) return;
  frameOf = controller, next = now + kHoldEvery;
  Pulse(controller, kHoldPulse, begins ? 0.55f : std::clamp(strength, 0.0f, kHoldMax), begins ? "nose pinch" : nullptr);
}

void StopAll() {
  for (int c = 0; c < 2; c++) Stop(c);
  lastHolding = -1;
}
}
