#pragma once
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "Brain/Intention.hpp"
#include "Npc/Body.hpp"
#include "Npc/SeatSpace.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace PalSaber {
struct Spot {
  M::V3 pos;
  float yaw = 0;
};

class Motion {
 public:
  void Bind(UnityEngine::Transform* root, Body* body) {
    animCache.clear();
    this->root = root;
    this->body = body;
  }
  void SetSeats(std::vector<SeatSpace::Seat> s) { seats = std::move(s); }
  void SetYou(M::V3 head, float songLane, bool frontOk = false) { around.you = M::flat(head), around.lane = songLane, passFront = frontOk; }
  std::vector<SeatSpace::Seat> const& Seats() const { return seats; }
  Spot Free(Spot s, float need = SeatSpace::kStand) const;
  bool StandsInSeat() const;
  void StepOut(float speed);
  char const* LastMove() const { return lastMove; }
  void LoopOwnerGone();
  void StopHere();
  void PlaceStanding(Spot s);
  void PlaceSeated(Spot seat);
  void WalkTo(Spot s);
  void StepTo(Spot s, float speed);
  M::V3 StepLeft(float& speed) const;
  bool Dashing() const;
  void WalkToSeat(Spot seat);
  void WalkStraight(Spot s, float speed);
  void SetWalkSpeed(float speed) { walkSpeed = speed > 0.05f ? speed : walkSpeed; }
  void SetTiredPace(float pace) { tiredPace = pace < 0.8f ? 0.8f : pace > 1 ? 1.0f : pace; }
  void NoteClipSpeed(float speed) { clipSpeed = speed, paced = false; }
  void StandUp();
  void LieDown();
  void SitUp(bool thenStand = false);
  bool Lying() const { return lying; }
  float LieBlend() const { return lieBlend; }
  Spot const& Seat() const { return seat; }
  void Hold();
  void PushSeat(UnityEngine::Transform* prop, Spot from, Spot to, bool sitAfter = true);
  void NoSitAfterPush() { pushSits = false; }
  bool PushedSeatMoved(Spot& where) {
    if (!seatMoved) return false;
    where = seat;
    seatMoved = false;
    return true;
  }

  void Loop(char const* state, float fade);
  void Once(char const* state, float fade);
  void StopOnce(char const* state);
  bool OnceDone() const { return onceLeft <= 0; }
  bool HasAnim(char const* state) const {
    if (!body || !state) return false;
    for (auto& [name, has] : animCache)
      if (name == state) return has;
    bool has = body->HasState(state);
    if (has || (root && root->get_gameObject()->get_activeInHierarchy())) animCache.emplace_back(state, has);
    return has;
  }

  void Update(float dt);
  void SetMinRadius(float r) { minRadius = r; }
  bool Busy() const { return phase != Phase::Still; }
  bool Heading(Spot& to, bool& thenSit) const {
    if ((phase != Phase::Walking && phase != Phase::Turning) || straight || sideways || jog || pushAfterWalk) return false;
    thenSit = sitAfterWalk, to = sitAfterWalk ? seat : target;
    return true;
  }
  bool PushingSeat() const { return phase == Phase::Pushing || (pushAfterWalk && (phase == Phase::Walking || phase == Phase::Turning)); }
  Posture CurrentPosture() const { return posture; }
  std::string PhaseName() const;
  bool LookAhead(M::V3& target) const;

 private:
  bool passFront = false;
  enum class Phase { Still, Walking, Turning, SittingDown, StandingUp, Pushing, LyingDown, SittingUp };
  void Face(float yaw);
  float Yaw() const;
  void StartWalk(Spot s, bool thenSit);
  void GoRound(M::V3 goal);
  void ClearPush();
  void EndJog();
  void ClearLie();

  UnityEngine::Transform* root = nullptr;
  Body* body = nullptr;
  std::vector<SeatSpace::Seat> seats;
  SeatSpace::Around around;
  std::vector<M::V3> route;
  char const* lastMove = "placed";
  std::string afterStand;
  std::string stepLoop;
  Phase phase = Phase::Still;
  Posture posture = Posture::Standing;
  float fromAngle = 0, toAngle = 0, fromRadius = 0, toRadius = 0, pathLen = 1, travelled = 0;
  bool straight = false;
  M::V3 straightFrom;
  bool sideways = false;
  bool jog = false;
  float curSpeed = 0;
  float walkSpeed = 0.85f;
  float tiredPace = 1;
  bool paced = false;
  float clipSpeed = 1;
  Spot target;
  bool sitAfterWalk = false;
  Spot seat;
  float phaseTime = 0, phaseLength = 0;
  bool lying = false, standAfterLying = false;
  float lieBlend = 0;
  M::V3 standFrom, standTo;
  std::string loop = "Idle_Loop";
  SafePtrUnity<UnityEngine::Transform> pushed;
  mutable std::vector<std::pair<std::string, bool>> animCache;
  Spot pushFrom, pushTo;
  bool pushAfterWalk = false, seatMoved = false, pushSits = true;
  float pushT = 0, pushLen = 1;
  float onceLeft = 0;
  std::string onceState;
  float minRadius = 1.0f;
};
}
