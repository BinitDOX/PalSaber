#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace PalSaber::SP {
class WallDodge {
 public:
  struct Wall {
    float time = 0, duration = 0;
    int lineIndex = 0, width = 1, lineLayer = 0, height = 1;
  };
  struct Body {
    float x = 0, z = 0;
    float hips = 0.9f;
    float top = 1.6f;
    float halfWidth = 0.22f;
    float depth = 0.15f;
  };
  struct Note {
    float x = 0, y = 1, w = 0;
  };
  struct Want {
    float side = 0;
    float crouch = 0;
    bool hit = false;
    float hitWall = 0;
    float first = 0;
    int walls = 0;
  };
  static constexpr float kStep = 0.42f;
  static constexpr float kSide = 0.72f;
  static constexpr float kCrouch = 0.50f;
  static constexpr float kSkin = 0.04f;
  static inline float kNotes = 2;
  static inline float kDuckNotes = 10;
  static inline float kReach = 0.60f;
  static inline float kStretch = 300;
  static inline float kYou = 0.30f;

  static float X0(Wall const& w) { return (w.lineIndex - 2) * 0.6f; }
  static float X1(Wall const& w) { return X0(w) + std::max(0, w.width) * 0.6f; }
  static float Y0(Wall const& w) { return 0.1f + std::clamp(w.lineLayer, 0, 2) * 0.55f; }
  static float Y1(Wall const& w) { return Y0(w) + std::clamp(w.height * 0.55f, 0.2f, 2.8f); }
  static float In(Wall const& w, Body const& b, float njs) { return w.time - (b.z + b.depth) / njs; }
  static float Out(Wall const& w, Body const& b, float njs) { return w.time + w.duration - (b.z - b.depth) / njs; }

  static float Overlap(Wall const& w, Body const& b, float side, float crouch, float skin = kSkin) {
    float hipsSide = std::clamp(side, -kStep, kStep);
    auto box = [&](float x0, float x1, float y0, float y1) {
      float dx = std::min(x1, X1(w) + skin) - std::max(x0, X0(w) - skin);
      float dy = std::min(y1, Y1(w) + skin) - std::max(y0, Y0(w) - skin);
      return dx > 0 && dy > 0 ? dx * dy : 0.0f;
    };
    float legs = 0.12f, x = b.x;
    return box(x + hipsSide - legs, x + hipsSide + legs, 0, b.hips - 0.5f * crouch) +
           box(x + side - b.halfWidth, x + side + b.halfWidth, b.hips - crouch, b.top - crouch);
  }

  Want Plan(std::vector<Wall> const& walls, Body const& b, float now, float njs, float pref = 0, float notes = 0, float youX = 1e6f,
            Note const* coming = nullptr, int comingN = 0) {
    Want out;
    njs = std::max(4.0f, njs);
    near.clear();
    for (auto const& w : walls) {
      float in = In(w, b, njs), lead = Lead(w);
      if (in - now > lead || Out(w, b, njs) < now) continue;
      if (X0(w) > b.x + kSide + b.halfWidth + 0.15f || X1(w) < b.x - kSide - b.halfWidth - 0.15f) continue;
      near.push_back({w, in - now <= 0 ? 1.0f : 0.6f, kSkin + 0.05f * Vary(w, 3)});
      if (near.size() == 1 || w.time < out.first) out.first = w.time;
    }
    out.walls = (int)near.size();
    if (near.empty()) {
      last = {};
      return out;
    }
    float best = 1e9f, bestOverlap = 0, bs = 0, bc = 0, hitWall = 0;
    for (int ci = 0; ci <= 5; ci++)
      for (int si = -16; si <= 16; si++) {
        float c = kCrouch * ci / 5.0f, s = kSide * si / 16.0f, overlap = 0, now0 = 0, which = 0;
        for (auto const& n : near) {
          float o = Overlap(n.w, b, s, c, n.skin);
          overlap += o * n.urgent;
          if (n.urgent >= 1 && Overlap(n.w, b, s, c, 0) > 0) now0 += o, which = n.w.time;
        }
        float you = std::abs(b.x + s - youX), close = std::max(0.0f, kYou - you), stretch = 0;
        for (int k = 0; k < comingN; k++) {
          float d = std::abs(coming[k].x - (b.x + s)) - kReach, d0 = std::abs(coming[k].x - (b.x + pref)) - kReach;
          stretch += coming[k].w * std::max(0.0f, d - std::max(0.0f, d0));
          float up = coming[k].y - (0.82f * b.top - c) - kReach, up0 = coming[k].y - 0.82f * b.top - kReach;
          stretch += coming[k].w * std::max(0.0f, up - std::max(0.0f, up0));
        }
        float cost = 60 * overlap + std::abs(s) + (1.6f + kDuckNotes * notes) * c + (0.6f + kNotes * notes) * std::abs(s - pref) + 8 * close +
                     kStretch * stretch +
                     0.5f * (std::abs(s - last.side) + std::abs(c - last.crouch));
        if (cost < best) best = cost, bs = s, bc = c, bestOverlap = now0, hitWall = which;
      }
    out.side = bs, out.crouch = bc, out.hit = bestOverlap > 1e-4f, out.hitWall = hitWall;
    last = out;
    return out;
  }
  void Reset() { last = {}; }

 private:
  static float Vary(Wall const& w, unsigned salt) {
    unsigned h = ((unsigned)(w.time * 1000) * 2654435761u) ^ ((unsigned)w.lineIndex * 40503u + salt * 97u);
    h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
    return (h % 1000) / 1000.0f;
  }
  static float Lead(Wall const& w) { return 0.35f + 0.2f * Vary(w, 1); }
  struct Near {
    Wall w;
    float urgent, skin;
  };
  std::vector<Near> near;
  Want last;
};
}
