#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::Rps {
enum Shape { Rock, Paper, Scissors };
inline int CountShape(int fingers) { return 10 + std::clamp(fingers, 1, 3); }
inline char const* Name(int s) { return s == Rock ? "rock" : s == Paper ? "paper" : "scissors"; }
inline int Beats(int a, int b) { return a == b ? 0 : (a - b + 3) % 3 == 1 ? 1 : -1; }

inline int Pick(int habit, int last, int inARow, float roll) {
  float w[3] = {0.3f, 0.3f, 0.3f};
  w[std::clamp(habit, 0, 2)] = 0.4f;
  if (inARow >= 2 && last >= 0 && last < 3) w[last] = 0;
  float r = std::clamp(roll, 0.0f, 0.9999f) * (w[0] + w[1] + w[2]);
  for (int i = 0; i < 3; i++)
    if ((r -= w[i]) < 0) return i;
  return w[2] > 0 ? 2 : 1;
}

constexpr float kEarly = 0.45f, kLate = 0.12f;
struct Buttons {
  float grip = -1, trigger = -1;
};
inline int Yours(Buttons b) {
  if (b.grip >= 0 && (b.trigger < 0 || b.grip <= b.trigger)) return Rock;
  return b.trigger >= 0 ? Scissors : Paper;
}

struct Count {
  float at[3] = {0, 0, 0}, go = 0, beat = 0;
  bool voiced = false;
  int Shown(float t) const { return t < at[0] ? 0 : t < at[1] ? 3 : t < at[2] ? 2 : t < go ? 1 : -1; }
};
constexpr float kBeat = 0.65f, kBeatLeast = 0.4f, kBeatMost = 1.0f;
inline Count Schedule(float const* words, int n, float voiceAt, float lead, float beat = kBeat) {
  Count c;
  if (words && n >= 3) {
    float w3 = words[n - 3], w2 = words[n - 2], w1 = words[n - 1], a = w2 - w3, b = w1 - w2;
    if (a >= kBeatLeast * 0.7f && b >= kBeatLeast * 0.7f && std::max(a, b) < 1.8f * std::min(a, b) && a + b < 2 * kBeatMost * 1.2f) {
      c.at[0] = voiceAt + w3, c.at[1] = voiceAt + w2, c.at[2] = voiceAt + w1;
      c.beat = std::clamp(0.5f * (a + b), kBeatLeast, kBeatMost);
      c.go = c.at[2] + c.beat;
      c.voiced = true;
      return c;
    }
  }
  c.beat = std::clamp(beat, kBeatLeast, kBeatMost);
  for (int i = 0; i < 3; i++) c.at[i] = lead + i * c.beat;
  c.go = lead + 3 * c.beat;
  return c;
}

struct PumpPose {
  float lift = 0, dip = 0, twist = 0;
};
inline PumpPose PumpAt(Count const& c, float t, float const amp[4], float const dipK[4], float bounce = 0.16f) {
  auto ss = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
  float hit[4] = {c.at[0], c.at[1], c.at[2], c.go};
  PumpPose p;
  int k = 0;
  while (k < 4 && t >= hit[k]) k++;
  if (k < 4) {
    float from = k == 0 ? hit[0] - c.beat : hit[k - 1], L = std::max(0.2f, hit[k] - from), u = (t - from) / L, A = amp[k];
    if (u < 0) {
      p.lift = 0.55f * A * ss((t - (from - 0.4f)) / 0.4f);
    } else if (k > 0 && u < 0.16f) {
      p.lift = bounce * amp[k - 1] * std::sin(3.14159265f * u / 0.16f);
    } else if (u < 0.8f) {
      float a0 = k > 0 ? 0.16f : 0.0f, v = (u - a0) / (0.8f - a0);
      p.lift = A * (k > 0 ? ss(v) : 0.55f + 0.45f * ss(v));
      p.twist = ss(v);
    } else {
      float v = (u - 0.8f) / 0.2f;
      p.lift = A * (1 - v * v);
      p.twist = 1 - v;
    }
  }
  for (int i = 0; i < 4; i++) {
    float L = c.beat, x = t - hit[i], d = 0;
    if (x < 0 && x > -0.22f * L) d = 0.6f * ss(1 + x / (0.22f * L));
    else if (x >= 0) d = (x < 0.06f * L ? 0.6f + 0.4f * x / (0.06f * L) : std::exp(-(x - 0.06f * L) / (0.24f * L)));
    p.dip = std::max(p.dip, dipK[i] * d);
  }
  return p;
}

inline PumpPose PumpLoop(float t, float period, float A) {
  Count c;
  int n = (int)std::floor(t / period);
  float base = n * period, amp[4], dipK[4];
  for (int i = 0; i < 4; i++) {
    float j = std::sin(12.9898f * (n + i) + 4.1f) * 0.5f + 0.5f;
    amp[i] = A * (0.85f + 0.3f * j), dipK[i] = 0.45f + 0.25f * j;
  }
  c.beat = period, c.at[0] = base, c.at[1] = base + period, c.at[2] = base + 2 * period, c.go = base + 3 * period;
  return PumpAt(c, t, amp, dipK);
}

void YouPumped(int fist, float interval, bool waits = false);
void CallOver();
bool Asking();
void YouSee(bool inView);
constexpr float kInView = 40, kLookAway = 5;
inline bool InView(M::V3 head, M::V3 forward, M::V3 her) {
  using namespace M;
  V3 to = sub(her, head);
  if (len(to) < 0.05f || len(forward) < 0.1f) return true;
  return dot(norm(forward), norm(to)) > std::cos(kInView / RAD);
}

