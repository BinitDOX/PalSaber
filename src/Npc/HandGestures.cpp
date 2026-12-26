#include "Npc/HandGestures.hpp"

#include <algorithm>
#include <cmath>

#include "Npc/PlayerHands.hpp"
#include "UnityEngine/Transform.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;

namespace {
constexpr float kHang = -22;
constexpr float kFinger = 0.18f;
constexpr float kTurn = 0.02f;
constexpr float kStroke = 0.05f;
constexpr float kQuick = 0.35f;
constexpr float kFaster = 1.25f;
constexpr float kCooldown = 2.0f;
}

HandGestures::Kind HandGestures::Update(Input const& in, float dt) {
  Kind out = Kind::None;
  V3 fwd = norm(flat(in.forward));
  if (dt <= 0 || len(fwd) < 0.5f) {
    for (auto& h : hands) h.seen = false;
    return out;
  }
  clock += dt;
  quiet -= dt;
  V3 right = v3(fwd.z, 0, -fwd.x);
  for (int h : {0, 1}) {
    Hand& k = hands[h];
    auto c = PlayerHands::Get(h);
    if (int g = PlayerHands::Generation(h); !c || g != generation[h]) {
      generation[h] = g;
      k = {};
      shoos[h] = {};
      clap = {};
      if (!c) continue;
    }
    auto t = c->get_transform();
    Hand n = k;
    n.pos = t->get_position();
    n.dir = rot(t->get_rotation(), v3(0, 0, 1));
    V3 rel = sub(n.pos, in.head), toHer = norm(flat(sub(in.herHead, n.pos)));
    V3 line = norm(flat(sub(in.herHead, in.head)));
    n.ahead = dot(rel, fwd), n.lateral = dot(rel, right), n.up = rel.y;
    n.elevation = std::asin(clamp(n.dir.y, -1.0f, 1.0f)) * RAD;
    float flatLen = len(flat(n.dir));
    n.toHer = flatLen > 0.05f ? dot(flat(n.dir), toHer) / flatLen : 0;
    n.pitch = std::atan2(n.dir.y, dot(n.dir, line)) * RAD;
    n.tip = dot(rel, line) + kFinger * dot(n.dir, line);
    float s = std::max(dt, 1e-3f);
    if (k.seen) {
      n.aheadV = (n.ahead - k.ahead) / s;
      n.lateralV = (n.lateral - k.lateral) / s;
      n.elevationV = (n.elevation - k.elevation) / s;
      n.tipV = k.tipV + ((n.tip - k.tip) / s - k.tipV) * damp(40, dt);
      n.vel = add(k.vel, mul(sub(mul(sub(n.pos, k.pos), 1 / s), k.vel), damp(30, dt)));
    } else {
      n.aheadV = n.lateralV = n.elevationV = n.tipV = 0;
      n.vel = v3(0, 0, 0);
      shoos[h] = {};
      shoos[h].low = n.elevation;
      clap = {};
    }
    n.seen = true;
    if (c->get_triggerValue() > 0.3f) n.triggerAt = clock;
    k = n;
  }

  bool clapped = UpdateClap(in, dt);
  for (int h : {0, 1})
    if (hands[h].seen && !Clapping() && UpdateShoo(h, in, dt)) out = Kind::Shoo;
  if (clapped) out = Kind::Clap;
  if (out == Kind::None) return out;
  char const* name = out == Kind::Clap ? "Clap" : "Shoo";
  if (quiet > 0) {
    quiet = std::max(quiet, 1.0f);
    return Kind::None;
  }
  quiet = kCooldown;
  return out;
}

