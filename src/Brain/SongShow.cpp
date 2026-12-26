#include "Brain/SongShow.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Brain/FirstMeeting.hpp"
#include "Brain/Personality.hpp"
#include "Brain/PlayUrge.hpp"
#include "Config.hpp"
#include "Interop/TriickSaber.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/Duel.hpp"
#include "Npc/SaberControl.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::SongShow {
namespace {
constexpr int kShows = 4;
constexpr char const* kNames[] = {"pom poms", "walking past", "stealing a saber", "asking for a saber", "nothing"};
constexpr char const* kIds[] = {"pom-poms", "walk-past", "steal-saber", "ask-saber"};
constexpr float kWeight[] = {5.5f, 2.0f, 2.5f, 2.5f};
constexpr float kAtLatest[] = {3, 6, 0, 0};
constexpr float kCounts = 40;
constexpr int kHardestSteal = 3;
constexpr float kLastStart = 35;

Show plan = Show::None, done = Show::None;
bool picked = false, over = false;
int mapCount = -1, since[kShows] = {};
int lastSaber = -1;
float mapTime = 0, startAfter = 0, nextLog = 0;
std::string waiting;

int I(Show s) { return (int)s; }
bool Saber(Show s) { return s == Show::Steal || s == Show::Ask; }

std::string WhyNot(Show s, Song::Now const& song, int saber) {
  if (FirstMeeting::Skips(kIds[I(s)])) return "first session of a new player";
  auto& cfg = getPluginConfig();
  if (s == Show::PomPoms) return HandProps::Available(HandProps::Kind::PomPoms) ? "" : "not in this bundle";
  if (Saber(s) && SaberControl::OneSaber()) return "a one-saber map";
  if (Saber(s) && Duel::NotThisMap()) return "watching this map (the duel is next)";
  if (song.multiplayer || song.replay || song.rotating || song.customGeometry) return "not on this kind of map";
  if (Saber(s)) {
    if (song.campaign) return "a campaign mission";
    if (song.difficulty > kHardestSteal) return "Expert+";
    if (Interop::TriickSaber::LoadedWithoutApi()) return "this TriickSaber version cannot share sabers";
    if (!cfg.DisableSubmissionOnInterference.GetValue()) return "\"No score upload if they helped\" is off";
    if (s == Show::Steal && NextGap(song, 15, kStealGap, saber) < 0) return "no gap long enough in that saber's notes";
  }
  return "";
}

void Pick(Actor const& a, Song::Now const& song) {
  auto const& m = a.Feel();
  auto const& persona = CurrentPersonality();
  float pull = PlayUrge::Pull(m.play);
  float mood[kShows] = {0.8f + 0.6f * m.valence * m.arousal, 0.6f + 1.1f * m.mischief, pull * (0.25f + 0.9f * m.mischief), pull * (0.2f + 0.7f * m.affection)};
  if (lastSaber >= 0) mood[lastSaber] *= 0.5f;
  float w[kShows + 1], sum = w[kShows] = 1 + 0.5f * Tiredness(a.Feel().energy);
  int due = -1;
  std::string why[kShows];
  for (int i = 0; i < kShows; i++) {
    float like = persona.Weight(kIds[i]);
    why[i] = WhyNot((Show)i, song, SaberOnHerSide(a));
    bool saber = Saber((Show)i);
    if (saber && why[i].empty() && pull <= 0) why[i] = "has played enough";
    w[i] = why[i].empty() ? kWeight[i] * like * mood[i] * (saber ? 1 : 1 + 0.5f * since[i]) : 0;
    sum += w[i];
    if (!saber && w[i] > 0 && since[i] >= kAtLatest[i] / like && (due < 0 || since[i] / kAtLatest[i] > since[due] / kAtLatest[due])) due = i;
  }
  int got = kShows;
  float steal = w[I(Show::Steal)], ask = w[I(Show::Ask)];
  bool must = m.play >= PlayUrge::kMust && steal + ask > 0;
  if (must) got = Rng::Range(0.0f, steal + ask) < steal ? I(Show::Steal) : I(Show::Ask);
  else if (due >= 0) got = due;
  else
    for (float r = Rng::Range(0.0f, sum); int i : {0, 1, 2, 3, 4})
      if ((r -= w[i]) <= 0) {
        got = i;
        break;
      }
  plan = (Show)got;
  std::string odds;
  for (int i = 0; i < kShows; i++)
    odds += fmt::format("{} {}, ", kNames[i], why[i].empty() ? fmt::format("{:.0f}%{}", 100 * w[i] / sum, Saber((Show)i) ? "" : fmt::format(" ({} maps without)", since[i])) : "no: " + why[i]);
}

bool OtherMap(Actor const& a, Song::Now const& song) {
  return !picked || a.Now().songEndCount != mapCount || song.time < mapTime - 1;
}

void NewMap(Actor const& a, Song::Now const& song, bool pick = true) {
  if (picked) {
    if (!over && plan != Show::None) ((void)0);
    if (over || mapTime >= kCounts)
      for (int i = 0; i < kShows; i++) since[i] = over && I(done) == i ? 0 : since[i] + 1;
  }
  bool keep = picked && !over && mapTime < kCounts && plan != Show::None && WhyNot(plan, song, SaberOnHerSide(a)).empty();
  mapCount = a.Now().songEndCount;
  over = asked = false;
  done = Show::None;
  picked = true;
  waiting.clear();
  nextLog = 0;
  startAfter = std::max(10.0f, song.length * Rng::Range(0.08f, 0.4f));
  if (!pick) plan = Show::None;
  else if (keep) ((void)0);
  else Pick(a, song);
}
}