inline bool BallKeeps(bool owns, bool onlyNear, bool asksYou) { return owns && !(onlyNear && asksYou); }

struct Input {
  M::V3 head{0, 1.7f, 0}, forward{0, 0, 1}, her{0, 1.4f, 2};
  bool has[2] = {false, false};
  M::V3 hand[2];
  bool asked = false;
  bool busy[2] = {false, false};
};

class Pump {
 public:
  constexpr static float kQuickest = 0.22f, kSlowest = 1.4f, kDeepest = 0.05f, kLooking = 45, kLookingAsked = 60;
  bool Update(Input const& in, float dt) {
    using namespace M;
    note = nullptr;
    if (dt <= 0) return false;
    clock += dt;
    V3 fwd = flat(in.forward);
    fwd = len(fwd) > 0.1f ? norm(fwd) : v3(0, 0, 1);
    float offHer = std::acos(std::clamp(dot(norm(in.forward), norm(sub(in.her, in.head))), -1.0f, 1.0f)) * RAD;
    if (!in.has[0] || !in.has[1] || in.busy[0] || in.busy[1]) {
      for (auto& t : tracks) t = Track{};
      return false;
    }
    bool palmed = false;
    for (int f = 0; f < 2; f++) {
      Track& t = tracks[f];
      V3 palm = in.hand[1 - f], fist = in.hand[f];
      float speed = t.init ? len(sub(palm, t.palmWas)) / dt : 0, vy = t.init ? (fist.y - palm.y - t.fistY) / dt : 0;
      t.palmWas = palm, t.fistY = fist.y - palm.y;
      t.palmSpeed += (speed - t.palmSpeed) * std::min(1.0f, dt / 0.12f);
      t.vy += (vy - t.vy) * std::min(1.0f, dt / 0.04f);
      if (!t.init) t.palmSpeed = 1, t.init = true;
      float below = in.head.y - palm.y, ahead = dot(flat(sub(palm, in.head)), fwd);
      V3 rel = sub(fist, palm);
      float side = len(flat(rel)), up = rel.y;
      bool pose = t.palmSpeed < 0.9f && below > 0.05f && below < 1.0f && ahead > -0.1f && ahead < 0.8f && side < 0.3f &&
                  up > -0.08f && up < 0.5f;
      if (!pose) {
        if ((t.off += dt) > 0.25f) {
          if (t.beats > 0) note = "the palm moved or the fist left it";
          t.beats = 0, t.down = false, t.top = up;
        }
        continue;
      }
      t.off = 0;
      t.top = std::max(t.top, up);
      if (!t.down && t.vy < -0.3f && t.top - up > 0.03f) t.down = true, t.downAt = clock;
      if (t.down && clock - t.downAt > kSlowest) t.down = false, t.top = up;
      if (!t.down || up > 0.2f || t.vy < -0.15f) continue;
      t.down = false;
      float depth = t.top - up, gap = clock - t.last;
      t.top = up;
      if (depth < kDeepest) {
        note = "pump too small";
        continue;
      }
      t.last = clock;
      if (t.beats >= 1 && (gap < kQuickest || gap > kSlowest)) {
        note = gap < kQuickest ? "too quick" : "too slow";
        t.beats = 1;
        continue;
      }
      if (++t.beats < 2) continue;
      t.beats = 0;
      if (offHer > (in.asked ? kLookingAsked : kLooking)) {
        note = "companion not looked at";
        continue;
      }
      if (!palmed) interval = gap, this->fist = f;
      palmed = true;
    }
    if (palmed) Fired();
    return palmed;
  }
  char const* Note() const { return note; }
  bool Pumping() const {
    for (auto const& t : tracks)
      if (t.off == 0 && t.init && ((t.beats > 0 && clock - t.last < kSlowest) || t.down)) return true;
    return clock - fired < 0.6f;
  }
  float interval = 0.6f;
  int fist = -1;

 private:
  struct Track {
    bool init = false, down = false;
    M::V3 palmWas{0, 0, 0};
    float fistY = 0, vy = 0, palmSpeed = 1, top = 0, off = 0, last = -99, downAt = 0;
    int beats = 0;
  } tracks[2];
  void Fired() {
    for (auto& t : tracks) t.beats = 0, t.down = false;
    fired = clock;
  }
  float clock = 0, fired = -99;
  char const* note = nullptr;
};

float SincePump();

enum class Answer {
  Play,
  Up,
  YourSaber,
  NotNow,
  Seen,
};
inline char const* Name(Answer a) {
  return a == Answer::Play ? "the game" : a == Answer::Up ? "up first" : a == Answer::YourSaber ? "saber activity in progress" : a == Answer::NotNow ? "not now" : "answered already";
}
struct Blocks {
  bool yourSaber = false;
  bool herOwn = false;
  bool dropped = false;
  bool fixed = false;
  bool onFloor = false;
};
constexpr float kAnswerWithin = 4, kAnswerHolds = 3;
class Answerer {
 public:
  Answer Pumped(Blocks const& b, float now) {
    Answer a = b.yourSaber ? Answer::YourSaber : b.herOwn && !b.dropped ? Answer::NotNow : b.fixed ? Answer::NotNow : b.onFloor ? Answer::Up : Answer::Play;
    bool same = (a == Answer::YourSaber || a == Answer::NotNow) && a == last && now - lastAt < kAnswerHolds;
    last = a, lastAt = now;
    return same ? Answer::Seen : a;
  }

 private:
  Answer last = Answer::Seen;
  float lastAt = -99;
};
}
