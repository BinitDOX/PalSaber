#include "Core/PrivateLog.hpp"
#include "Core/Memories.hpp"

#include <atomic>
#include <cctype>
#include <mutex>
#include <thread>

#include "Core/Journal.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"
#include "Utils/Thread.hpp"

namespace PalSaber::Memories {
namespace {
std::mutex m;
Ring ring;
std::vector<std::string> said;
std::atomic<bool> shown{false}, started{false};
std::atomic<int64_t> current{0};
std::string hudText;
uint64_t hudVersion = ~0ull;
long hudMinute = -1;

std::tm Local(double t) {
  std::time_t s = (std::time_t)t;
  std::tm out{};
  localtime_r(&s, &out);
  return out;
}
std::vector<std::string> Lines(size_t n) {
  std::vector<std::string> out;
  double now = (double)std::time(nullptr);
  std::tm nowTm = Local(now);
  for (size_t i = ring.items.size(); i-- > 0 && out.size() < n;) {
    auto const& x = ring.items[i];
    out.push_back(When(Local(x.t), nowTm, now - x.t) + "  " + x.text);
  }
  return out;
}
}

void Install(std::string dir, int64_t session, std::function<std::string(std::string_view)> unseal) {
  if (started.exchange(true)) return;
  current = session;
  Detached("Memories read", [dir = std::move(dir), session, unseal = std::move(unseal)] {
    try {
      std::vector<std::string> before;
      auto past = ReadPast(dir, session, unseal, 2, &before);
      size_t n = past.size();
      {
        std::lock_guard l(m);
        ring.Merge(std::move(past));
        said.insert(said.end(), before.begin(), before.end());
      }
    } catch (std::exception const& e) {
      WARN("Memories: {}", PrivateLog::Scrub(e.what()));
    }
  });
}

void Add(std::string_view record) {
  auto x = FromRecord(record);
  if (!x) {
    if (auto k = RemarkKey(record); !k.empty()) {
      std::lock_guard l(m);
      said.push_back(std::move(k));
    }
    return;
  }
  std::lock_guard l(m);
  ring.Add(std::move(*x));
}

std::vector<std::string> Recent(size_t n) {
  std::lock_guard l(m);
  return Lines(n);
}

std::vector<Remark> RemarksNow() {
  std::lock_guard l(m);
  return Remarks(ring.items, (double)std::time(nullptr), said, Local, current.load());
}
void Said(Remark const& r) {
  {
    std::lock_guard l(m);
    said.push_back(r.key);
  }
  Journal::Event("remark", {Journal::F("key", r.key), Journal::F("tone", r.tone == Tone::Tease ? "tease" : r.tone == Tone::Proud ? "proud" : "warm")});
}

void Show(bool on) { shown = on; }
bool Shown() { return shown; }

std::string Hud() {
  if (!shown) return {};
  std::lock_guard l(m);
  long minute = (long)(std::time(nullptr) / 60);
  if (ring.version != hudVersion || minute != hudMinute) {
    hudVersion = ring.version, hudMinute = minute;
    hudText = "\n<size=70%><b>Memories:</b>";
    auto lines = Lines(6);
    if (lines.empty()) hudText += "\n(none)";
    for (auto s : lines) {
      if (s.size() > 72) s = SongName::Cut(s, 69) + "...";
      hudText += "\n<noparse>" + SongName::NoTags(s) + "</noparse>";
    }
    hudText += "</size>";
  }
  return hudText;
}
}
