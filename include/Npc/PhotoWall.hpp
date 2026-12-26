#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::PhotoWall {
constexpr int kSlots = 5, kNewest = 3;
constexpr int kProtect = 1, kStartNewest = 2;
void Install();
void Tick(float dt);
bool Where(M::V3& middle, M::V3& facing);
int Pictures();
bool Picture(int i, M::V3& at);
int PictureId(int i);
void Point(int i, float seconds);
void Prepare();
int Waiting();
bool SwapReady(int& i);
bool StartSwap(float seconds);
bool Swapping();

struct Swap {
  int slot = -1, id = 0;
  int over = 0;
  bool fresh = false;
};
inline Swap PlanSwap(std::vector<int> const& board, std::vector<float> const& upFor, std::vector<int> kept, std::vector<int> const& bad,
                     bool rotate, float minUp, uint32_t roll) {
  auto in = [](std::vector<int> const& v, int id) { return std::find(v.begin(), v.end(), id) != v.end(); };
  std::sort(kept.begin(), kept.end());
  kept.erase(std::unique(kept.begin(), kept.end()), kept.end());
  std::vector<int> off;
  for (int i = (int)kept.size() - 1; i >= 0; i--)
    if (kept[i] > 0 && !in(board, kept[i]) && !in(bad, kept[i])) off.push_back(kept[i]);
  Swap s;
  if (off.empty() || board.empty()) return s;
  int oldest = -1;
  for (int i = 0; i < (int)board.size(); i++)
    if (board[i] > 0 && (oldest < 0 || board[i] < board[oldest])) oldest = i;
  if (oldest < 0) return s;
  std::vector<int> ids;
  for (int id : board)
    if (id > 0) ids.push_back(id);
  std::sort(ids.rbegin(), ids.rend());
  ids.resize(std::min<size_t>(ids.size(), kNewest));
  if ((int)ids.size() < kStartNewest || off[0] > ids[kStartNewest - 1]) return s.slot = oldest, s.id = off[0], s.over = board[oldest], s.fresh = true, s;
  if (!rotate) return s;
  std::vector<int> keep(ids.begin(), ids.begin() + std::min<long>((long)ids.size(), kProtect));
  int best = -1;
  for (int i = 0; i < (int)board.size(); i++) {
    float up = i < (int)upFor.size() ? upFor[i] : 0;
    if (board[i] <= 0 || in(keep, board[i]) || up < minUp) continue;
    if (best < 0 || up > upFor[best]) best = i;
  }
  if (best < 0) return s;
  s.slot = best, s.id = off[roll % off.size()], s.over = board[best];
  return s;
}
struct SwapPose {
  float off = 0, turn = 0;
  bool newOn = false;
};
inline SwapPose SwapAt(float u) {
  u = std::clamp(u, 0.0f, 1.0f);
  auto ss = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
  SwapPose p;
  p.off = u < 0.3f ? ss(u / 0.3f) : u < 0.72f ? 1.0f : 1 - ss((u - 0.72f) / 0.28f);
  float e = ss((u - 0.3f) / 0.42f);
  p.newOn = e >= 0.5f;
  p.turn = p.newOn ? -180 * (1 - e) : 180 * e;
  return p;
}

inline std::vector<int> Choose(std::vector<int> kept, std::vector<uint32_t> const& rolls) {
  std::sort(kept.begin(), kept.end());
  kept.erase(std::unique(kept.begin(), kept.end()), kept.end());
  std::vector<int> out;
  for (int i = (int)kept.size() - 1; i >= 0 && (int)out.size() < kStartNewest; i--) out.push_back(kept[i]);
  std::vector<int> older(kept.begin(), kept.end() - std::min<size_t>(kept.size(), kStartNewest));
  for (size_t r = 0; (int)out.size() < kSlots && !older.empty(); r++) {
    size_t at = rolls.empty() ? older.size() - 1 : rolls[r % rolls.size()] % older.size();
    out.push_back(older[at]);
    older.erase(older.begin() + (long)at);
  }
  return out;
}
inline std::vector<uint8_t> Halve(std::vector<uint8_t> const& rgb, int w, int h) {
  int W = w / 2, H = h / 2;
  std::vector<uint8_t> out((size_t)W * H * 3);
  if (rgb.size() < (size_t)w * h * 3) return {};
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      for (int c = 0; c < 3; c++) {
        auto at = [&](int xx, int yy) { return (int)rgb[((size_t)yy * w + xx) * 3 + c]; };
        int s = at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1);
        out[((size_t)y * W + x) * 3 + c] = (uint8_t)((s + 2) / 4);
      }
  return out;
}
inline M::V3 Spot(float sofaX, float chairX, float round = 100) {
  float side = sofaX > 0.05f ? -1.0f : sofaX < -0.05f ? 1.0f : chairX < 0 ? -1.0f : 1.0f;
  float a = side * round * M::DEG;
  return M::v3(std::sin(a) * 2.75f, 0, std::cos(a) * 2.75f);
}
}
