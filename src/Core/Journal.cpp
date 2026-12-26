#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"
#include "Core/Journal.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/Thread.hpp"

#include "Core/Favourites.hpp"
#include "Core/FinallyBeat.hpp"
#include "Core/Holidays.hpp"
#include "Core/Rhythm.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/Seal.hpp"
#include "Core/SealedJournal.hpp"
#include "Core/SealedFiles.hpp"
#include "Core/JournalFile.hpp"
#include "Core/JournalKeeper.hpp"
#include "Core/LevelPickerInternal.hpp"
#include "Core/Memories.hpp"
#include "Core/Milestones.hpp"
#include "Core/Memory.hpp"
#include "Core/ScoreGuard.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSO.hpp"
#include "GlobalNamespace/BeatmapDifficulty.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "Npc/Companion.hpp"
#include "Updates/Source.hpp"
#include "Npc/Duel.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"
#include "metacore/shared/internals.hpp"
#include "metacore/shared/songs.hpp"
#include "metacore/shared/stats.hpp"

DEFINE_TYPE(PalSaber, JournalKeeper);

namespace PalSaber::Journal {
namespace {
std::string Dir() { return Paths::Data() + "journal/"; }
char const* sealedWith = nullptr;
JournalFile::Writer* writer = nullptr;
std::mutex putLock;
std::atomic<bool> writerOpen{false}, inMap{false};
std::atomic<bool> pastReady{false};
std::mutex pastM;
std::condition_variable pastCv;
bool readersStarted = false;
std::atomic<bool> newDiary{false};
bool newDiaryTold = false;
constexpr size_t kCache = 4u << 20;
std::mutex cacheM;
std::unordered_map<std::string, std::string> cache;
size_t cacheBytes = 0;
std::string Opened(std::string_view stored) {
  if (!Seal::IsSealedLine(stored)) return std::string(stored);
  {
    std::lock_guard l(cacheM);
    if (auto it = cache.find(std::string(stored)); it != cache.end()) return it->second;
  }
  std::string plain = writerOpen ? writer->Unseal(stored) : std::string();
  if (plain.empty()) return plain;
  std::lock_guard l(cacheM);
  if (cacheBytes + stored.size() + plain.size() <= kCache) cacheBytes += stored.size() + plain.size(), cache.emplace(std::string(stored), plain);
  return plain;
}
std::string OpenedFn(std::string_view s) { return Opened(s); }
int64_t sessionId = 0;
Session session;
bool opened = false;
bool ended = false;
bool summaryDirty = false;
float summaryAt = 0;
SafePtrUnity<UnityEngine::GameObject> keeper;
bool songOpen = false;
bool songDuel = false, songHers = false;
double songStartedAt = 0;
int songsTogether = 0, fcTogether = 0;
std::string songLevel;
std::string songKey;
std::string doing;
double doingSince = 0;
float doingPoll = 0;

double Now() {
  using namespace std::chrono;
  return (double)duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count() / 1000.0;
}
float Real() { return UnityEngine::Time::get_realtimeSinceStartup(); }
MoodValues Values(Mood const& m) {
  MoodValues v;
  float in[6] = {m.valence, m.arousal, m.energy, m.boredom, m.affection, m.mischief};
  for (int k = 0; k < 6; k++) v.v[k] = in[k];
  return v;
}
void Put(std::string const& line) {
  if (!writer || line.empty()) return;
  {
    std::lock_guard l(putLock);
    if (!Seal::Hold(line)) writer->Append(line);
  }
  Memories::Add(line);
  summaryDirty = true;
}

void OpenSession() {
  if (opened || !writer || Memory::AwaySeconds() == -2) return;
  opened = true;
  auto& cfg = getPluginConfig();
  int64_t away = Memory::AwaySeconds();
  std::time_t t = std::time(nullptr);
  std::tm local{};
  localtime_r(&t, &local);
  Put(session.Line(Now(), "session_start",
                   {F("character", cfg.Character.GetValue()), F("personality", std::string(CurrentPersonality().id)), F("away_s", (long long)away),
                    F("hour", local.tm_hour + local.tm_min / 60.0), F("version", VERSION)}));
  session.Set("character", cfg.Character.GetValue());
  session.Set("personality", std::string(CurrentPersonality().id));
  session.SetNumber("away_s", (double)away);
  session.SetNumber("songs_together", 0), session.SetNumber("fc_together", 0);
}

void EndSession(char const* why) {
  if (!writer || !opened || ended) return;
  ended = true;
  if (!doing.empty()) Put(session.Line(Now(), "doing", {F("what", doing), F("for_s", Now() - doingSince), F("cut", true)}));
  Put(session.Line(Now(), "session_end", {F("why", why)}));
  writer->EndSession(session.Summary(false));
  writer->Flush();
  {
    std::lock_guard l(cacheM);
    cache.clear(), cacheBytes = 0;
  }
}

char const* Result(Song::Event e) { return e == Song::Event::Finished ? "cleared" : e == Song::Event::Failed ? "failed" : "quit"; }

void SongStarted() {
  namespace S = MetaCore::Stats;
  auto s = Song::Current();
  auto key = MetaCore::Songs::GetSelectedKey(true);
  auto const& title = Song::Name();
  songOpen = true, songStartedAt = Now();
  songDuel = Duel::SideBySideStarting();
  songHers = ScoreGuard::IsHerRun();
  std::string level = key.levelId ? std::string(key.levelId) : "";
  songLevel = level;
  std::string ch = LevelPicker::detail::CharName(key.beatmapCharacteristic.unsafePtr());
  songKey = FinallyBeat::Key(level, ch, s.difficulty);
  Put(session.Line(Now(), "song_start",
                   {F("level", level), F("name", title.name), F("sub", title.sub), F("artist", title.artist), F("characteristic", ch),
                    F("diff", s.difficulty), F("speed", s.songSpeed), F("length_s", s.length), F("notes", S::GetSongNotes(S::BothSabers)),
                    F("who", songDuel ? "duel" : songHers ? "her" : "you"), F("multiplayer", s.multiplayer), F("replay", s.replay)}));
  if (writer) writer->Hold(true);
  inMap = true;
}

void SongEnded(Song::Event e) {
  if (!songOpen) return;
  songOpen = false, inMap = false;
  namespace S = MetaCore::Stats;
  auto s = Song::Current();
  auto const& title = Song::Name();
  int herNotes = 0, herLost = 0;
  for (int c : {0, 1}) {
    auto p = Song::CompanionStats(c);
    herNotes += p.good + p.bad + p.missed, herLost += p.bad + p.missed;
  }
  bool duel = (songDuel || Duel::SideBySide()) && !Duel::NotThisMap();
  bool hers = songHers || ScoreGuard::IsHerRun();
  char const* who = duel ? "duel" : hers ? "her" : herNotes > 0 || ScoreGuard::RunInterfered() ? "together" : "you";
  int score = S::GetScore(S::BothSabers), most = S::GetMaxScore(S::BothSabers), songMost = S::GetSongMaxScore();
  double acc = most > 0 ? 100.0 * score / most : -1;
  bool fc = e == Song::Event::Finished && s.misses == 0 && s.cuts + herNotes > 0 && herLost == 0;
  std::string line = session.Line(
      Now(), "song_end",
      {F("name", title.name), F("diff", s.difficulty), F("result", Result(e)), F("who", who), F("score", score), F("max_so_far", most),
       F("max", songMost), F("acc", acc), F("cuts", s.cuts), F("misses", s.misses), F("max_combo", s.maxCombo), F("fc", fc),
       F("her_notes", herNotes), F("her_lost", herLost), F("her_acc", duel ? (double)Duel::HerScore().Percent() : -1.0), F("her_failed", duel && Duel::HerScore().failed),
       F("played_s", s.time), F("length_s", s.length), F("wall_s", Now() - songStartedAt), F("nofail", MetaCore::Internals::noFail),
       F("campaign", s.campaign)});
  Put(line);
  bool attempt = FinallyBeat::Attempt(s.time, Now() - songStartedAt, s.songSpeed, s.multiplayer, s.campaign, MetaCore::Internals::noFail);
  if (auto fails = FinallyBeat::SongEnded(attempt ? songKey : "", who, Result(e), s.replay)) {
    Event("finally_beat", {F("name", title.name), F("diff", s.difficulty), F("fails", *fails), F("who", who)});
    if (Rng::Chance(0.85f)) FinallyBeat::Celebrate({title.name, *fails});
  }
  Session::SongLine g;
  g.name = title.name, g.who = who, g.result = Result(e), g.difficulty = s.difficulty, g.accuracy = acc;
  session.Song(std::move(g));
  double speed = s.songSpeed > 0.5 ? s.songSpeed : 1.0;
  bool played = e != Song::Event::Quit && s.length > 0 && Now() - songStartedAt >= 0.5 * s.length / speed;
  if (!s.replay && played && (std::string_view(who) == "together" || std::string_view(who) == "duel")) {
    songsTogether++, fcTogether += fc;
    session.SetNumber("songs_together", songsTogether), session.SetNumber("fc_together", fcTogether);
    Milestones::SongEnded(who, fc);
  }
  if (!s.replay) Favourites::SongEnded(songLevel, title.name, title.artist, s.bpm, who, Result(e), fc, s.length > 0 ? s.time / s.length : 1.0);
}

void MakeKeeper() {
  if (keeper) return;
  auto go = UnityEngine::GameObject::New_ctor("PalSaberJournal");
  UnityEngine::Object::DontDestroyOnLoad(go);
  go->AddComponent<JournalKeeper*>();
  keeper = go;
}
}

void OpenWriter() {
  using namespace std::chrono_literals;
  for (int i = 0; inMap && i < 1800; i++) std::this_thread::sleep_for(1s);
  auto opened = SealedJournal::Open(Dir(), [] { return inMap.load(); }, [](std::string const& s) { }, SealedFiles::Plain());
  if (opened.moving || opened.notNow) ((void)0);
  newDiary = opened.newDiary;
  sealedWith = opened.sealed ? "headset key" : nullptr;
  auto o = std::move(opened.options);
  writer->Open(std::move(o));
  {
    std::lock_guard l(putLock);
    for (auto const& line : Seal::TakeHeld()) writer->Append(line);
    writerOpen = true;
  }
  {
    std::lock_guard l(pastM);
    pastReady = true;
  }
  pastCv.notify_all();
}
void StartReaders() {
  if (readersStarted || !pastReady) return;
  readersStarted = true;
  Memories::Install(Dir(), sessionId, Opened);
  Milestones::Install(Dir(), Opened);
  Holidays::Install();
  FinallyBeat::Install(Dir(), sessionId, OpenedFn);
  if (newDiary) Event("key_new");
}

void Install() {
  if (writer) return;
  writer = new JournalFile::Writer;
  sessionId = (int64_t)std::time(nullptr);
  session.Start(sessionId, Now());
  SealedFiles::WhenOpen([] { Detached("Journal open", [] { Guard("Journal open", OpenWriter); }); });
  SetFeelHook([](Feel f, float scale, MoodDelta const& d, Mood const& after) {
    float moved[6] = {d.valence, d.arousal, d.energy, d.boredom, d.affection, d.mischief};
    OnFeel((int)f, Info(f).name, scale, moved, after);
  });
  Song::Subscribe([](Song::Event e, int) {
    if (e != Song::Event::Started && e != Song::Event::Finished && e != Song::Event::Failed && e != Song::Event::Quit) return;
    Guard("Journal song", [&] {
      if (e == Song::Event::Started) return SongStarted();
      SongEnded(e);
    });
  });
  Context::Subscribe([](GameContext, GameContext now) {
    Guard("Journal context", [&] {
      if (now == GameContext::Song) return;
      OpenSession();
      StartReaders();
      if (now == GameContext::Menu) MakeKeeper();
      if (songOpen) SongEnded(Song::Event::Quit);
      if (writer) writer->Hold(false);
      if (writer && !ended) writer->Summary(session.Summary(true)), summaryDirty = false;
    });
  });
}

void Event(std::string_view kind, std::initializer_list<F> fields) {
  if (!writer) return;
  Put(session.Line(Now(), kind, fields));
}

void OnFeel(int index, char const* name, float scale, float const moved[6], Mood const& after) {
  if (!writer) return;
  double t = Now();
  auto v = Values(after);
  Put(session.Feel(t, index, name, scale, moved, v));
  if (session.SnapshotDue(t)) Put(session.Mood(t, "every 5 min", v));
}

void MoodNow(std::string_view why, Mood const& m) {
  if (writer) Put(session.Mood(Now(), why, Values(m)));
}

void Note(std::string const& key, std::string const& value) {
  session.Set(key, value);
  summaryDirty = true;
}

void Flush() {
  if (!writer) return;
  if (ended) return writer->Flush();
  writer->Summary(session.Summary(true));
  summaryDirty = false;
  writer->Flush();
}

namespace {
void Poll(float dt) {
  if (!writer) return;
  if (!Song::Current().active) OpenSession(), StartReaders();
  Rhythm::Tick(dt);
  Holidays::Tick(dt);
  if ((doingPoll -= dt) > 0) return;
  doingPoll = 0.5f;
  auto c = Companion::Instance();
  std::string now = c ? c->CurrentIntention() : "";
  if (now != doing) {
    double t = Now();
    if (!doing.empty()) Put(session.Line(t, "doing", {F("what", doing), F("for_s", t - doingSince)}));
    doing = now, doingSince = t;
  }
  if (summaryDirty && !ended && Real() - summaryAt > 15 && !Song::Current().active) {
    writer->Summary(session.Summary(true));
    summaryDirty = false, summaryAt = Real();
  }
}
}
}

