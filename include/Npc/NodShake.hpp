#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber {
class NodShake {
 public:
  enum class Answer { None, Yes, No };
  void Reset() { *this = NodShake{}; }
  Answer Update(M::V3 forward, M::V3 towards, float dt) {
    using namespace M;
    if (dt <= 0) return Answer::None;
    time += dt;
    forward = norm(forward), towards = norm(towards);
    float rawYaw = std::atan2(forward.x, forward.z) * RAD, rawPitch = -std::asin(clamp(forward.y, -1.0f, 1.0f)) * RAD;
    if (!seen) seen = true, lastYaw = rawYaw, yaw = 0, pitch = rawPitch, turned = 0;
    float d = rawYaw - lastYaw;
    turned += d > 180 ? d - 360 : d < -180 ? d + 360 : d;
    lastYaw = rawYaw;
    yaw += (turned - yaw) * damp(25, dt), pitch += (rawPitch - pitch) * damp(25, dt);
    path.push_back({time, yaw, pitch});
    while (path.size() > 2 && time - path.front().t > kWindow) path.erase(path.begin());
    if (dot(forward, towards) < std::cos(38 * DEG)) {
      path.clear();
      return Answer::None;
    }
    auto side = Swings(&P::yaw, 8), up = Swings(&P::pitch, 6);
    note.clear();
    if (side.size() >= 3 && Quick(side, 3, 0.06f, 0.5f)) {
      float s = Size(side, 3), other = Spread(&P::pitch, side[side.size() - 3].from);
      if (s >= 12 && other < 0.65f * s && Back(&P::yaw, side[side.size() - 3].from)) return path.clear(), Answer::No;
      note = "side to side, but " + std::string(s < 12 ? "too little" : other >= 0.65f * s ? "up and down as much" : "not back again");
    }
    if (up.size() >= 2 && up[up.size() - 2].by > 0 && Quick(up, 2, 0.07f, 0.6f)) {
      float s = Size(up, 2), other = Spread(&P::yaw, up[up.size() - 2].from);
      if (s >= 8 && other < 0.6f * s && Back(&P::pitch, up[up.size() - 2].from)) return path.clear(), Answer::Yes;
    }
    return Answer::None;
  }
  std::string const& Note() const { return note; }

 private:
  static constexpr float kWindow = 1.9f;
  struct P {
    float t, yaw, pitch;
  };
  struct Swing {
    float by;
    size_t from, to;
  };
  std::vector<Swing> Swings(float P::* what, float least) const {
    std::vector<Swing> out;
    if (path.size() < 3) return out;
    size_t lo = 0, hi = 0, turn = 0;
    int dir = 0;
    for (size_t i = 1; i < path.size(); i++) {
      float v = path[i].*what;
      if (dir >= 0 && v > path[hi].*what) hi = i;
      if (dir <= 0 && v < path[lo].*what) lo = i;
      if (dir == 0) {
        if (v - path[lo].*what >= least) dir = 1, turn = lo, hi = i;
        else if (path[hi].*what - v >= least) dir = -1, turn = hi, lo = i;
        if (dir == 0) {
          if (v > path[hi].*what) hi = i;
          if (v < path[lo].*what) lo = i;
        }
      } else if (dir > 0 && path[hi].*what - v >= least) {
        out.push_back({path[hi].*what - path[turn].*what, turn, hi});
        dir = -1, turn = hi, lo = i;
      } else if (dir < 0 && v - path[lo].*what >= least) {
        out.push_back({path[lo].*what - path[turn].*what, turn, lo});
        dir = 1, turn = lo, hi = i;
      }
    }
    auto trim = [&](Swing w) {
      for (size_t i = w.to; i > w.from; i--)
        if (std::abs(path[i].*what - path[w.from].*what) < 0.12f * std::abs(w.by)) return Swing{w.by, i, w.to};
      return w;
    };
    if (dir) {
      size_t end = dir > 0 ? hi : lo;
      out.push_back({path[end].*what - path[turn].*what, turn, end});
    }
    for (auto& w : out) w = trim(w);
    return out;
  }
  bool Quick(std::vector<Swing> const& s, int n, float least, float most) const {
    for (size_t i = s.size() - n; i < s.size(); i++) {
      float took = path[s[i].to].t - path[s[i].from].t;
      if (took < least || took > most) return false;
    }
    return true;
  }
  static float Size(std::vector<Swing> const& s, int n) {
    float m = 999;
    for (size_t i = s.size() - n; i < s.size(); i++) m = std::min(m, std::abs(s[i].by));
    return m;
  }
  float Spread(float P::* what, size_t from) const {
    float a = 999, b = -999;
    for (size_t i = from; i < path.size(); i++) a = std::min(a, path[i].*what), b = std::max(b, path[i].*what);
    return b - a;
  }
  bool Back(float P::* what, size_t from) const {
    return std::abs(path.back().*what - path[from].*what) < 0.65f * Spread(what, from);
  }

  bool seen = false;
  float time = 0, lastYaw = 0, turned = 0, yaw = 0, pitch = 0;
  std::vector<P> path;
  std::string note;
};
}
