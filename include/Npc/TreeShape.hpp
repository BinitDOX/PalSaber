#pragma once
#include <array>
#include <cmath>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::TreeShape {
using namespace M;

struct Mesh {
  std::vector<V3> v, n;
  std::vector<int> t;
  void Tri(int a, int b, int c, V3 out) {
    bool ok = dot(cross(sub(v[b], v[a]), sub(v[c], v[a])), out) > 0;
    t.push_back(a), t.push_back(ok ? b : c), t.push_back(ok ? c : b);
  }
  static V3 cross(V3 a, V3 b) { return M::v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
  int Add(V3 p, V3 nn = {0, 0, 0}) { return v.push_back(p), n.push_back(nn), (int)v.size() - 1; }
  void Smooth(size_t first, size_t tri) {
    for (size_t i = first; i < v.size(); i++) n[i] = M::v3(0, 0, 0);
    for (size_t i = tri; i + 2 < t.size(); i += 3) {
      V3 c = cross(sub(v[t[i + 1]], v[t[i]]), sub(v[t[i + 2]], v[t[i]]));
      for (int k = 0; k < 3; k++) n[t[i + k]] = add(n[t[i + k]], c);
    }
    for (size_t i = first; i < v.size(); i++) n[i] = norm(n[i]);
  }
};

constexpr float kSize = 1.22f;
constexpr float kHeight = 1.80f * kSize, kStarY = 1.70f * kSize, kStarR = 0.10f * kSize;
struct Tier {
  float top, bottom, in, out;
};
constexpr int kTiers = 5, kPoints = 11;
constexpr Tier Sized(float top, float bottom, float in, float out) { return {top * kSize, bottom * kSize, in * kSize, out * kSize}; }
constexpr std::array<Tier, kTiers> kTier{Sized(0.80f, 0.36f, 0.16f, 0.50f), Sized(1.06f, 0.63f, 0.12f, 0.42f), Sized(1.29f, 0.89f, 0.08f, 0.335f),
                                         Sized(1.49f, 1.13f, 0.045f, 0.25f), Sized(1.66f, 1.35f, 0.012f, 0.165f)};
inline float Turn(int tier) { return tier * 0.29f + 0.1f; }
inline V3 On(int tier, float u, float a) {
  auto& s = kTier[tier];
  float tip = std::cos(kPoints * (a - Turn(tier)));
  float r = s.in + (s.out - s.in) * (0.86f * u + 0.14f * u * u) * (1 + 0.085f * u * u * tip);
  float y = s.top + (s.bottom - s.top) * std::pow(u, 0.85f) - 0.022f * kSize * u * u * tip;
  return v3(std::sin(a) * r, y, std::cos(a) * r);
}
inline float TipAngle(int tier, int point) { return Turn(tier) + point * 2 * PI / kPoints; }

inline Mesh Branches() {
  Mesh m;
  constexpr int kRound = kPoints * 2, kDown = 5;
  for (int i = 0; i < kTiers; i++) {
    size_t first = m.v.size(), tri = m.t.size();
    for (int d = 0; d <= kDown; d++)
      for (int k = 0; k < kRound; k++) m.Add(On(i, (float)d / kDown, Turn(i) + k * PI / kPoints));
    for (int d = 0; d < kDown; d++)
      for (int k = 0; k < kRound; k++) {
        int a = (int)first + d * kRound + k, b = (int)first + d * kRound + (k + 1) % kRound;
        V3 out = add(flat(m.v[a]), v3(0, 0.05f, 0));
        m.Tri(a, b, a + kRound, out), m.Tri(b, b + kRound, a + kRound, out);
      }
    m.Smooth(first, tri);
    if (i + 1 < kTiers)
      for (size_t k = first; k < m.v.size(); k++) {
        float below = kTier[i + 1].bottom - m.v[k].y;
        m.n[k] = norm(lerp(v3(m.n[k].x * 0.3f, -1, m.n[k].z * 0.3f), m.n[k], smoothstep((below - 0.01f) / (0.13f * kSize))));
      }
    int mid = m.Add(v3(0, kTier[i].bottom + 0.10f * kSize, 0), v3(0, -1, 0)), ring = (int)m.v.size();
    for (int k = 0; k < kRound; k++) m.Add(m.v[first + kDown * kRound + k], v3(0, -1, 0));
    for (int k = 0; k < kRound; k++) m.Tri(mid, ring + k, ring + (k + 1) % kRound, v3(0, -1, 0));
  }
  return m;
}

inline void Lathe(Mesh& m, std::vector<std::pair<float, float>> const& p, int round, float size = 1) {
  for (size_t i = 0; i + 1 < p.size(); i++) {
    float r0 = p[i].first * size, y0 = p[i].second * size, r1 = p[i + 1].first * size, y1 = p[i + 1].second * size;
    int first = (int)m.v.size();
    for (int k = 0; k < round; k++) {
      float a = k * 2 * PI / round;
      V3 nn = norm(v3(std::sin(a) * (y1 - y0), r0 - r1, std::cos(a) * (y1 - y0)));
      m.Add(v3(std::sin(a) * r0, y0, std::cos(a) * r0), nn), m.Add(v3(std::sin(a) * r1, y1, std::cos(a) * r1), nn);
    }
    for (int k = 0; k < round; k++) {
      int a = first + 2 * k, b = first + 2 * ((k + 1) % round);
      V3 out = add(m.n[a], m.n[b]);
      if (r0 > 1e-4f) m.Tri(a, b, a + 1, out);
      if (r1 > 1e-4f) m.Tri(b, b + 1, a + 1, out);
    }
  }
}
inline Mesh Pot() {
  Mesh m;
  Lathe(m, {{0, 0.002f}, {0.115f, 0.002f}, {0.150f, 0.185f}, {0.168f, 0.185f}, {0.168f, 0.225f}, {0.140f, 0.225f}, {0.135f, 0.205f}, {0, 0.205f}}, 18, kSize);
  return m;
}
inline Mesh Trunk() {
  Mesh m;
  Lathe(m, {{0.048f, 0.20f}, {0.036f, 0.60f}}, 10, kSize);
  return m;
}
inline Mesh Star() {
  Mesh m;
  for (float s : {1.0f, -1.0f})
    for (int k = 0; k < 10; k++) {
      auto rim = [](int i) {
        float a = i * PI / 5, r = i % 2 ? kStarR * 0.46f : kStarR;
        return v3(std::sin(a) * r, std::cos(a) * r, 0);
      };
      V3 mid = v3(0, 0, s * 0.032f * kSize), a = rim(k), b = rim(k + 1), c = Mesh::cross(sub(a, mid), sub(b, mid));
      V3 nn = norm(c.z * s < 0 ? mul(c, -1) : c);
      int i = m.Add(mid, nn);
      m.Add(a, nn), m.Add(b, nn);
      m.Tri(i, i + 1, i + 2, nn);
    }
  return m;
}
inline void Ball(Mesh& m, V3 c, float r, int rows, int cols) {
  int first = (int)m.v.size();
  for (int y = 0; y <= rows; y++)
    for (int x = 0; x < cols; x++) {
      float up = PI * y / rows, a = 2 * PI * x / cols;
      V3 n = v3(std::sin(up) * std::sin(a), std::cos(up), std::sin(up) * std::cos(a));
      m.Add(add(c, mul(n, r)), n);
    }
  for (int y = 0; y < rows; y++)
    for (int x = 0; x < cols; x++) {
      int a = first + y * cols + x, b = first + y * cols + (x + 1) % cols;
      V3 out = add(m.n[a], m.n[b + cols]);
      if (y > 0) m.Tri(a, b, a + cols, out);
      if (y < rows - 1) m.Tri(b, b + cols, a + cols, out);
    }
}

constexpr float kBaubleR = 0.040f, kBaubleDrop = 0.066f;
inline Mesh Bauble() {
  Mesh m;
  Ball(m, v3(0, -kBaubleDrop, 0), kBaubleR, 7, 10);
  Lathe(m, {{0.012f, -0.030f}, {0.012f, -0.016f}, {0, -0.016f}}, 6);
  Lathe(m, {{0.0022f, -0.017f}, {0.0022f, 0.004f}}, 3);
  return m;
}
struct Hang {
  V3 at;
  int colour;
  int tier;
};
inline std::vector<Hang> Baubles() {
  std::vector<Hang> h;
  constexpr int per[kTiers] = {5, 5, 4, 3, 2};
  for (int i = 0, n = 0; i < kTiers; i++)
    for (int k = 0; k < per[i]; k++, n++) {
      constexpr int chest[] = {0, -2, 3, 6};
      V3 p = On(i, 0.97f, TipAngle(i, i == 2 ? chest[k] : (k * kPoints + i * 2) / per[i] + (i == 0)));
      h.push_back({add(p, v3(0, -0.004f, 0)), (n + i) % 2, i});
    }
  return h;
}

constexpr int kLightGroups = 4;
constexpr float kLightR = 0.019f * kSize, kGlowR = 0.062f * kSize, kStarGlowR = 0.19f * kSize;
struct Bulb {
  V3 at, out;
};
inline std::vector<Bulb> LightsAt() {
  std::vector<Bulb> p;
  constexpr int per[kTiers] = {14, 12, 10, 7, 5};
  for (int i = 0; i < kTiers; i++)
    for (int k = 0; k < per[i]; k++) {
      float a = Turn(i) + 0.17f + k * 2 * PI / per[i], u = 0.70f + 0.13f * std::sin(a * 3 + i);
      V3 q = On(i, u, a), out = norm(v3(q.x, 0.45f * len(flat(q)), q.z));
      p.push_back({add(q, mul(out, 0.010f)), out});
    }
  return p;
}

enum Cell { kGreen, kPot, kTrunk, kBulb, kCells = kBulb + kLightGroups };
struct Painted {
  Mesh mesh;
  std::vector<int> cell;
  void Add(Mesh const& m, int c) {
    int from = (int)mesh.v.size();
    mesh.v.insert(mesh.v.end(), m.v.begin(), m.v.end()), mesh.n.insert(mesh.n.end(), m.n.begin(), m.n.end());
    for (int i : m.t) mesh.t.push_back(i + from);
    cell.resize(mesh.v.size(), c);
  }
};
inline Painted Body() {
  Painted p;
  p.Add(Branches(), kGreen), p.Add(Pot(), kPot), p.Add(Trunk(), kTrunk);
  auto at = LightsAt();
  for (size_t i = 0; i < at.size(); i++) {
    Mesh m;
    Ball(m, at[i].at, kLightR, 4, 7);
    for (auto& n : m.n) n = v3(0, 1, 0);
    p.Add(m, kBulb + (int)(i % kLightGroups));
  }
  return p;
}

struct Glow {
  Mesh mesh;
  std::vector<int> group;
  std::vector<float> bright;
  void Spot(V3 at, V3 out, float r, int g) {
    constexpr int kRound = 8;
    V3 a = norm(Mesh::cross(std::abs(out.y) > 0.9f ? v3(1, 0, 0) : v3(0, 1, 0), out)), b = Mesh::cross(out, a);
    int mid = mesh.Add(at, out);
    for (auto [far, level] : {std::pair{0.42f, 0.42f}, std::pair{1.0f, 0.0f}})
      for (int k = 0; k < kRound; k++) {
        float q = k * 2 * PI / kRound;
        mesh.Add(add(at, mul(add(mul(a, std::cos(q)), mul(b, std::sin(q))), far * r)), out);
        bright.resize(mesh.v.size() - 1, 1), bright.push_back(level);
      }
    group.resize(mesh.v.size(), g);
    for (int k = 0; k < kRound; k++) {
      int i = mid + 1 + k, j = mid + 1 + (k + 1) % kRound;
      mesh.Tri(mid, i, j, out), mesh.Tri(i, i + kRound, j, out), mesh.Tri(j, i + kRound, j + kRound, out);
    }
  }
};
inline Glow Glows(int half) {
  Glow g;
  auto at = LightsAt();
  for (size_t i = 0; i < at.size(); i++)
    if (int k = (int)(i % kLightGroups); k / 2 == half) g.Spot(add(at[i].at, mul(at[i].out, 0.006f)), at[i].out, kGlowR, k);
  if (half == 0) g.Spot(v3(0, kStarY, 0), v3(0, 0, 1), kStarGlowR, -1);
  return g;
}

inline V3 PresentAt() { return v3(0.16f * kSize, 0, 0.24f * kSize); }

constexpr float kAngle = 103, kAway = 4.15f, kSofaFrom = 115, kSofaTo = 116;
inline V3 Spot(float sofaX) {
  float side = sofaX < 0 ? -1.0f : 1.0f;
  return v3(side * std::sin(kAngle * DEG) * kAway, 0, std::cos(kAngle * DEG) * kAway);
}
}