bool HandGestures::UpdateShoo(int h, Input const& in, float dt) {
  Hand const& k = hands[h];
  Shoo& s = shoos[h];
  auto restart = [&] { s.outs = s.ins = s.first = s.last = 0, s.outSpeed = s.inSpeed = 0, s.highestIn = -180, s.away = false; };
  auto note = [&](char const* why) {
    if (clock - s.logAt < 1) return;
    s.logAt = clock;
  };

  float e = k.elevation;
  s.low = e < s.low ? e : s.low + (e - s.low) * damp(2, dt);
  bool high = k.ahead >= 0.15f && k.ahead <= 0.95f && std::abs(k.lateral) <= 0.6f && k.up >= -0.65f && k.up <= 0.15f;
  s.hung = high && e <= kHang ? s.hung + dt : 0;
  if (s.hung >= 0.12f) s.hungAt = clock;
  if (clock - s.hungAt < 0.3f && e - s.low >= 10 && e <= 35) s.hangAt = clock;

  char const* why = nullptr;
  if (in.busy[h]) why = "blocked: hand busy";
  else if (k.up > 0.15f || k.up < -0.9f || k.ahead > 0.95f || std::abs(k.lateral) > 0.5f ||
           k.ahead < (k.up < -0.65f ? 0.18f : 0.1f))
    why = "hand outside the range";
  else if (len(sub(k.pos, in.herHead)) < 0.3f) why = "hand at companion head";
  else if (clock - k.triggerAt < 0.5f && k.toHer < 0.7f) why = "menu trigger click";
  s.badFor = why ? s.badFor + dt : 0;
  if (s.badFor > 0.15f) {
    if (s.outs > 0) note(why);
    restart();
    s.dir = 0, s.unsure = s.goingOn = false;
    return false;
  }

  auto begin = [&](int dir, float tip, float pitch, V3 pos) {
    s.dir = dir, s.begin = tip, s.topPitch = pitch, s.beginPos = pos;
    s.far = k.tip, s.farPitch = k.pitch, s.farPos = k.pos, s.farAt = clock, s.speed = std::abs(k.tipV);
    s.tail = false;
  };
  if (s.dir == 0) {
    begin(k.tipV >= 0 ? 1 : -1, k.tip, k.pitch, k.pos);
    return false;
  }
  if (V3 arm = sub(k.pos, s.beginPos); std::abs(arm.y) > 0.16f || len(arm) > 0.35f) {
    restart();
    s.unsure = false;
    begin(s.dir, k.tip, k.pitch, k.pos);
    s.tail = true;
    return false;
  }
  if ((k.tip - s.far) * s.dir > 0) s.far = k.tip, s.farPitch = k.pitch, s.farPos = k.pos, s.farAt = clock;
  s.topPitch = std::max(s.topPitch, k.pitch);
  if (k.tipV * s.dir > 0) s.speed = std::max(s.speed, std::abs(k.tipV));
  if (s.outs + s.ins > 0 && clock - s.lastAt > 1.2f) {
    if (s.outs == 1 && s.first > 0) note("only 1 stroke");
    restart();
    s.unsure = false;
  }
  if (std::abs(k.tipV) > 0.2f) s.moveAt = clock;
  if (clock - s.moveAt > 0.5f || clock - s.doneAt > 5) s.goingOn = false;
  s.stillFor = std::abs(k.tipV) < 0.05f && std::abs(k.elevationV) < 20 ? s.stillFor + dt : 0;
  if (s.outs == 1 && s.ins == 0 && s.stillFor > 0.2f) restart();
  if (s.stillFor > 0.2f) s.unsure = false;

  bool turned = (s.far - k.tip) * s.dir >= kTurn, stopped = clock - s.farAt > 0.12f;
  float size = std::abs(s.far - s.begin);
  if (!turned && !(stopped && size >= kStroke)) return false;
  Stroke done;
  done.size = size, done.speed = s.speed, done.top = s.topPitch, done.to = s.farPitch;
  int dir = s.dir;
  bool tail = s.tail;
  V3 moved = sub(s.farPos, s.beginPos);
  float farTip = s.far, farPitch = s.farPitch;
  V3 farPos = s.farPos;
  begin(-dir, farTip, farPitch, farPos);
  if (!turned) s.far = farTip;
  if (done.size < kStroke || (tail && dir < 0)) return false;
  V3 right = v3(norm(flat(in.forward)).z, 0, -norm(flat(in.forward)).x);
  if (std::abs(dot(moved, right)) > std::max(0.06f, done.size)) {
    if (s.outs > 0) note("sideways swing");
    restart();
    s.unsure = true;
    return false;
  }
  if (dir > 0 && s.last > 0 && done.speed >= kQuick) restart();
  if (s.outs + s.ins == 0) s.firstAt = clock;
  s.lastAt = clock;
  if (dir < 0) {
    if (s.first > 0 && s.outs == 1 && s.ins == 0 && s.firstOut.top < 35 && done.to > -20) s.outs = 0, s.outSpeed = 0, s.first = 0;
    if (s.first == 0) s.first = -1;
    s.ins++, s.last = -1;
    s.inSpeed = std::max(s.inSpeed, done.speed);
    s.highestIn = std::max(s.highestIn, done.to < -150 ? done.to + 360 : done.to);
  } else if (done.speed >= kQuick) {
    if (s.first == 0) s.first = 1, s.firstOut = done;
    s.outSpeed = s.outs == 0 ? done.speed : std::min(s.outSpeed, done.speed);
    s.outs++, s.last = 1;
  } else {
    if (s.outs > 0) note("a stroke was too slow");
    return false;
  }

  bool below = s.ins > 0 && s.highestIn <= -20;
  bool outFaster = s.outSpeed > s.inSpeed * kFaster, inFaster = s.inSpeed > s.outSpeed * kFaster;
  bool begunOut = s.first > 0 && s.firstOut.top >= 35 && !s.unsure;
  bool lowAway = below && (outFaster || (!inFaster && s.first > 0 && !s.unsure));
  s.away = s.outs > 0 && (lowAway || (!below && begunOut && !inFaster) || (s.ins > 0 && outFaster));
  if (dir < 0 || s.outs < 2) return false;
  if (!s.away) {
    note(!below            ? "back and forth, closer to a beckon"
         : inFaster        ? "low, inward strokes faster: a beckon"
         : s.unsure        ? "low and even, start direction unclear"
                           : "low and even, started inwards: a beckon");
    return false;
  }
  restart();
  s.goingOn = true, s.doneAt = s.moveAt = clock;
  return true;
}

