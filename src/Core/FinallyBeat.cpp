#include "Core/PrivateLog.hpp"
#include "Core/FinallyBeat.hpp"
#include "Core/SongEndMoment.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#include "Core/Memories.hpp"
#include "logging.hpp"
#include "Core/JournalFile.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/Thread.hpp"

namespace PalSaber::FinallyBeat {
namespace {
std::mutex m;
Tally tally;
bool ready = false;
std::atomic<bool> started{false};
struct Live {
  std::string key, who, result;
  bool replay;
};
std::vector<Live> early;
std::optional<Moment> pending;
double tookAt = -1e9;

double Clock() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

void Install(std::string dir, int64_t self, std::string (*unseal)(std::string_view)) {
  if (started.exchange(true)) return;
  Detached("FinallyBeat read", [dir = std::move(dir), self, unseal] {
    Tally t;
    int songs = 0;
    try {
      std::vector<std::string> names;
      std::error_code e;
      for (std::filesystem::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
        std::string n = it->path().filename().string();
        int id = 0;
        if (std::sscanf(n.c_str(), "journal_%d.jsonl", &id) == 1 && id > 0 && n.size() == 19) names.push_back(n);
      }
      std::sort(names.begin(), names.end());
      struct Start {
        std::string key;
        bool replay = false, open = false, multiplayer = false;
        double speed = 1;
      };
      std::map<int64_t, Start> open;
      for (auto const& n : names) {
        std::vector<std::string> lines;
        if (Read r = JournalFile::Writer::ReadLinesWhole(dir + n, lines, true); r != Read::Ok && r != Read::Missing)
          return WARN("FinallyBeat: {} {}: disabled this session", n, Why(r));
        for (auto& line : lines) {
          std::string plain = unseal ? unseal(line) : line;
          size_t k = plain.find("\"k\":\"");
          if (k == std::string::npos || k > 64) continue;
          bool start = plain.compare(k + 5, 11, "song_start\"") == 0, end = plain.compare(k + 5, 9, "song_end\"") == 0;
          if (!start && !end) continue;
          auto f = Memories::Parse(plain);
          int64_t s = (int64_t)f.Num("s");
          if (s == self) continue;
          auto& o = open[s];
          if (start) {
            o = {Key(f.Str("level"), f.Str("characteristic"), (int)f.Num("diff", -1)), f.Bool("replay"), true, f.Bool("multiplayer"), f.Num("speed", 1)};
          } else if (o.open) {
            o.open = false;
            bool attempt = Attempt(f.Num("played_s"), f.Num("wall_s"), o.speed, o.multiplayer, f.Bool("campaign"), f.Bool("nofail"));
            t.Song(attempt ? o.key : "", f.Str("who"), f.Str("result"), o.replay), songs++;
          }
        }
      }
    } catch (std::exception const& e) {
      WARN("FinallyBeat: {}", PrivateLog::Scrub(e.what()));
    }
    std::lock_guard l(m);
    tally = std::move(t);
    for (auto const& s : early) tally.Song(s.key, s.who, s.result, s.replay);
    early.clear();
    ready = true;
    int waiting = 0;
    for (auto const& [k, v] : tally.maps) waiting += !v.cleared && v.fails >= kMinFails;
  });
}

std::optional<int> SongEnded(std::string const& key, std::string const& who, std::string const& result, bool replay) {
  std::lock_guard l(m);
  if (!ready) {
    early.push_back({key, who, result, replay});
    return std::nullopt;
  }
  return tally.Song(key, who, result, replay);
}

void Celebrate(Moment mo) {
  {
    std::lock_guard l(m);
    mo.at = Clock();
    pending = std::move(mo);
  }
  SongEndMoment::Want(SongEndMoment::Who::FinallyBeat);
}

std::optional<Moment> Pending() {
  std::lock_guard l(m);
  if (pending && Clock() - pending->at > 60) pending.reset();
  return pending;
}

void Took() {
  std::lock_guard l(m);
  pending.reset(), tookAt = Clock();
}

bool JustCelebrated() {
  std::lock_guard l(m);
  return pending || Clock() - tookAt < 30;
}

}
