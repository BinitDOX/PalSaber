#pragma once
#include <string>

#include "Utils/Math.hpp"

namespace PalSaber {
class Actor;
}
namespace PalSaber::Duel {
enum class Who { None, You, Her };

void Arm(Who challenger);
void Disarm();
bool Armed();
Who Challenger();

void Tick(float dt);
bool YouBowed(float seconds);
void AnswerWindow(float seconds);
bool CallStands(Actor const& a);
void OneThingAtATime(Actor& a, char const* busyWith);

bool SideBySide();
bool SideBySideStarting();
bool CantDuelOpenMap();
bool TakeNotThisMap();
bool NotThisMap();

struct Score {
  int score = 0, most = 0, hits = 0, misses = 0, combo = 0, multiplier = 1, eight = 0;
  float energy = 0.5f;
  bool emptied = false;
  float emptiedAt = -1;
  bool failed = false;
  float firstNoteAt = -1;
  bool held = false;
  float backSince = -1;
  bool netDone = false;
  float Percent() const { return most > 0 ? 100.0f * (float)score / (float)most : 0.0f; }
};
void HerNote(bool hit, float timingError);
Score HerScore();
bool HerFailed();
bool NoFail();

struct Result {
  Who challenger = Who::None;
  float you = -1, her = -1;
  bool youFailed = false, herFull = false;
  bool herPlayed = false;
  float herRanOutAt = -1;
  bool herFailed = false;
  float youStoppedAt = -1;
  float youSoFar = -1;
  std::string song;
};
bool HasResult();
bool TakeResult(Result& out);

}
