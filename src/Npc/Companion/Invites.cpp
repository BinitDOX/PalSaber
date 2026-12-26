#include "Brain/StretchWish.hpp"
#include "Npc/GameHands.hpp"
#include "Npc/Companion/State.hpp"
#include "Npc/PlayerHands.hpp"

namespace PalSaber {

char const* CompanionState::CantJoin() const {
  if (world.context != GameContext::Menu) return "not in the menu";
  if (holdingWith >= 0 || pendingHold >= 0 || patWith >= 0) return "holding hands or being patted";
  if (MenuLaser::PointersTaken()) return "menu pointers in use";
  if (HighFive::ArmBusy()) return "a high five";
  if (HandOver::HasPending()) return "saber hand-over pending";
  if (Catch::Playing()) return "playing catch";
  if (motion.Lying()) return "lying down";
  if (brain.Droppable()) return nullptr;
  std::string cur = brain.CurrentId();
  for (char const* id : {"explore-menu", "dance", "come-here", "shooed", "yawn", "phone", "go-sit", "stand-up", "move-chair"})
    if (cur == id) return nullptr;
  return "current action not interruptible";
}

void CompanionState::DropWalk() {
  brain.Abort(*this);
  StopHere();
}
void CompanionState::StopHere() {
  Spot to;
  bool sit;
  if (!motion.Heading(to, sit) && !motion.PushingSeat()) return;
  motion.Hold();
  motion.Loop("Idle_Loop", 0.3f);
}

int CompanionState::UpdateInvites(float dt, V3 playerHead, V3 playerFwd) {
  if (world.context != GameContext::Menu || !self) {
    armsUp.Reset(), floorTap.Reset();
    callLeft = tapQuiet[0] = tapQuiet[1] = 0;
    FloorSit::ForgetCall();
    return 0;
  }
  Invites::FloorTap::Hand in[2];
  bool there[2] = {false, false}, fake[2] = {false, false};
  float up[2] = {-9, -9};
  for (auto& [p, node] : pat.Grips()) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    in[i].grip = p, there[i] = true;
    if (auto c = PlayerHands::Get(i)) in[i].forward = rot(c->get_transform()->get_rotation(), v3(0, 0, 1));
  }
  for (int i : {0, 1}) {
    in[i].found = there[i] && !GameHands::Taken() && !Catch::Owns(i) && !patClaims[i] && patWith != i && !Holds(i) && pendingHold != i;
    if (there[i]) up[i] = in[i].grip.y - playerHead.y;
  }

  float was = armsUp.Held();
  armsUp.Update(in[0].found && in[1].found, up[0], up[1], dt);
  float held = armsUp.Held();
  if (held <= 0) {
    if (was > 0.8f && was < kArmsUp) ((void)0);
    armsSeen = armsAnswered = armsLogged = false;
  } else if (!armsAnswered && brain.CurrentId() != "stretch") {
    V3 to = flat(sub(playerHead, Position())), ahead = flat(rot(self->get_rotation(), v3(0, 0, 1)));
    bool sees = LooksAtYou(body->HeadPivot()->get_position(), playerHead) || (len(to) > 0.05f && dot(norm(to), norm(ahead)) > std::cos(110 * DEG));
    float need = brain.CurrentId() == "phone" ? kArmsUp + 1.5f : kArmsUp;
    char const* why = !sees ? "player not in view" : FloorSit::Active() ? "sitting on the floor" : CantJoin();
    if (!why && !armsSeen && held > need - 1.3f) {
      armsSeen = true;
      gaze.LookAtPlayer(2.5f);
      FaceMicro(MicroKind::BrowFlash, 0.8f);
    }
    if (held >= need) {
      if (why) {
        if (!armsLogged) ((void)0);
        armsLogged = true;
      } else {
        armsAnswered = true;
        Nudge("player stretch");
        DropWalk();
        StretchWish::Along();
        brain.ForceNext("stretch");
      }
    }
  }

  int hand = 0;
  V3 at;
  auto heard = floorTap.Update(in, self->get_position().y, Position(), dt, hand, at);
  tapLog -= dt;
  float low = 0;
  if (auto miss = floorTap.Miss(low); miss && tapLog <= 0) tapLog = 3, ((void)0);
  using Heard = Invites::FloorTap::Heard;
  bool canLook = !motion.Lying() && !MenuLaser::PointersTaken();
  if (heard != Heard::None) {
    tapQuiet[hand] = 0.6f;
    if (!fake[hand]) HandHaptics::Tap(hand, heard == Heard::Two);
  }
  if (heard == Heard::One && canLook) {
    gaze.LookAt(at, 0.9f);
    FaceMicro(MicroKind::BrowFlash, 0.7f);
  } else if (heard == Heard::Two) {
    bool beside = FloorSit::Active() && !FloorSit::leaving && len(flat(sub(Position(), playerHead))) < 1.5f;
    if (canLook) gaze.LookAtPlayer(2.5f), Face(Expression::Joy, 0.6f, 2.5f);
    if (beside) {
    } else if (!FloorSit::Active() && brain.CurrentId() == "sit-floor" && !brain.Droppable()) {
    } else {
      callLeft = 8, callLogged = false;
      FloorSit::Call({playerHead, playerFwd, at});
      if (FloorSit::Active()) FloorSit::AskUp("player tapped the floor");
    }
  }
  if (callLeft > 0) {
    callLeft -= dt;
    char const* why = FloorSit::Active() ? "getting up from the floor" : CantJoin();
    if (!why) {
      callLeft = 0;
      Nudge("a tap on the floor");
      HeadTilt(3, Rng::Chance(0.5f) ? 7.0f : -7.0f, 0.9f);
      Say(Rng::Chance(0.5f) ? "coming~" : "next to you? hehe, okay~");
      DropWalk();
      brain.ForceNext("sit-floor");
    } else {
      if (!callLogged) ((void)0);
      callLogged = true;
      if (callLeft <= 0) FloorSit::ForgetCall(), ((void)0);
    }
  }
  int mask = held > 0.25f ? 3 : 0;
  for (int i : {0, 1}) {
    tapQuiet[i] -= dt;
    if (tapQuiet[i] > 0) mask |= 1 << i;
  }
  return mask;
}
}
