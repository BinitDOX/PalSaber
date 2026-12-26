#include "Npc/PlayerInput.hpp"

#include "GlobalNamespace/OVRInput.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/XR/XRNode.hpp"

using GlobalNamespace::OVRInput;
using GlobalNamespace::VRController;

namespace PalSaber::PlayerInput {
using namespace M;
namespace {
OVRInput::Controller Ctrl(int hand) { return hand ? OVRInput::Controller::RTouch : OVRInput::Controller::LTouch; }

bool RealDown(int hand, Button b) {
  switch (b) {
    case Button::Grip: return OVRInput::Get(OVRInput::Button::PrimaryHandTrigger, Ctrl(hand));
    case Button::Trigger: return OVRInput::Get(OVRInput::Button::PrimaryIndexTrigger, Ctrl(hand));
    case Button::A: return OVRInput::Get(OVRInput::Button::One, Ctrl(hand));
    case Button::B: return OVRInput::Get(OVRInput::Button::Two, Ctrl(hand));
  }
  return false;
}

}

bool Head(V3& position, V3& forward) {
  auto cam = UnityEngine::Camera::get_main();
  if (!cam) return false;
  auto t = cam->get_transform();
  position = t->get_position(), forward = t->get_forward();
  return true;
}

bool Down(int hand, Button b) {
  if (hand != 0 && hand != 1) return false;
  return RealDown(hand, b);
}
float StickSq(int hand) {
  if (hand != 0 && hand != 1) return 0;
  auto s = OVRInput::Get(OVRInput::Axis2D::PrimaryThumbstick, Ctrl(hand));
  return s.x * s.x + s.y * s.y;
}
}
