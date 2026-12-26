#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"
#include "Core/Favourites.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "Core/Journal.hpp"
#include "Core/LevelPicker.hpp"
#include "Npc/Companion.hpp"
#include "GlobalNamespace/BeatmapLevel.hpp"
#include "GlobalNamespace/LevelCollectionTableView.hpp"
#include "GlobalNamespace/LevelCollectionViewController.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "Core/Tempo.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"
#include "Core/SealedFiles.hpp"

namespace PalSaber::Favourites {
namespace {
std::string File() { return Paths::Data() + "favourites.tsv"; }
constexpr float kPickedFor = 3.0f;
constexpr float kSameAgain = 120.0f;

Book book;
bool loaded = false, readOnly = false;
std::string selId, selName, selArtist;
float selBpm = 0;
int pickedRank = -1;
std::string pickedName, lastExcitedId;
float pickedAt = -1e9f, lastExcitedAt = -1e9f;

double Now() {
  using namespace std::chrono;
  return (double)duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}
float Real() { return UnityEngine::Time::get_realtimeSinceStartup(); }

struct Played {
  std::string id, name, artist;
  float bpm;
  double weight, when;
};
std::vector<Played> session;
bool locked = false;
size_t sent = 0;
int taken = -1;

bool Parse(std::string const& text, Book& out) {
  bool any = out.Load(text);
  bool content = false;
  for (size_t at = 0; at < text.size() && !content;) {
    size_t end = std::min(text.find('\n', at), text.size());
    std::string_view line(text.data() + at, end - at);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
    content = !line.empty() && line[0] != '#';
    at = end + 1;
  }
  return any || !content;
}

void Save();
void Load() {
  if (loaded && taken == SealedFiles::Generation(File())) return;
  Seal::Loaded r;
  int gen = 0;
  if (!SealedFiles::Take(File(), r, &gen)) return;
  bool again = loaded;
  loaded = true, taken = gen;
  readOnly = r.state == Seal::State::ReadOnly, locked = r.state == Seal::State::Locked;
  book.all.clear();
  if (again) session.erase(session.begin(), session.begin() + (long)std::min(sent, session.size())), sent = 0;
  if (r.text.empty()) {
    if (readOnly) WARN("Favourites: favourites.tsv unreadable: read-only this session");
    else if (locked) ((void)0);
    else ((void)0);
  } else if (!Parse(r.text, book)) {
    book.all.clear();
    if (readOnly || locked) readOnly = true, WARN("Favourites: favourites.tsv corrupt: read-only");
    else SealedFiles::SetAside(File()), WARN("Favourites: favourites.tsv corrupt ({} bytes): moved aside, reset", r.text.size());
  } else {
  }
  if (!session.empty()) {
    for (auto const& p : session) book.Add(p.id, p.name, p.artist, p.bpm, p.weight, p.when);
    Save();
  }
}
void Save() {
  if (readOnly || !loaded) return;
  if (locked) {
    bool in = SealedFiles::Update(File(), [played = session](std::string const& stored) {
      Book b;
      if (!stored.empty() && !Parse(stored, b)) return stored;
      for (auto const& p : played) b.Add(p.id, p.name, p.artist, p.bpm, p.weight, p.when);
      return b.Save();
    });
    if (in) sent = session.size();
    else Load();
    return;
  }
  SealedFiles::Write(File(), book.Save());
  session.clear(), sent = 0;
}

void Selected(GlobalNamespace::BeatmapLevel* level) {
  if (!level) return;
  Load();
  selId = level->levelID ? static_cast<std::string>(level->levelID) : "";
  selName = level->songName ? SongName::Cut(static_cast<std::string>(level->songName)) : "";
  selArtist = level->songAuthorName ? SongName::Cut(static_cast<std::string>(level->songAuthorName)) : "";
  selBpm = Tempo::Known(level->beatsPerMinute);
  if (selId.empty() || LevelPicker::Busy()) return;
  int rank = book.Rank(selId, Now());
  if (rank < 0) return;
  float now = Real();
  if (selId == lastExcitedId && now - lastExcitedAt < kSameAgain) return;
  pickedRank = rank, pickedName = selName, pickedAt = now;
  lastExcitedId = selId, lastExcitedAt = now;
  if (auto c = Companion::Instance()) c->WakeBrain();
}
}

void SongEnded(std::string const& levelId, std::string const& name, std::string const& artist, float bpm, std::string const& who,
               std::string const& result, bool fullCombo, double played) {
  if (levelId.empty()) return;
  Load();
  double w = Weight(who, result, fullCombo, played);
  int before = book.Rank(levelId, Now());
  book.Add(levelId, name, artist, bpm, w, Now());
  session.push_back({levelId, name, artist, bpm, w, Now()});
  int after = book.Rank(levelId, Now());
  if (after >= 0 && before < 0) {
    Journal::Event("favourite_new", {Journal::F("name", name), Journal::F("rank", after + 1)});
  }
  Save();
}

bool TakePicked(int& rank, std::string& name) {
  if (pickedRank < 0) return false;
  if (Real() - pickedAt > kPickedFor) return pickedRank = -1, false;
  rank = pickedRank, name = pickedName, pickedRank = -1;
  return true;
}

bool HumPick(std::string& name, float& bpm) {
  Load();
  double now = Now();
  auto top = book.Top(now);
  if (top.empty()) return false;
  double sum = 0;
  for (int i : top) sum += book.Score(book.all[i], now);
  double roll = Rng::Range(0.0f, 1.0f) * sum;
  int pick = top.back();
  for (int i : top)
    if ((roll -= book.Score(book.all[i], now)) <= 0) {
      pick = i;
      break;
    }
  name = book.all[pick].name, bpm = book.all[pick].bpm;
  return !name.empty();
}

int Count() {
  Load();
  return (int)book.Top(Now()).size();
}

}

void PalSaber::Favourites::OnSelected(GlobalNamespace::BeatmapLevel* level) {
  PalSaber::Guard("Favourites selected", [&] { Selected(level); });
}

void PalSaber::Favourites::Install() { SealedFiles::Preload(File(), [] { if (loaded) Load(); }); }
