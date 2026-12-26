#include "Core/PrivateLog.hpp"
#include "Brain/Tired.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "Brain/Intention.hpp"
#include "Brain/Mood.hpp"
#include "Npc/NoGesture.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::Tired {
namespace {
constexpr float kRestWish = 120;
constexpr float kRestedWithin = 600;
float clock_ = 0;
float lastNo = -1e6f;
bool owesYes = false;
int lastLine = -1, lastYes = -1, lastLook = -1, lastStill = -1, lastGive = -1;
constexpr float kForget = 300;
struct Streak {
  char const* what = nullptr;
  int n = 0;
  float at = -1000;
};
Streak streaks[8];
Streak& StreakOf(char const* what) {
  Streak* free = nullptr;
  for (auto& s : streaks) {
    if (s.what && std::strcmp(s.what, what) == 0) {
      if (clock_ - s.at > kForget) s.n = 0;
      return s;
    }
    if (!s.what && !free) free = &s;
  }
  if (!free) free = &streaks[0];
  *free = Streak{what, 0, -1000};
  return *free;
}

template <int N>
int Fresh(int& last) {
  int k = Rng::RangeInt(0, N - 1);
  if (k == last) k = (k + 1) % N;
  return last = k;
}

void LooksTired(Actor& a) {
  a.LookAtPlayer(2.5f);
  int look = Rng::Chance(0.5f) && lastLook != 0 ? 0 : Fresh<3>(lastLook);
  lastLook = look;
  switch (look) {
    case 0:
      a.Face(Expression::Yawn, 0.9f, 1.4f);
      a.CloseEyes(1.2f);
      a.HeadTilt(-8, Rng::Jitter(6), 2.2f);
      break;
    case 1:
      a.Face(Expression::Sleepy, 0.75f, 3);
      a.SayNo(NoGesture::Mood::Tired);
      break;
    default:
      a.Face(Expression::HalfLidded, 0.85f, 3);
      a.HeadTilt(12, Rng::Jitter(8), 2.6f);
      break;
  }
  static char const* const lines[] = {"tired~, give me a minute", "mm... give me a minute~", "I'm so tired... a minute?",
                                      "maybe in a minute? I'm beat..."};
  a.Say(lines[Fresh<4>(lastLine)]);
}

void GivesIn(Actor& a) {
  a.LookAtPlayer(2.5f);
  a.Face(Expression::Joy, 0.7f, 2.5f);
  a.HeadTilt(-8, Rng::Jitter(6), 1.5f);
  static char const* const lines[] = {"okay okay~ you win!", "okay okay~ hehe", "fine, fine~ you really mean it!"};
  a.Say(lines[Fresh<3>(lastGive)]);
}

void Rested(Actor& a) {
  a.LookAtPlayer(2.5f);
  a.Face(Expression::Relaxed, 0.7f, 2.5f);
  a.HeadTilt(-6, Rng::Jitter(5), 1.5f);
  static char const* const lines[] = {"okay~ I'm a bit better now", "mm, okay! I rested a little", "okay, I'm better~ let's go"};
  a.Say(lines[Fresh<3>(lastYes)]);
}
}

void Tick(float dt) { clock_ += std::max(0.0f, dt); }

float RestWish() {
  float since = clock_ - lastNo;
  return since < 0 || since > kRestWish ? 0.0f : 1 - since / kRestWish;
}

bool OwesYes() { return owesYes; }

int Refused(char const* what) {
  auto& s = StreakOf(what);
  s.n++, s.at = clock_;
  owesYes = true;
  return s.n;
}
char const* StillNoLine() {
  static char const* const lines[] = {"hehe~ still no!", "mou~ I said not now~", "nope~ not yet, silly!", "hmm... still no~"};
  return lines[Fresh<4>(lastStill)];
}
void Agreed(char const* what) { StreakOf(what).n = 0, owesYes = false; }
bool MustSayYes(char const* what, float energy) { return owesYes || StreakOf(what).n >= MostNoes(energy); }

Answer Ask(Actor& a, char const* what) {
  auto const& m = a.Feel();
  float no = TiredRefusal(m.energy);
  auto& streak = StreakOf(what);
  bool given = streak.n >= MostNoes(m.energy);
  bool owed = owesYes, recent = clock_ - lastNo < kRestedWithin;
  if (given) owesYes = false;
  Answer r = given                                              ? Answer::Rested
             : TiredNo(m.energy, Rng::Range(0.0f, 1.0f), owesYes, clock_ - lastNo) ? Answer::TooTired
             : owed && recent                                   ? Answer::Rested
                                                                : Answer::Fine;
  if (r == Answer::TooTired) {
    lastNo = clock_;
    streak.n++, streak.at = clock_;
    a.Feel().On(Feel::TooTiredToPlay, {});
    LooksTired(a);
  } else {
    streak.n = 0;
    if (given) GivesIn(a);
    else if (r == Answer::Rested) Rested(a);
  }
  return r;
}

void NapEnded(Actor& a, float before) {
  float now = a.Feel().energy;
  if (before < 0.4f && now - before > 0.15f && Rng::Chance(0.7f)) {
    a.Face(Expression::Joy, 0.8f, 2.5f);
    a.Say(Rng::Chance(0.5f) ? "all better!" : "mmh~ all better!");
  }
}

}
