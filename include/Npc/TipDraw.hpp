#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Npc/TipAnims.hpp"

namespace PalSaber::TipDraw {
struct Rgb {
  float r = 1, g = 1, b = 1;
};
inline Rgb Hex(char const* s, Rgb or_) {
  auto h = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
  if (!s || s[0] != '#') return or_;
  int v[6];
  for (int i = 0; i < 6; i++)
    if (!s[i + 1] || (v[i] = h(s[i + 1])) < 0) return or_;
  return {(v[0] * 16 + v[1]) / 255.0f, (v[2] * 16 + v[3]) / 255.0f, (v[4] * 16 + v[5]) / 255.0f};
}
struct Colours {
  Rgb you{0.92f, 0.94f, 0.98f}, them{0.35f, 0.95f, 0.90f}, face{0.08f, 0.09f, 0.14f}, back{0.08f, 0.09f, 0.15f};
  Rgb saber[2] = {{1.0f, 0.30f, 0.35f}, {0.30f, 0.55f, 1.0f}};
  Rgb stub{0.75f, 0.78f, 0.85f}, mark{0.95f, 0.95f, 0.95f}, yes{0.45f, 0.95f, 0.55f}, no{1.0f, 0.45f, 0.45f};
  Rgb ball{1.0f, 0.62f, 0.25f}, phone{0.25f, 0.27f, 0.33f}, phoneEdge{0.80f, 0.82f, 0.88f}, popper{1.0f, 0.82f, 0.30f}, arrow{0.98f, 0.85f, 0.35f};
};

struct Look {
  M::V3 dir{-1, 0, 0.45f};
  float fromY = 0;
  bool them = true;
};
inline constexpr Look kSide{}, kFace{{0, 0, -1}, 1.05f, false};
struct View {
  M::V3 sx{0.45f, 0, 1}, depth{-1, 0, 0.45f};
  float scale = 50, ox = 0, oy = 0;
  void At(M::V3 v, float& x, float& y) const { x = ox + M::dot(v, sx) * scale, y = oy - v.y * scale; }
};
namespace Detail {
inline void Points(TipAnims::Pose const& p, std::vector<M::V3>& out) {
  for (int who = 0; who < (p.hasThem ? 2 : 1); who++) {
    auto f = StickMan::Make(who ? p.them : p.you);
    for (auto& l : f.limbs) out.push_back(l.from), out.push_back(l.to);
    for (auto& d : f.dots) out.push_back(M::add(d.at, M::v3(0, d.radius, 0)));
  }
  for (int i : {0, 1}) {
    if (p.saber[i]) out.push_back(p.saberTo[i]);
    if (p.stub[i]) out.push_back(p.stubTo[i]);
  }
  if (p.ball) out.push_back(M::add(p.ballAt, M::v3(0, 0.06f, 0)));
  if (p.arrow != TipAnims::Pose::NoArrow) out.push_back(M::add(p.you.head, M::v3(0, 0.36f, 0)));
  if (p.burst > 0) out.push_back(M::add(p.burstAt, M::mul(p.burstDir, 0.45f)));
}
}
inline View Fit(TipAnims::Anim anim, int frames, int w, int h, Look look = kSide) {
  View v;
  v.depth = M::norm(look.dir), v.sx = M::v3(v.depth.z, 0, -v.depth.x);
  std::vector<M::V3> pts;
  for (int i = 0; i < frames; i++) {
    auto p = anim((float)i / frames);
    p.hasThem = p.hasThem && look.them;
    Detail::Points(p, pts);
  }
  float x0 = 1e9f, x1 = -1e9f, top = 0;
  for (auto& q : pts)
    if (q.y >= look.fromY) x0 = std::min(x0, M::dot(q, v.sx)), x1 = std::max(x1, M::dot(q, v.sx)), top = std::max(top, q.y);
  float mx = 0.08f * w, my = 0.08f * h, tall = std::max(0.3f, top - look.fromY);
  if (look.fromY > 0) x0 -= 0.25f * tall, x1 += 0.25f * tall;
  v.scale = std::min((w - 2 * mx) / std::max(0.3f, x1 - x0), (h - 2 * my) / tall);
  v.ox = 0.5f * w - 0.5f * (x0 + x1) * v.scale, v.oy = look.fromY > 0 ? h + look.fromY * v.scale - 0.0f : h - my;
  return v;
}

class Canvas {
 public:
  Canvas(uint8_t* rgba, int w, int h, int stride) : px(rgba), w(w), h(h), stride(stride) {}
  void Fill(Rgb c) {
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) Put(x, y, c, 1);
  }
  void Line(float x0, float y0, float x1, float y1, float r, Rgb c, float a = 1) {
    int bx0 = std::max(0, (int)std::floor(std::min(x0, x1) - r - 1)), bx1 = std::min(w - 1, (int)std::ceil(std::max(x0, x1) + r + 1));
    int by0 = std::max(0, (int)std::floor(std::min(y0, y1) - r - 1)), by1 = std::min(h - 1, (int)std::ceil(std::max(y0, y1) + r + 1));
    float dx = x1 - x0, dy = y1 - y0, ll = dx * dx + dy * dy;
    for (int y = by0; y <= by1; y++)
      for (int x = bx0; x <= bx1; x++) {
        float px_ = x + 0.5f - x0, py_ = y + 0.5f - y0;
        float t = ll > 1e-6f ? std::clamp((px_ * dx + py_ * dy) / ll, 0.0f, 1.0f) : 0;
        float ex = px_ - t * dx, ey = py_ - t * dy, d = std::sqrt(ex * ex + ey * ey);
        float cov = std::clamp(r + 0.5f - d, 0.0f, 1.0f);
        if (cov > 0) Put(x, y, c, cov * a);
      }
  }
  void Dot(float x, float y, float r, Rgb c, float a = 1) { Line(x, y, x, y, r, c, a); }

