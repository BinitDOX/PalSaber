#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::SeatSpace {
using M::V3;

struct Seat {
  V3 pos{0, 0, 0};
  float yaw = 0;
  float side = 0, back = 0, front = 0;
  bool sofa = false;
  bool round = false;
};
inline Seat Chair(V3 pos, float yaw) { return {pos, yaw, 0.23f, 0.23f, 0.23f, false}; }
inline Seat Sofa(V3 pos, float yaw) { return {pos, yaw, 0.915f, 0.57f, 0.25f, true}; }
inline Seat Tree(V3 pos) { return {pos, 0, 0.51f, 0.51f, 0.51f, false, true}; }

constexpr float kTouch = 0.10f;
constexpr float kPass = 0.15f;
constexpr float kStand = 0.25f;
constexpr float kRound = 0.30f;

inline void Local(Seat const& s, V3 p, float& x, float& z) {
  float c = std::cos(s.yaw * M::DEG), n = std::sin(s.yaw * M::DEG), dx = p.x - s.pos.x, dz = p.z - s.pos.z;
  x = dx * c - dz * n, z = dx * n + dz * c;
}
inline V3 World(Seat const& s, float x, float z, float y) {
  float c = std::cos(s.yaw * M::DEG), n = std::sin(s.yaw * M::DEG);
  return M::v3(s.pos.x + x * c + z * n, y, s.pos.z - x * n + z * c);
}
inline float Clear(Seat const& s, V3 p) {
  float x, z;
  Local(s, p, x, z);
  if (s.round) return std::hypot(x, z) - s.side;
  float ox = std::abs(x) - s.side, oz = std::max(z - s.front, -s.back - z);
  return ox > 0 && oz > 0 ? std::hypot(ox, oz) : std::max(ox, oz);
}
inline float Clear(std::vector<Seat> const& seats, V3 p) {
  float d = 99;
  for (auto& s : seats) d = std::min(d, Clear(s, p));
  return d;
}
inline float ToLine(V3 a, V3 b, V3 p) {
  V3 d = M::flat(M::sub(b, a));
  float l2 = M::dot(d, d), t = l2 > 1e-8f ? M::clamp01(M::dot(M::flat(M::sub(p, a)), d) / l2) : 0;
  return M::len(M::flat(M::sub(M::add(a, M::mul(d, t)), p)));
}
inline float ClearLine(Seat const& s, V3 a, V3 b) {
  if (float away = ToLine(a, b, s.pos) - std::hypot(s.side, std::max(s.back, s.front)); away > 0.5f) return away;
  int n = std::max(1, (int)std::ceil(M::len(M::flat(M::sub(b, a))) / 0.05f));
  float d = 99;
  for (int i = 0; i <= n; i++) d = std::min(d, Clear(s, M::lerp(a, b, (float)i / n)));
  return d;
}

inline bool GoodDrag(std::vector<Seat> const& others, V3 from, V3 to, float least) {
  V3 way = M::flat(M::sub(to, from)), behind = M::mul(M::norm(way), 0.55f);
  if (M::len(way) < least) return false;
  for (auto& s : others)
    if (ClearLine(s, from, to) <= 0.35f || ClearLine(s, M::sub(from, behind), M::sub(to, behind)) <= kPass) return false;
  return true;
}

struct Around {
  V3 you{0, 0, 0};
  float keep = 0.5f;
  float lane = 0;
};

inline V3 Free(std::vector<Seat> const& seats, V3 p, Around const& r, float need = kStand, V3 ahead = {0, 0, 0}) {
  if (Clear(seats, p) >= need) return p;
  float you = std::min(0.45f, M::len(M::flat(M::sub(p, r.you)))), mid = std::min(r.keep, M::len(M::flat(p)));
  V3 best = p;
  float cost = 1e9f;
  auto tryAt = [&](V3 q, float extra) {
    V3 d = M::flat(M::sub(q, p));
    float c = M::len(d) + extra + 0.15f * (M::len(ahead) - M::dot(M::norm(d), ahead));
    if (c >= cost || Clear(seats, q) < need) return;
    if (M::len(M::flat(M::sub(q, r.you))) < you - 0.01f || M::len(M::flat(q)) < mid - 0.01f || std::abs(q.x) < std::min(r.lane, std::abs(p.x)) - 0.01f) c += 5;
    if (c < cost) cost = c, best = q;
  };
  for (auto& s : seats) {
    if (Clear(s, p) >= need) continue;
    float x, z;
    Local(s, p, x, z);
    tryAt(World(s, x, s.front + kRound, p.y), 0);
    tryAt(World(s, x, -s.back - kRound, p.y), s.sofa ? 1.5f : 0.15f);
    tryAt(World(s, s.side + kRound, z, p.y), 0);
    tryAt(World(s, -s.side - kRound, z, p.y), 0);
  }
  if (cost > 4)
    for (float d = 0.2f; d < 2.6f; d += 0.2f)
      for (int k = 0; k < 16; k++) tryAt(M::add(p, M::v3(d * std::sin(k * M::PI / 8), 0, d * std::cos(k * M::PI / 8))), 0.2f);
  return best;
}

inline float Need(Seat const& s, V3 a, V3 b) { return std::max(0.0f, std::min({kPass, Clear(s, a) - 0.01f, Clear(s, b) - 0.01f})); }
inline bool Blocked(std::vector<Seat> const& seats, std::vector<V3> const& way) {
  if (way.size() < 2) return false;
  for (auto& s : seats) {
    float need = Need(s, way.front(), way.back());
    for (size_t i = 0; i + 1 < way.size(); i++)
      if (ClearLine(s, way[i], way[i + 1]) < need) return true;
  }
  return false;
}