bool HandGestures::UpdateClap(Input const& in, float dt) {
  Hand const &l = hands[0], &r = hands[1];
  Clap& c = clap;
  if (!l.seen || !r.seen) return false;
  float d = len(sub(l.pos, r.pos)), closing = (c.last - d) / std::max(dt, 1e-3f);
  c.last = d;
  if (closing > 0.6f) c.fastAt = clock;
  auto note = [&](char const* why) {
    if (clock - c.logAt < 1) return;
    c.logAt = clock;
  };
  auto placed = [](Hand const& k) {
    return k.ahead > 0.05f && k.ahead < 0.85f && k.up > -0.75f && k.up < 0.2f && std::abs(k.lateral) < 0.5f;
  };
  char const* why = in.game                                                    ? "blocked: rock-paper-scissors"
                    : in.busy[0] || in.busy[1]                                ? "blocked: a hand is busy"
                    : !placed(l) || !placed(r)                                ? "hands outside the range"
                    : clock - std::max(l.triggerAt, r.triggerAt) < 0.5f ? "menu trigger click"
                                                                        : nullptr;
  if (why) {
    if (d < 0.3f && clock - c.fastAt < 0.15f) note(why);
    c.count = 0, c.contact = false, c.open = d, c.peak = 0;
    return false;
  }
  if (c.count > 0 && clock - c.firstAt > 1.3f) {
    if (c.count == 1) {
    }
    c.count = 0;
  }
  if (!c.contact) {
    c.open = std::max(c.open, d);
    if (closing < -0.2f) c.peak = 0;
    if (closing > 0.6f && closing > c.peak && d > 1e-3f) {
      c.peak = closing;
      Closing(l.vel, r.vel, mul(sub(r.pos, l.pos), 1 / d), c.share, c.vertical);
    }
    if (d < 0.27f && c.open - d >= 0.07f && c.peak > 0 && PumpLike(c.share, c.vertical)) {
      note(c.share < 0.2f ? "one hand moved down onto the other: a pump" : "hands met vertically");
      c.count = 0, c.open = d, c.peak = 0;
      return false;
    }
    if (d < 0.27f && c.open - d >= 0.07f) c.contact = true, c.quick = false, c.closest = d, c.contactAt = clock, c.peak = 0;
    else if (d < 0.36f && c.open - d >= 0.1f && clock - c.fastAt < 0.1f && closing < 0) note("hands not closer than 27 cm");
    if (!c.contact) return false;
  }
  c.closest = std::min(c.closest, d);
  if (clock - c.fastAt < 0.12f) c.quick = true;
  if (clock - c.contactAt > 0.4f) {
    if (c.quick) note("hands stayed together");
    c.contact = false, c.open = d, c.count = 0;
    return false;
  }
  if (d - c.closest < 0.03f) return false;
  c.contact = false, c.open = d;
  if (!c.quick) {
    note("too slow");
    c.count = 0;
    return false;
  }
  if (c.count++ == 0) c.firstAt = clock;
  if (c.count < 2) return false;
  c.count = 0;
  return true;
}
}
