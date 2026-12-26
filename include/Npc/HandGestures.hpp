#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber {
class HandGestures {
 public:
  struct Input {
    M::V3 head, forward;
    M::V3 herHead;
    bool busy[2] = {false, false};
    bool game = false;
  };
  enum class Kind { None, Shoo, Clap };
  Kind Update(Input const& in, float dt);
  bool Shooing(int hand) const { return shoos[hand].away || shoos[hand].goingOn || clock - shoos[hand].hangAt < 0.3f; }
  bool Clapping() const { return clap.count > 0; }
  void Quiet(float seconds) { quiet = seconds; }

  static bool PumpLike(float share, float vertical) { return vertical > 0.75f || (share < 0.2f && vertical > 0.5f); }
  static void Closing(M::V3 vl, M::V3 vr, M::V3 u, float& share, float& vertical) {
    float al = M::dot(vl, u), ar = -M::dot(vr, u), total = al + ar;
    share = total > 1e-3f ? std::clamp(std::min(al, ar) / total, 0.0f, 0.5f) : 0;
    M::V3 w = M::sub(vr, vl);
    float n = M::len(w);
    vertical = n > 1e-3f ? std::abs(w.y) / n : 0;
  }

 private:
  struct Hand {
    bool seen = false;
    M::V3 pos{0, 0, 0}, dir{0, 0, 1};
    float ahead = 0, lateral = 0, up = 0, elevation = 0;
    float aheadV = 0, lateralV = 0, elevationV = 0;
    float toHer = 0;
    float pitch = 0;
    float tip = 0, tipV = 0;
    float triggerAt = -99;
    M::V3 vel{0, 0, 0};
  };
  struct Stroke {
    float size = 0, speed = 0;
    float top = 0, to = 0;
  };
  struct Shoo {
    int dir = 0;
    float begin = 0, far = 0, farAt = 0, speed = 0, topPitch = 0, farPitch = 0;
    M::V3 beginPos{0, 0, 0}, farPos{0, 0, 0};
    int outs = 0, ins = 0, first = 0, last = 0;
    Stroke firstOut;
    float outSpeed = 0, inSpeed = 0;
    float highestIn = -180;
    float firstAt = -99, lastAt = -99;
    bool away = false;
    bool goingOn = false;
    float doneAt = -99, moveAt = -99;
    bool tail = false;
    bool unsure = false;
    float badFor = 0, stillFor = 0, logAt = -99;
    float low = 0, hung = 0, hungAt = -99, hangAt = -99;
  };
  struct Clap {
    float last = 1, open = 0, closest = 1, fastAt = -99, contactAt = -99, firstAt = -99, logAt = -99;
    bool contact = false, quick = false;
    int count = 0;
    float peak = 0, share = 0.5f, vertical = 0;
  };
  bool UpdateShoo(int h, Input const& in, float dt);
  bool UpdateClap(Input const& in, float dt);

  Hand hands[2];
  Shoo shoos[2];
  Clap clap;
  int generation[2] = {0, 0};
  float clock = 0, quiet = 0;
};
}