 private:
  void Put(int x, int y, Rgb c, float a) {
    uint8_t* q = px + y * stride + x * 4;
    auto mixc = [&](uint8_t& d, float s) { d = (uint8_t)std::lround(d + (std::clamp(s, 0.0f, 1.0f) * 255 - d) * a); };
    mixc(q[0], c.r), mixc(q[1], c.g), mixc(q[2], c.b);
    q[3] = 255;
  }
  uint8_t* px;
  int w, h, stride;
};

inline void Draw(TipAnims::Pose p, View const& v, Colours const& c, uint8_t* rgba, int w, int h, int stride, bool them = true) {
  Canvas cv(rgba, w, h, stride);
  p.hasThem = p.hasThem && them;
  cv.Fill(c.back);
  float k = std::max(1.0f, v.scale / 90);
  struct Item {
    float depth;
    int kind;
    float x0, y0, x1, y1, r;
    Rgb col;
  };
  std::vector<Item> items;
  for (int who = 0; who < (p.hasThem ? 2 : 1); who++) {
    auto f = StickMan::Make(who ? p.them : p.you);
    Rgb col = who ? c.them : c.you;
    for (auto& l : f.limbs) {
      Item it{M::dot(M::add(l.from, l.to), v.depth) * 0.5f, 0, 0, 0, 0, 0, std::max(1.2f, l.radius * v.scale), col};
      v.At(l.from, it.x0, it.y0), v.At(l.to, it.x1, it.y1);
      items.push_back(it);
    }
    for (auto& d : f.dots) {
      Item it{M::dot(d.at, v.depth) - (d.dark ? 0.5f : 0), 1, 0, 0, 0, 0, std::max(d.dark ? 0.8f : 1.5f, d.radius * v.scale), d.dark ? c.face : col};
      v.At(d.at, it.x0, it.y0);
      items.push_back(it);
    }
  }
  for (int i : {0, 1}) {
    if (p.saber[i]) {
      Item it{M::dot(M::add(p.saberFrom[i], p.saberTo[i]), v.depth) * 0.5f - 0.05f, 2, 0, 0, 0, 0, 1.6f * k, c.saber[i]};
      v.At(p.saberFrom[i], it.x0, it.y0), v.At(p.saberTo[i], it.x1, it.y1);
      items.push_back(it);
    }
    if (p.stub[i]) {
      Item it{M::dot(p.stubTo[i], v.depth) - 0.05f, 3, 0, 0, 0, 0, 1.8f * k, c.stub};
      M::V3 from = p.you.handAt[i];
      v.At(from, it.x0, it.y0), v.At(p.stubTo[i], it.x1, it.y1);
      items.push_back(it);
    }
  }
  if (p.ball) {
    Item it{M::dot(p.ballAt, v.depth) - 0.05f, 4, 0, 0, 0, 0, std::max(2.0f, 0.05f * v.scale), c.ball};
    v.At(p.ballAt, it.x0, it.y0);
    items.push_back(it);
  }
  if (p.phone) {
    Item it{M::dot(M::add(p.phoneFrom, p.phoneTo), v.depth) * 0.5f - 0.06f, 5, 0, 0, 0, 0, std::max(1.6f, 0.035f * v.scale), c.phone};
    v.At(p.phoneFrom, it.x0, it.y0), v.At(p.phoneTo, it.x1, it.y1);
    items.push_back(it);
  }
  if (p.popper) {
    Item it{M::dot(M::add(p.popperFrom, p.popperTo), v.depth) * 0.5f - 0.06f, 6, 0, 0, 0, 0, std::max(1.4f, 0.02f * v.scale), c.popper};
    v.At(p.popperFrom, it.x0, it.y0), v.At(p.popperTo, it.x1, it.y1);
    items.push_back(it);
  }
  std::stable_sort(items.begin(), items.end(), [](Item const& a, Item const& b) { return a.depth > b.depth; });
  for (auto& it : items) {
    if (it.kind == 1) cv.Dot(it.x0, it.y0, it.r, it.col);
    else if (it.kind == 2) cv.Line(it.x0, it.y0, it.x1, it.y1, it.r * 3.2f, it.col, 0.30f), cv.Line(it.x0, it.y0, it.x1, it.y1, it.r, {1, 1, 1}, 0.9f),
        cv.Line(it.x0, it.y0, it.x1, it.y1, it.r * 0.6f, it.col, 0.5f);
    else if (it.kind == 4) cv.Dot(it.x0, it.y0, it.r, it.col);
    else if (it.kind == 5) cv.Line(it.x0, it.y0, it.x1, it.y1, it.r + 1, c.phoneEdge), cv.Line(it.x0, it.y0, it.x1, it.y1, it.r, it.col);
    else if (it.kind == 6) cv.Line(it.x0, it.y0, it.x1, it.y1, it.r * 0.6f, it.col), cv.Dot(it.x1, it.y1, it.r * 1.4f, it.col);
    else cv.Line(it.x0, it.y0, it.x1, it.y1, it.r, it.col);
  }
  if (p.phone && p.flash > 0) {
    float x, y;
    v.At(M::lerp(p.phoneFrom, p.phoneTo, 0.5f), x, y);
    for (int k = 3; k >= 1; k--) cv.Dot(x, y, 0.05f * v.scale * k, {1, 1, 1}, 0.25f * p.flash);
  }
  if (p.burst > 0) {
    Rgb bits[] = {{1, 0.4f, 0.5f}, {0.4f, 0.8f, 1}, {1, 0.9f, 0.3f}, {0.5f, 1, 0.5f}, {0.9f, 0.5f, 1}};
    M::V3 side = M::norm(M::v3(p.burstDir.z, 0, -p.burstDir.x)), up = M::v3(0, 1, 0);
    for (int k = 0; k < 18; k++) {
      float a = k * 2.399f, rr = 0.3f + 0.7f * ((k * 37) % 17) / 17.0f, u = p.burst;
      M::V3 q = M::add(p.burstAt, M::add(M::mul(p.burstDir, 0.45f * u * (0.6f + 0.4f * rr)),
                                         M::add(M::mul(side, 0.18f * u * rr * std::cos(a)), M::mul(up, 0.18f * u * rr * std::sin(a) - 0.15f * u * u))));
      float x, y;
      v.At(q, x, y);
      cv.Dot(x, y, std::max(1.0f, 0.012f * v.scale), bits[k % 5], 1 - 0.6f * u);
    }
  }
  if (p.arrow != TipAnims::Pose::NoArrow) {
    float hx, hy;
    v.At(p.you.head, hx, hy);
    float R = 0.20f * v.scale, w = std::max(1.5f, 0.012f * v.scale);
    auto arc = [&](float cx, float cy, float r, float a0, float a1, bool vertical) {
      int n = 14;
      float px0 = 0, py0 = 0;
      for (int k = 0; k <= n; k++) {
        float a = a0 + (a1 - a0) * k / n;
        float px_ = vertical ? cx + r * 0.35f * std::cos(a) : cx + r * std::cos(a), py_ = vertical ? cy + r * std::sin(a) : cy - r * 0.35f * std::sin(a);
        if (k) cv.Line(px0, py0, px_, py_, w, c.arrow);
        px0 = px_, py0 = py_;
      }
    };
    auto head = [&](float x, float y, float dx, float dy) {
      float l = std::sqrt(dx * dx + dy * dy);
      if (l < 1e-3f) return;
      dx /= l, dy /= l;
      float s2 = 2.6f * w;
      cv.Line(x, y, x - s2 * (dx - 0.6f * dy), y - s2 * (dy + 0.6f * dx), w, c.arrow);
      cv.Line(x, y, x - s2 * (dx + 0.6f * dy), y - s2 * (dy - 0.6f * dx), w, c.arrow);
    };
    if (p.arrow == TipAnims::Pose::UpDown) {
      float cx = hx + 1.1f * R, cy = hy;
      arc(cx, cy, R, -1.1f, 1.1f, true);
      head(cx + R * 0.35f * std::cos(1.1f), cy + R * std::sin(1.1f), -0.3f, 1), head(cx + R * 0.35f * std::cos(-1.1f), cy + R * std::sin(-1.1f), -0.3f, -1);
    } else {
      float cx = hx, cy = hy - 1.05f * R;
      arc(cx, cy, R, 0.5f, 2.64f, false);
      head(cx + R * std::cos(0.5f), cy - R * 0.35f * std::sin(0.5f), 1, 0.3f), head(cx + R * std::cos(2.64f), cy - R * 0.35f * std::sin(2.64f), -1, 0.3f);
    }
  }
  float s = 0.11f * h, cx = w - 0.10f * w - s * 0.5f, cy = 0.10f * h + s * 0.5f, r = std::max(1.5f, 0.12f * s);
  if (p.mark == TipAnims::Pose::Pause) cv.Line(cx - 0.25f * s, cy - 0.4f * s, cx - 0.25f * s, cy + 0.4f * s, r, c.mark), cv.Line(cx + 0.25f * s, cy - 0.4f * s, cx + 0.25f * s, cy + 0.4f * s, r, c.mark);
  if (p.mark == TipAnims::Pose::Yes) cv.Line(cx - 0.45f * s, cy, cx - 0.1f * s, cy + 0.35f * s, r, c.yes), cv.Line(cx - 0.1f * s, cy + 0.35f * s, cx + 0.5f * s, cy - 0.4f * s, r, c.yes);
  if (p.mark == TipAnims::Pose::No) cv.Line(cx - 0.4f * s, cy - 0.4f * s, cx + 0.4f * s, cy + 0.4f * s, r, c.no), cv.Line(cx + 0.4f * s, cy - 0.4f * s, cx - 0.4f * s, cy + 0.4f * s, r, c.no);
}

struct Atlas {
  int w = 0, h = 0, cols = 0, rows = 0, fw = 0, fh = 0, frames = 0;
  std::vector<uint8_t> rgba;
};
inline Atlas Bake(TipAnims::Anim anim, Colours const& c, Look look = kSide, int frames = 20, int cols = 4, int fw = 128, int fh = 104) {
  Atlas a;
  a.frames = frames, a.cols = cols, a.rows = (frames + cols - 1) / cols, a.fw = fw, a.fh = fh, a.w = cols * fw, a.h = a.rows * fh;
  a.rgba.assign((size_t)a.w * a.h * 4, 0);
  View v = Fit(anim, frames, fw, fh, look);
  for (int i = 0; i < frames; i++) {
    int col = i % cols, row = i / cols;
    Draw(anim((float)i / frames), v, c, a.rgba.data() + ((size_t)row * fh * a.w + col * fw) * 4, fw, fh, a.w * 4, look.them);
  }
  return a;
}
}
