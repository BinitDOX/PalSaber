#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace PalSaber::UI::SoftPanelDraw {
struct Rgba {
  float r, g, b, a;
};
inline Rgba Mix(Rgba x, Rgba y, float t) { return {x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, x.a + (y.a - x.a) * t}; }
inline void Put(std::vector<uint8_t>& px, int i, Rgba c, float cover) {
  auto b = [](float v) { return (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255); };
  px[i] = b(c.r), px[i + 1] = b(c.g), px[i + 2] = b(c.b), px[i + 3] = b(c.a * cover);
}

inline int PanelSize(int R) { return 2 * R + 4; }
inline std::vector<uint8_t> Panel(int R, float E, Rgba fill, Rgba edge) {
  int n = PanelSize(R);
  std::vector<uint8_t> px((size_t)n * n * 4, 0);
  float half = n * 0.5f;
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) {
      float qx = std::fabs(x + 0.5f - half) - (half - R), qy = std::fabs(y + 0.5f - half) - (half - R);
      float out = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - R;
      float cover = std::clamp(0.5f - out, 0.0f, 1.0f), toEdge = std::clamp(out + E + 0.5f, 0.0f, 1.0f);
      Put(px, (y * n + x) * 4, Mix(fill, edge, toEdge), cover);
    }
  return px;
}

inline std::vector<uint8_t> Tail(int w, int h, float E, Rgba fill, Rgba edge) {
  std::vector<uint8_t> px((size_t)w * h * 4, 0);
  float hw = w * 0.5f, len = std::hypot(hw, (float)h);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      float dx = std::fabs(x + 0.5f - hw), dy = y + 0.5f;
      float out = (dx * h - dy * hw) / len;
      float cover = std::clamp(0.5f - out, 0.0f, 1.0f), toEdge = std::clamp(out + E + 0.5f, 0.0f, 1.0f);
      Put(px, (y * w + x) * 4, Mix(fill, edge, toEdge), cover);
    }
  return px;
}
}
