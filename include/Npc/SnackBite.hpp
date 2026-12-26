#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::SnackBite {
enum class React { None, Shoulders, Wiggle, Nod };
enum class Eyes { Snack, You, Free };

struct Bite {
  float look = 0.3f, raise = 0.45f, lower = 0.5f;
  float chewEvery = 0.32f, rest = 0.3f;
  float size = 1, side = 1;
  int chews = 5;
  bool nibble = false, glance = false;
  React react = React::None, was = React::None;
  float Nip() const { return look + raise; }
  float ChewFrom() const { return Nip() + 0.2f; }
  float ChewEnd() const { return ChewFrom() + chews * chewEvery; }
  float ReactAt() const { return ChewFrom() + 1.4f * chewEvery; }
  float GlanceAt() const { return react == React::None ? ChewFrom() + 0.25f : ReactAt() + 0.8f; }
  float Length() const { return std::max({ChewEnd(), react == React::None ? 0.0f : ReactAt() + 1.2f, glance ? GlanceAt() + 1.1f : 0.0f}) + rest; }
};

template <class R>
Bite Next(Bite const* last, R&& rnd) {
  Bite b;
  b.nibble = last && !last->nibble && rnd(0.0f, 1.0f) < 0.3f;
  if (last) b.was = last->was;
  b.side = last ? -last->side : (rnd(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
  if (b.nibble) {
    b.look = rnd(0.08f, 0.16f), b.raise = rnd(0.27f, 0.34f), b.lower = rnd(0.4f, 0.5f), b.size = rnd(0.6f, 0.75f);
    b.chews = (int)rnd(2.0f, 3.99f), b.chewEvery = rnd(0.24f, 0.3f), b.rest = rnd(0.1f, 0.3f);
    return b;
  }
  b.look = last ? rnd(0.2f, 0.45f) : rnd(0.5f, 0.7f);
  b.raise = rnd(0.34f, 0.52f), b.lower = rnd(0.45f, 0.7f), b.size = rnd(0.85f, 1.15f);
  b.chews = (int)rnd(3.0f, 5.99f), b.chewEvery = rnd(0.25f, 0.34f), b.rest = rnd(0.1f, 0.5f);
  if (!last || last->react == React::None || rnd(0.0f, 1.0f) < 0.45f) {
    int r = 1 + (int)rnd(0.0f, 2.99f);
    if (r == (int)b.was) r = 1 + r % 3;
    b.react = b.was = (React)r;
  }
  b.glance = !last || !last->glance || rnd(0.0f, 1.0f) < 0.35f;
  return b;
}

struct Pose {
  float mouthward = 0;
  M::V3 off{0, 0, 0};
  float pitch = 0, roll = 0;
  float bow = 0;
  float side = 0, twist = 0;
  float lift[2] = {0, 0};
  float lips = -1;
  int vowel = 0;
  Eyes eyes = Eyes::Free;
  bool shut = false;
};

inline float Rise(float u) { u = std::clamp(u, 0.0f, 1.0f); return u * u * u * (u * (u * 6 - 15) + 10); }
inline float Bump(float t, float at, float in, float out) {
  return t < at ? Rise((t - at + in) / in) : 1 - Rise((t - at) / out);
}

inline Pose At(Bite const& b, float t) {
  using namespace M;
  Pose p;
  float nip = b.Nip(), z = b.size;
  float down = Rise((t - nip - 0.14f) / b.lower);
  p.mouthward = Rise((t - b.look) / b.raise) * (1 - down);
  float wind = Bump(t, b.look, std::max(0.12f, b.look * 0.8f), b.raise * 0.5f);
  float tug = Bump(t, nip + 0.14f, 0.1f, 0.2f);
  float settle = Bump(t, nip + 0.07f + b.lower, 0.2f, 0.35f);
  p.off = v3(0.012f * tug, -0.022f * wind - 0.016f * tug - 0.012f * settle, 0.02f * wind + 0.03f * tug);
  float meet = t < nip + 0.1f ? Bump(t, nip, b.raise * 0.9f, 1) : 1 - Rise((t - nip - 0.1f) / 0.5f);
  if (t >= nip && t < nip + 0.1f) meet = 1;
  p.pitch = 5 * wind + 17 * z * meet + 5 * z * Bump(t, nip + 0.02f, 0.08f, 0.1f) - 9 * z * tug;
  p.roll = b.side * 6 * meet;
  p.bow = 11 * z * meet - (b.nibble ? 0.0f : 3.0f * Bump(t, nip + 0.5f, 0.3f, 0.45f));
  p.lift[1] = 9 * meet, p.lift[0] = 5 * meet;
  p.side = -b.side * 3 * meet;
  p.eyes = t < nip + 0.2f ? Eyes::Snack : Eyes::Free;
  float open = Rise((t - (b.look + 0.4f * b.raise)) / (0.5f * b.raise));
  if (open > 0 && t < b.ChewFrom()) p.lips = (0.55f + 0.4f * z) * open * (1 - Rise((t - nip - 0.02f) / 0.09f)), p.vowel = 0;
  else if (t >= b.ChewFrom() && t < b.ChewEnd()) {
    float c = (t - b.ChewFrom()) / b.chewEvery;
    int n = (int)c;
    float f = c - n, jaw = f < 0.38f ? Rise(f / 0.38f) : 1 - Rise((f - 0.38f) / 0.62f);
    float amp = (0.92f - 0.35f * n / std::max(1, b.chews)) * (n % 3 == 1 ? 0.75f : 1.0f);
    p.lips = 0.08f + amp * jaw, p.vowel = n % 2 ? 2 : 4;
    float fade = 1 - 0.5f * n / std::max(1, b.chews);
    p.pitch += 5 * fade * jaw;
    p.roll += b.side * (n % 2 ? 3.0f : -3.0f) * fade * jaw;
    p.lift[0] += 3 * jaw, p.lift[1] += 3 * jaw;
    p.off.y += 0.008f * fade * jaw;
  }
  float r = t - b.ReactAt();
  if (b.react != React::None && r > 0 && r < 1.2f) {
    float w = Rise(r / 0.22f) * (1 - Rise((r - 0.75f) / 0.45f));
    switch (b.react) {
      case React::Shoulders:
        p.lift[0] += 24 * w, p.lift[1] += 24 * w, p.roll += b.side * 14 * w, p.pitch -= 6 * w, p.bow -= 4 * w, p.side += b.side * 4 * w;
        p.shut = r > 0.05f && r < 0.8f;
        break;
      case React::Wiggle: {
        float s = std::sin(r * 2 * PI * 2.1f) * w * (1 - 0.35f * r);
        p.side += b.side * 11 * s, p.twist += b.side * 9 * s, p.roll -= b.side * 9 * s, p.off.x += b.side * 0.02f * s;
        p.lift[0] += 10 * w + 9 * s, p.lift[1] += 10 * w - 9 * s;
        p.shut = r > 0.1f && r < 0.75f;
        break;
      }
      default: {
        p.pitch += 14 * w * (0.5f - 0.5f * std::cos(r * 2 * PI * 1.8f)), p.roll += b.side * 9 * w, p.lift[0] += 9 * w, p.lift[1] += 9 * w;
        p.shut = r > 0.1f && r < 0.85f;
      }
    }
  }
  if (b.glance) {
    float from = b.GlanceAt();
    if (t > from && t < from + 1.1f) p.eyes = Eyes::You, p.roll += b.side * 7 * Rise((t - from) / 0.25f) * (1 - Rise((t - from - 0.7f) / 0.4f));
  }
  return p;
}
}
