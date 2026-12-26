#include "Core/PrivateLog.hpp"
#include "Core/Milestones.hpp"

#include <atomic>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <thread>

#include "Core/Journal.hpp"
#include "Core/Memory.hpp"
#include "logging.hpp"
#include "Core/JournalFile.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/Thread.hpp"

namespace PalSaber::Milestones {
namespace {
std::mutex m;
std::atomic<bool> ready{false}, started{false};
History past;
int liveTogether = 0, liveFc = 0;
int lastBeforeSongs = -1, lastBeforeFc = -1;
double lastSongAt = -1e9;
std::vector<std::string> doneNow;
struct Card {
  std::string text;
  double t = 0;
};
Card card;

long Today(double t) {
  std::time_t s = (std::time_t)t;
  std::tm l{};
  localtime_r(&s, &l);
  return DayNumber(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday);
}
std::vector<Milestone> ReachedNow() {
  if (!ready) return {};
  double now = (double)std::time(nullptr);
  History h = past;
  int64_t met = Memory::FirstMet();
  int before = Memory::SessionsBefore();
  bool earlier = met > 0 && h.first > 0 && met < h.first - 3600;
  if (Memory::FirstMetGuessed() && before > 2 * h.sessions + 2) earlier = true;
  if (met > 0 && (h.first <= 0 || met < h.first)) h.first = (double)met;
  if (earlier || (h.sessions <= 0 && before > 0)) h.togetherKnown = h.fcKnown = false;
  if (h.sessions <= 0 && before > 0) h.sessions = before;
  int days = h.first > 0 ? (int)(Today(now) - Today(h.first)) : 0;
  bool just = now - lastSongAt < 90;
  return Reached(h, days, h.together + liveTogether, h.fc + liveFc, just ? lastBeforeSongs : -1, just ? lastBeforeFc : -1);
}
}

void Install(std::string dir, std::function<std::string(std::string_view)> unseal) {
  if (started.exchange(true)) return;
  int64_t self = Journal::SessionId();
  Detached("Milestones read", [dir = std::move(dir), unseal = std::move(unseal), self] {
    try {
      std::map<int64_t, FromFiles> files;
      std::set<int64_t> whole;
      std::map<int64_t, bool> replay;
      Card newest;
      std::vector<std::string> names;
      std::error_code e;
      for (std::filesystem::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
        std::string n = it->path().filename().string();
        int id = 0;
        if (std::sscanf(n.c_str(), "journal_%d.jsonl", &id) == 1 && id > 0 && n.size() == 19) names.push_back(n);
      }
      std::sort(names.begin(), names.end());
      for (auto const& n : names) {
        std::vector<std::string> lines;
        if (Read r = JournalFile::Writer::ReadLinesWhole(dir + n, lines, true); r != Read::Ok && r != Read::Missing)
          return WARN("Milestones: {} {}: disabled this session", n, Why(r));
        for (auto& line : lines) {
          std::string plain = unseal ? unseal(line) : line;
          size_t k = plain.find("\"k\":\"");
          if (k == std::string::npos || k > 64) continue;
          bool start = plain.compare(k + 5, 14, "session_start\"") == 0, song = plain.compare(k + 5, 9, "song_end\"") == 0,
               mile = plain.compare(k + 5, 10, "milestone\"") == 0, songStart = plain.compare(k + 5, 11, "song_start\"") == 0;
          if (!start && !song && !mile && !songStart) continue;
          auto f = Memories::Parse(plain);
          int64_t s = (int64_t)f.Num("s");
          if (start) whole.insert(s);
          if (songStart) replay[s] = f.Bool("replay");
          if (song && whole.count(s) && !replay[s]) {
            std::string who = f.Str("who");
            bool played = f.Str("result") != "quit" && f.Num("length_s") > 0 && f.Num("wall_s") >= f.Num("length_s") / 3;
            bool together = played && (who == "together" || who == "duel");
            auto& x = files[s];
            x.together += together, x.fc += together && f.Bool("fc");
          }
          if (mile && f.Num("t") >= newest.t) newest = {f.Str("card"), f.Num("t")};
        }
      }
      for (auto const& s : whole) files.try_emplace(s);
      std::vector<Past> list;
      for (auto const& line : Journal::PastSessions())
        if (auto p = FromIndexLine(line, files); p && p->session != self) list.push_back(std::move(*p));
      if (Journal::PastUnreadable()) return WARN("Milestones: history incomplete: disabled this session");
      History h = Sum(list);
      {
        std::lock_guard l(m);
        past = std::move(h);
        if (newest.t > card.t) card = newest;
        ready = true;
      }
    } catch (std::exception const& e) {
      WARN("Milestones: {}", PrivateLog::Scrub(e.what()));
    }
  });
}

void SongEnded(std::string const& who, bool fc) {
  std::lock_guard l(m);
  bool together = who == "together" || who == "duel";
  if (!together) return;
  lastBeforeSongs = past.together + liveTogether, lastBeforeFc = fc ? past.fc + liveFc : -1;
  lastSongAt = (double)std::time(nullptr);
  liveTogether++, liveFc += fc;
}

bool Ready() { return ready; }

std::optional<Milestone> Due() {
  std::lock_guard l(m);
  auto all = ReachedNow();
  if (all.empty()) return std::nullopt;
  return all.front();
}

void Celebrated(Milestone const& x) {
  std::string note;
  int also = 0;
  {
    std::lock_guard l(m);
    for (auto const& y : ReachedNow()) {
      past.done.insert(y.key), doneNow.push_back(y.key);
      also += y.key != x.key;
    }
    past.done.insert(x.key);
    if (std::find(doneNow.begin(), doneNow.end(), x.key) == doneNow.end()) doneNow.push_back(x.key);
    for (auto const& d : doneNow) note += (note.empty() ? "" : ",") + d;
    card = {x.card, (double)std::time(nullptr)};
  }
  Journal::Note("milestones", note);
  Journal::Event("milestone", {Journal::F("key", x.key), Journal::F("n", x.n), Journal::F("card", x.card), Journal::F("also", also)});
  Journal::Flush();
}

bool CardNow(std::string& text) {
  std::lock_guard l(m);
  if (card.text.empty() || (double)std::time(nullptr) - card.t > 3 * 86400) return false;
  text = card.text;
  return true;
}

}