void PalSaber::JournalKeeper::Update() {
  Guard("JournalKeeper", [&] { Journal::Poll(UnityEngine::Time::get_unscaledDeltaTime()); });
  Guard("Updates", [&] { Updates::Tick(UnityEngine::Time::get_unscaledDeltaTime()); });
}
void PalSaber::JournalKeeper::OnApplicationPause(bool paused) {
  Updates::Paused(paused);
  Guard("JournalKeeper pause", [&] {
    if (!paused) return;
    Journal::Event("app_paused");
    Journal::Flush();
  });
}
void PalSaber::JournalKeeper::OnApplicationQuit() {
  Updates::Paused(true);
  Guard("JournalKeeper quit", [&] { Journal::EndSession("quit"); });
}

namespace {
std::atomic<bool> pastUnreadable{false};
}
std::vector<std::string> PalSaber::Journal::PastSessions() {
  std::vector<std::string> out;
  if (!writer || !WaitPast(15000)) return out;
  for (char const* name : {"session_open.json", "sessions.jsonl"}) {
    std::vector<std::string> lines;
    if (Read r = JournalFile::Writer::ReadLinesWhole(Dir() + name, lines, true); r != Read::Ok && r != Read::Missing) {
      WARN("Journal: {} {}: history unavailable this session", name, Why(r));
      pastUnreadable = true;
      return {};
    }
    for (auto& line : lines) {
      if (line.empty()) continue;
      std::string plain = Opened(line);
      if (!plain.empty() && plain.front() == '{' && plain.back() == '}') out.push_back(std::move(plain));
    }
  }
  return out;
}
int64_t PalSaber::Journal::SessionId() { return sessionId; }
bool PalSaber::Journal::PastUnreadable() { return pastUnreadable; }
std::string PalSaber::Journal::Unseal(std::string_view line) { return Opened(line); }
bool PalSaber::Journal::PastReady() { return pastReady; }
bool PalSaber::Journal::NewDiaryNews() { return newDiary && !newDiaryTold; }
void PalSaber::Journal::NewDiaryTold() { newDiaryTold = true; }
bool PalSaber::Journal::WaitPast(int ms) {
  std::unique_lock l(pastM);
  return pastCv.wait_for(l, std::chrono::milliseconds(ms), [] { return pastReady.load(); });
}