inline std::vector<V3> Route(std::vector<Seat> const& seats, V3 a, V3 b, Around const& r) {
  using namespace M;
  std::vector<V3> n{a, b};
  bool outA = Clear(seats, a) < 0.02f, outB = Clear(seats, b) < 0.02f;
  V3 a1 = outA ? Free(seats, a, r) : a, b1 = outB ? Free(seats, b, r) : b;
  n[0] = a1, n[1] = b1;
  for (auto& s : seats)
    for (float x : {-s.side - kRound, s.side + kRound})
      for (float z : {-s.back - kRound, s.front + kRound}) n.push_back(World(s, x, z, a.y));
  for (int k = 0; k < 12; k++) {
    float ang = k * PI / 6, d = std::max(r.keep, 0.5f) * 1.05f + 0.08f;
    n.push_back(v3(d * std::sin(ang), a.y, d * std::cos(ang)));
    n.push_back(v3(r.you.x + 0.75f * std::sin(ang), a.y, r.you.z + 0.75f * std::cos(ang)));
  }
  float you = std::min({0.45f, len(flat(sub(a1, r.you))) - 0.02f, len(flat(sub(b1, r.you))) - 0.02f});
  float mid = std::min({r.keep, 0.85f * len(flat(a1)), 0.85f * len(flat(b1))});
  float lane = std::min({r.lane, std::abs(a1.x) - 0.02f, std::abs(b1.x) - 0.02f});
  std::vector<float> need;
  for (auto& s : seats) need.push_back(Need(s, a1, b1));
  auto ok = [&](V3 p, V3 q) {
    if ((p.x < 0) != (q.x < 0)) {
      float t = p.x / (p.x - q.x);
      if (p.z + (q.z - p.z) * t > 0) return false;
    }
    if (ToLine(p, q, v3(0, 0, 0)) < mid || ToLine(p, q, r.you) < you) return false;
    if (lane > 0 && ((p.x < 0) != (q.x < 0) || std::min(std::abs(p.x), std::abs(q.x)) < lane)) return false;
    for (size_t i = 0; i < seats.size(); i++)
      if (ClearLine(seats[i], p, q) < need[i]) return false;
    return true;
  };
  std::vector<float> dist(n.size(), 1e9f);
  std::vector<int> from(n.size(), -1);
  std::vector<bool> done(n.size(), false);
  dist[0] = 0;
  for (size_t step = 0; step < n.size(); step++) {
    int u = -1;
    for (size_t i = 0; i < n.size(); i++)
      if (!done[i] && dist[i] < 1e8f && (u < 0 || dist[i] < dist[u])) u = (int)i;
    if (u < 0 || u == 1) break;
    done[u] = true;
    for (size_t i = 0; i < n.size(); i++) {
      float d = dist[u] + len(flat(sub(n[i], n[u])));
      if (!done[i] && d < dist[i] && ok(n[u], n[i])) dist[i] = d, from[i] = u;
    }
  }
  if (dist[1] > 1e8f) return {};
  std::vector<V3> way;
  if (outB) way.push_back(b);
  for (int i = 1; i >= 0; i = from[i]) way.push_back(n[i]);
  if (outA) way.push_back(a);
  std::reverse(way.begin(), way.end());
  std::vector<V3> smooth{way.front()};
  for (size_t i = 1; i + 1 < way.size(); i++) {
    V3 in = sub(way[i - 1], way[i]), out = sub(way[i + 1], way[i]);
    float d = std::min({0.22f, 0.45f * len(in), 0.45f * len(out)});
    V3 p = add(way[i], mul(norm(in), d)), q = add(way[i], mul(norm(out), d));
    for (int k = 0; k <= 5; k++) {
      float t = k / 5.0f;
      smooth.push_back(lerp(lerp(p, way[i], t), lerp(way[i], q, t), t));
    }
  }
  smooth.push_back(way.back());
  return smooth;
}
inline float Length(std::vector<V3> const& way) {
  float l = 0;
  for (size_t i = 0; i + 1 < way.size(); i++) l += M::len(M::sub(way[i + 1], way[i]));
  return l;
}
inline V3 Along(std::vector<V3> const& way, float d) {
  for (size_t i = 0; i + 1 < way.size(); i++) {
    float l = M::len(M::sub(way[i + 1], way[i]));
    if (d < l) return M::lerp(way[i], way[i + 1], d / std::max(1e-5f, l));
    d -= l;
  }
  return way.back();
}
inline V3 Slide(std::vector<Seat> const& seats, V3 was, V3 p, float dt) {
  for (int pass = 0; pass < 2; pass++)
    for (auto& s : seats) {
      if (Clear(s, p) >= kPass) continue;
      float x, z;
      Local(s, p, x, z);
      float f = s.front + kPass - z, b = z + s.back + kPass, rt = s.side + kPass - x, l = x + s.side + kPass;
      float m = std::min({f, b, rt, l});
      if (m == f) z += f;
      else if (m == b) z -= b;
      else if (m == rt) x += rt;
      else x -= l;
      p = World(s, x, z, p.y);
    }
  V3 d = M::sub(p, was);
  float most = 1.8f * dt;
  return M::len(d) > most ? M::add(was, M::mul(M::norm(d), most)) : p;
}
}
