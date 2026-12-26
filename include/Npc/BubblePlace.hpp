#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace PalSaber::BubblePlace {
struct P3 {
  float x = 0, y = 0, z = 0;
};
inline P3 Add(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline P3 Sub(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline P3 Mul(P3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float Dot(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float Len(P3 a) { return std::sqrt(Dot(a, a)); }
inline P3 Flat(P3 a) { return {a.x, 0, a.z}; }
inline P3 Norm(P3 a) {
  float l = Len(a);
  return l > 1e-5f ? Mul(a, 1 / l) : P3{0, 0, 1};
}

inline int Words(std::string const& s) {
  int n = 0;
  bool in = false;
  for (unsigned char c : s) {
    bool w = std::isalnum(c) || c >= 0x80 || c == '\'';
    if (w && !in) n++;
    in = w;
  }
  return n;
}
inline float Seconds(std::string const& s) { return std::clamp(1.6f + 0.45f * (float)Words(s), 2.5f, 6.0f); }

constexpr float kUnit = 0.01f;
inline float Scale(float distance) { return std::clamp(distance * (1.25f / 1.5f), 1.0f, 3.4f); }
constexpr float kMaxWidth = 1.4f;

struct Box {
  float yawMin = 0, yawMax = 0, distance = 3;
};
struct In {
  P3 herHead;
  float floorY = 0;
  bool low = false;
  P3 eyes, look;
  bool inMap = false;
  float heightUnits = 12, widthUnits = 30;
  const Box* screens = nullptr;
  int nScreens = 0;
  bool wall = false;
  P3 wallMid, wallFacing;
  float wallHalfW = 0.32f, wallHalfH = 0.30f;
};
struct Out {
  bool show = true;
  P3 at;
  float scale = 1;
  float tailX = 0;
  const char* why = "";
};

inline float Yaw(P3 d) { return std::atan2(d.x, d.z) * 57.29578f; }
inline float YawDiff(float a, float b) {
  float d = std::fmod(a - b + 540.0f, 360.0f) - 180.0f;
  return d;
}

inline bool Covers(In const& in, P3 p, float halfW, float halfH) {
  P3 toB = Sub(in.wallMid, in.eyes), toP = Sub(p, in.eyes);
  float dB = std::max(0.3f, Len(Flat(toB))), dP = std::max(0.3f, Len(Flat(toP)));
  float pB = std::atan2(toB.y, dB) * 57.29578f, pP = std::atan2(toP.y, dP) * 57.29578f;
  float wB = std::atan2(in.wallHalfW, dB) * 57.29578f, hB = std::atan2(in.wallHalfH, dB) * 57.29578f;
  float wP = std::atan2(halfW, dP) * 57.29578f, hP = std::atan2(halfH, dP) * 57.29578f;
  return dP < dB + 0.1f && std::fabs(YawDiff(Yaw(toP), Yaw(toB))) < wB + wP + 2 && std::fabs(pP - pB) < hB + hP + 2;
}
inline P3 BesideHer(In const& in, float halfW, float halfH) {
  P3 toYou = Norm(Flat(Sub(in.eyes, in.herHead))), right{toYou.z, 0, -toYou.x};
  float side = Dot(Sub(in.herHead, in.wallMid), right) >= 0 ? 1.0f : -1.0f;
  P3 p = Add(Add(in.herHead, Mul(right, side * (0.28f + halfW))), Mul(toYou, 0.12f));
  for (float push = 0; push < 1.0f && Covers(in, p, halfW, halfH); push += 0.1f) p = Add(p, Mul(right, side * 0.1f));
  p.y = std::max({in.herHead.y + halfH - 0.02f, in.floorY + halfH + 0.1f, in.low ? in.floorY + 1.12f + halfH : -1e9f});
  P3 f = Norm(Flat(in.wallFacing));
  float out = Dot(Sub(p, in.wallMid), f);
  if (out < 0.25f) p = Add(p, Mul(f, 0.25f - out));
  return p;
}

inline Out Place(In const& in) {
  Out o;
  float dist = Len(Flat(Sub(in.herHead, in.eyes)));
  o.scale = Scale(dist);
  o.scale = std::min(o.scale, std::max(1.0f, kMaxWidth / std::max(0.05f, in.widthUnits * kUnit)));
  float halfH = in.heightUnits * 0.5f * kUnit * o.scale, halfW = in.widthUnits * 0.5f * kUnit * o.scale;
  P3 toYou = Norm(Flat(Sub(in.eyes, in.herHead)));
  P3 at = Add(in.herHead, P3{0, 0.21f + halfH, 0});
  at = Add(at, Mul(toYou, 0.12f));
  if (in.low) at.y = std::max(at.y, in.floorY + 1.12f + halfH);
  if (in.wall) {
    P3 f = Norm(Flat(in.wallFacing));
    P3 rel = Sub(at, in.wallMid);
    float side = Len(Flat(Sub(rel, Mul(f, Dot(rel, f)))));
    if (side < 1.1f + halfW && Dot(rel, f) < 0.25f) at = Add(at, Mul(f, 0.25f - Dot(rel, f))), o.why = "kept in front of the photo wall";
    if (Covers(in, at, halfW, halfH)) {
      P3 r{f.z, 0, -f.x};
      float herSide = Dot(Sub(in.herHead, in.wallMid), r) >= 0 ? 1.0f : -1.0f;
      float out = std::max(0.25f, Dot(Sub(at, in.wallMid), f));
      P3 beside = Add(Add(in.wallMid, Mul(r, herSide * (in.wallHalfW + halfW + 0.12f))), Mul(f, out));
      beside.y = at.y;
      if (Len(Flat(Sub(beside, in.herHead))) <= 0.9f + halfW && !Covers(in, beside, halfW, halfH)) at = beside, o.why = "beside the photo wall, clear of the pictures";
      else at = BesideHer(in, halfW, halfH), o.why = "lowered beside companion, clear of the pictures";
    }
  }
  auto behindOne = [&](P3 p, int& which, float& yawOut, float& dOut, float& marginOut) {
    P3 fromEyes = Sub(p, in.eyes);
    float yaw = Yaw(fromEyes), d = Len(Flat(fromEyes)), margin = std::atan2(halfW + 0.05f, std::max(0.5f, d)) * 57.29578f;
    for (int i = 0; i < in.nScreens; i++) {
      Box const& b = in.screens[i];
      if (YawDiff(yaw, b.yawMin) > -margin && YawDiff(yaw, b.yawMax) < margin && d > b.distance - 0.35f) {
        which = i, yawOut = yaw, dOut = d, marginOut = margin;
        return true;
      }
    }
    return false;
  };
  int which;
  float yaw0, d0, margin0;
  if (behindOne(at, which, yaw0, d0, margin0)) {
    P3 fwd = Norm(Flat(Sub(at, in.eyes))), right{fwd.z, 0, -fwd.x};
    bool moved = false;
    float tries[2];
    Box const& b = in.screens[which];
    tries[0] = d0 * std::tan(YawDiff(b.yawMin - margin0, yaw0) / 57.29578f);
    tries[1] = d0 * std::tan(YawDiff(b.yawMax + margin0, yaw0) / 57.29578f);
    if (std::fabs(tries[1]) < std::fabs(tries[0])) std::swap(tries[0], tries[1]);
    for (float shift : tries) {
      P3 p = Add(at, Mul(right, shift));
      int w2;
      float y2, d2, m2;
      if (std::fabs(shift) <= 0.9f && !behindOne(p, w2, y2, d2, m2)) {
        at = p, moved = true, o.why = "moved aside from a menu screen";
        break;
      }
    }
    if (!moved) {
      float nearest = 1e9f;
      for (int i = 0; i < in.nScreens; i++) nearest = std::min(nearest, in.screens[i].distance);
      float limit = std::min(d0, nearest - 0.35f);
      if (limit > 0.6f) at = Add(P3{in.eyes.x, at.y, in.eyes.z}, Mul(fwd, limit)), o.why = "pulled in front of a menu screen";
    }
  }
  if (in.wall && Covers(in, at, halfW, halfH)) {
    P3 p = BesideHer(in, halfW, halfH);
    int w3;
    float y3, d3, m3;
    if (!behindOne(p, w3, y3, d3, m3)) at = p, o.why = "lowered beside companion, clear of the pictures";
  }
  if (in.inMap) {
    P3 look = Norm(Flat(in.look));
    P3 rel = Flat(Sub(at, in.eyes));
    float ahead = Dot(rel, look);
    float aside = Len(Sub(rel, Mul(look, ahead)));
    float off = std::fabs(YawDiff(Yaw(rel), Yaw(look)));
    if (ahead > 0 && (off < 32 || aside < 1.3f + halfW)) {
      o.show = false;
      o.why = "would cover the notes";
    }
  }
  {
    P3 fwd = Norm(Flat(Sub(at, in.eyes))), right{fwd.z, 0, -fwd.x};
    float x = Dot(Sub(in.herHead, at), right) / (kUnit * o.scale);
    o.tailX = std::clamp(x, -std::max(0.0f, in.widthUnits * 0.5f - 3.8f), std::max(0.0f, in.widthUnits * 0.5f - 3.8f));
  }
  o.at = at;
  return o;
}
}
