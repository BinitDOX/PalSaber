#include "Core/PrivateLog.hpp"
#include "Npc/Duel.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>
#include <utility>

#include "Core/Context.hpp"
#include "Core/HerScores.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/Song.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/DuelBow.hpp"
#include "Npc/DuelHud.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/Photos.hpp"
#include "Npc/SoloShow.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "logging.hpp"
#include "metacore/shared/internals.hpp"
#include "metacore/shared/stats.hpp"

namespace PalSaber::Duel {
using namespace M;
namespace {
constexpr float kArmedFor = 600;
bool subscribed = false, armed = false, inMap = false, sideBySide = false;
bool openCant = false, notThisMap = false, told = true;
float openLook = 0;
Who challenger = Who::None;
float armedAt = 0, bowedAt = -1e9f;
DuelBow bow;
float answerUntil = -1e9f;
Score her;
Result pending;
bool hasResult = false;
float quitAt = -1e9f;
bool quitDuel = false;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
bool CantDuel(Song::Now const& s) { return s.rotating || (s.customGeometry && !s.kindPending) || s.multiplayer || s.replay; }
std::string cancelledName;
float cancelledAt = -1e9f;
void WatchThisOne(char const* how) {
  static float toldAt = -1e9f;
  notThisMap = true, armed = true, armedAt = Now();
  if (Now() - toldAt > 30) told = false, toldAt = Now();
}

void Hit(Score& s, int points) {
  s.score += points * s.multiplier;
  s.hits++, s.combo++;
  if (s.multiplier < 8 && ++s.eight >= s.multiplier * 2) s.multiplier *= 2, s.eight = 0;
}
void MostFor(Score& s) {
  int n = s.hits + s.misses, m = 1, e = 0;
  s.most = 0;
  for (int i = 0; i < n; i++) {
    s.most += 115 * m;
    if (m < 8 && ++e >= m * 2) m *= 2, e = 0;
  }
}

float YourPercent() {
  int most = MetaCore::Stats::GetSongMaxScore();
  return most > 0 ? 100.0f * (float)MetaCore::Stats::GetScore(MetaCore::Stats::BothSabers) / (float)most : -1;
}

void Started() {
  DuelHud::HideResult();
  if (!armed && quitDuel && Now() - quitAt < 6) {
    quitDuel = false, inMap = true, sideBySide = true, her = {};
    return;
  }
  quitDuel = false;
  if (!armed || SoloShow::Hers()) return;
  bool cant = openCant || notThisMap, again = Song::Name().name == cancelledName && Now() - cancelledAt < 120;
  notThisMap = false, openCant = false;
  if (cant || again || CantDuel(Song::Current())) return WatchThisOne(cant ? "the picked map" : again ? "the same map again" : "this map");
  told = true;
  armed = false, inMap = true, her = {}, hasResult = false, sideBySide = true;
}
constexpr bool kRanOutIsAFail = true;
constexpr float kOpeningGrace = 90, kOpeningMin = 45, kOpeningFloor = 0.10f, kOpeningBack = 0.50f, kOpeningStay = 10;
void NetBounds(float& least, float& most) {
  float length = Song::Current().length, half = length > 0 ? 0.5f * length : 1e9f;
  most = std::min(kOpeningGrace, half), least = std::min(kOpeningMin, most);
}

void Ended(bool finished) {
  if (!inMap) return;
  inMap = false;
  Result r;
  r.challenger = challenger, r.song = Song::Name().name;
  float you = finished ? YourPercent() : -1;
  sideBySide = false;
  MostFor(her);
  if (int most = MetaCore::Stats::GetSongMaxScore(); finished && !her.failed && most > her.most) her.most = most;
  r.herPlayed = her.hits + her.misses > 0;
  r.herRanOutAt = her.emptied ? her.emptiedAt : -1, r.herFailed = her.failed, r.youStoppedAt = Song::Current().time;
  if (int most = MetaCore::Stats::GetMaxScore(MetaCore::Stats::BothSabers); !finished && most > 0)
    r.youSoFar = 100.0f * (float)MetaCore::Stats::GetScore(MetaCore::Stats::BothSabers) / (float)most;
  r.you = you, r.youFailed = !finished, r.her = r.herPlayed ? her.Percent() : -1, r.herFull = her.misses == 0 && her.hits > 0;
  if (r.her >= 0 && (finished || r.herFailed)) {
    HerScores::Run run;
    run.score = her.score, run.most = her.most, run.misses = her.misses, run.fullCombo = r.herFull && !r.herFailed, run.passed = !r.herFailed;
    HerScores::Record(run);
  }
  Confetti::NotTogether();
  bool yourFC = finished && MetaCore::Stats::GetFullCombo(MetaCore::Stats::BothSabers);
  if (yourFC && r.herFull) Confetti::Happened(Confetti::Moment::DuelTie);
  else if (finished && !r.herFailed && r.her > you) Confetti::HerResult(true, r.herFull);
  else if (yourFC) Confetti::Happened(Confetti::Moment::YourFC);
  pending = r, hasResult = true;
}
}

static void Bowed() {
  bowedAt = Now();
  if (armed || Context::Current() != GameContext::Menu) return;
  if (auto c = Companion::Instance()) c->YouCall({"a bow", "duel-answer", OneThingAtATime, CallStands});
}

void Arm(Who who) {
  armed = true, challenger = who, armedAt = Now(), hasResult = false;
}
void Disarm() {
  if (armed) ((void)0);
  armed = false;
}
bool Armed() { return armed; }
Who Challenger() { return challenger; }

void Tick(float dt) {
  if (!subscribed) {
    subscribed = true;
    Song::Subscribe([](Song::Event e, int) {
      if (e == Song::Event::Started) Started();
      else if (e == Song::Event::Finished || e == Song::Event::Failed) Ended(e == Song::Event::Finished);
      else if (e == Song::Event::Quit && inMap) {
        quitDuel = sideBySide, quitAt = Now();
        inMap = false, sideBySide = false;
      }
    });
  }
  if (armed && Context::Current() == GameContext::Menu && (openLook -= dt) <= 0) {
    openLook = 0.4f;
    LevelPicker::Pick p;
    openCant = LevelPicker::OpenNow(p) && LevelPicker::CantJoin(p);
  }
  if (!armed) openCant = false;
  if (Context::Current() == GameContext::Menu) notThisMap = false, told = true, quitDuel = false;
  if (inMap && sideBySide && Context::Current() == GameContext::Song) {
    auto s = Song::Current();
    if (s.time < 15 && CantDuel(s)) {
      inMap = false, sideBySide = false, her = {}, cancelledName = Song::Name().name, cancelledAt = Now();
      WatchThisOne("detected from the map file");
    }
  }
  if (armed && Now() - armedAt > kArmedFor) Disarm();
  DuelHud::TickResult();
  if (inMap) return bow.Reset();
  static float lentAt = -1e9f;
  if (Photos::Holder() >= 0) lentAt = Now();
  auto c = Companion::Instance();
  V3 feet, herHead, head, fwd;
  UnityEngine::Quaternion facing;
  if (!c || !c->WhereSheStands(feet, herHead, facing)) return;
  Photos::YourHead(head, fwd);
  PlayerHands::Update();
  auto l = PlayerHands::Get(0), r = PlayerHands::Get(1);
  if (!l || !r) return;
  bow.Answering(Now() < answerUntil);
  char deep[320];
  if (bow.Feed(head, fwd, l->get_transform()->get_position(), r->get_transform()->get_position(), feet.y, herHead, dt)) {
    bow.Describe(deep, sizeof deep);
    if (Photos::Holder() < 0 && Now() - lentAt < 3) ((void)0);
    else Bowed();
  } else if (bow.miss) {
    bow.Describe(deep, sizeof deep);
  }
}
void AnswerWindow(float seconds) { answerUntil = seconds > 0 ? Now() + seconds : -1e9f; }
bool YouBowed(float seconds) {
  if (Now() - bowedAt > seconds) return false;
  bowedAt = -1e9f;
  return true;
}
bool CallStands(Actor const& a) { return a.Now().context == GameContext::Menu && !armed; }

bool SideBySide() { return inMap && sideBySide; }
bool SideBySideStarting() {
  return SideBySide() || (quitDuel && Now() - quitAt < 6 && Context::Current() != GameContext::Menu && !SoloShow::Hers()) ||
         (armed && !SoloShow::Hers() && !notThisMap && !(openCant && Context::Current() != GameContext::Menu));
}
bool NotThisMap() { return notThisMap; }
bool CantDuelOpenMap() { return armed && openCant && !SoloShow::Hers(); }
bool TakeNotThisMap() { return notThisMap && !std::exchange(told, true); }

void HerNote(bool hit, float timingError) {
  if (!SideBySide() || her.failed) return;
  float now = Song::Current().time;
  if (her.firstNoteAt < 0) her.firstNoteAt = now;
  if (hit) {
    int points = 100 + (int)std::lround(15 * std::clamp(1 - timingError / 0.06f, 0.0f, 1.0f));
    Hit(her, points);
    her.energy = std::min(1.0f, her.energy + 0.01f);
    if (her.held && !her.netDone && her.energy > kOpeningBack) {
      if (her.backSince < 0) her.backSince = now;
      float least, most;
      NetBounds(least, most);
      if (now - her.firstNoteAt >= least && now - her.backSince >= kOpeningStay)
        her.netDone = true, ((void)0);
    }
  } else {
    her.misses++, her.combo = 0, her.eight = 0;
    if (her.multiplier > 1) her.multiplier /= 2;
    float least, grace;
    NetBounds(least, grace);
    bool opening = now - her.firstNoteAt < grace && !her.netDone;
    float rest = opening ? kOpeningFloor : 0.0f;
    if (opening && her.energy - 0.15f < rest && !std::exchange(her.held, true))
      ((void)0);
    her.energy = std::max(rest, her.energy - 0.15f);
    if (her.energy <= kOpeningBack) her.backSince = -1;
    if (her.energy <= 0 && !her.emptied) {
      her.emptied = true, her.emptiedAt = now;
      her.failed = kRanOutIsAFail && !NoFail();
    }
  }
}
bool HerFailed() { return SideBySide() && her.failed; }
bool NoFail() { return MetaCore::Internals::noFail; }

Score HerScore() {
  Score s = her;
  MostFor(s);
  return s;
}

bool HasResult() { return hasResult; }
bool TakeResult(Result& out) {
  if (!hasResult) return false;
  out = pending, hasResult = false;
  return true;
}

}