Show Planned(Actor const& a) {
  auto song = Song::Current();
  if (a.Now().context != GameContext::Song || !song.active) return Show::None;
  if (OtherMap(a, song)) {
    if (song.time < 2 || song.kindPending) return Show::None;
    NewMap(a, song);
  }
  mapTime = song.time;
  if (over) return Show::None;
  if (plan == Show::WalkPast && song.time > song.length * 0.65f) GiveUp(plan, "no suitable moment");
  return plan;
}

float StartAfter() { return startAfter; }

void Happened(Actor const& a, Show s, char const* what) {
  auto song = Song::Current();
  if (OtherMap(a, song)) NewMap(a, song, false);
  mapTime = song.time;
  if (!over) ((void)0);
  if (!over || done == Show::None) done = s;
  if (Saber(s)) lastSaber = I(s);
  over = true;
}

void GiveUp(Show s, std::string const& why) {
  if (over || plan != s || s == Show::None) return;
  auto song = Song::Current();
  bool poms = s != Show::PomPoms && song.length - song.time > kLastStart && WhyNot(Show::PomPoms, song, 0).empty();
  plan = poms ? Show::PomPoms : Show::None;
  waiting = why;
  startAfter = song.time;
}

void Waiting(Show s, std::string const& why) {
  if (plan != s || over || why == waiting) return;
  auto song = Song::Current();
  waiting = why;
  if (song.time < nextLog) return;
  nextLog = song.time + 10;
}

float Now(Show s) { return s == Show::None ? 0 : 3 / std::max(0.1f, CurrentPersonality().Weight(kIds[I(s)])); }

int SaberOnHerSide(Actor const& a) {
  int hand = a.Position().x < 0 ? 0 : 1;
  for (int s : {0, 1})
    if (SaberControl::HeldInHand(s) == hand) return s;
  return hand;
}

float NextGap(Song::Now const& s, float after, float seconds, int colour) {
  static std::vector<Song::NoteInfo> notes;
  Song::NotesBetween(after, s.length - 25, colour, notes);
  float need = seconds * std::max(0.5f, s.songSpeed);
  for (size_t i = 1; i < notes.size(); i++)
    if (notes[i].time - notes[i - 1].time >= need) return notes[i - 1].time;
  return -1;
}
}
