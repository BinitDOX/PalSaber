#pragma once
#include "Utils/Math.hpp"

namespace PalSaber {
class TiltGame {
 public:
  struct Input {
    M::Q head;
    M::V3 position;
    M::V3 herHead;
    bool allowed = false;
    float invite = 0;
  };
  enum class Event {
    None,
    Invite,
    Follow,
    Giggle,
    Over
  };
  Event Update(Input const& in, float dt);
  bool Active() const { return state != State::Idle; }
  float Roll() const { return roll; }
  int Rounds() const { return rounds; }
  void Stop();
  void Start() { forced = true; }

 private:
  enum class State { Idle, Invited, Playing, Laughing };
  int Tilted(Input const& in, float dt);
  void End(float quietFor);

  bool seen = false;
  float yours = 0, turning = 0, held = 0, peak = 0;
  float sinceUpright = 99;
  int side = 0;
  M::V3 look{0, 0, 1}, uprightPos{0, 0, 0};
  float clock = 0, logAt = -99;
  State state = State::Idle;
  float roll = 0, wait = 0, quiet = 10, movedAt = -99, youAt = 0, lostFor = 0;
  int rounds = 0, goal = 3, answer = 0;
  bool forced = false;
};
}
