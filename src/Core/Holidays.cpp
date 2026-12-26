#include "Core/PrivateLog.hpp"
#include "Core/Holidays.hpp"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#include "Config.hpp"
#include "Core/Journal.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Content.hpp"
#include "Core/Memories.hpp"
#include "logging.hpp"
#include "Utils/Thread.hpp"

namespace PalSaber::Holidays {
namespace {
std::mutex m;
std::atomic<bool> ready{false}, started{false};
std::vector<std::string> done;
std::vector<std::string> doneNow;
float tickTimer = 0;
std::string wokeFor;

std::tm LocalNow() {
  std::time_t s = std::time(nullptr);
  std::tm l{};
  localtime_r(&s, &l);
  return l;
}
std::string Who() { return Content::DisplayName(getPluginConfig().Character.GetValue()); }
bool Done(std::string const& key) { return std::find(done.begin(), done.end(), key) != done.end(); }
}

void Install() {
  if (started.exchange(true)) return;
  int64_t self = Journal::SessionId();
  Detached("Holidays read", [self] {
    try {
      std::vector<std::string> keys;
      for (auto const& line : Journal::PastSessions()) {
        auto f = Memories::Parse(line);
        if ((int64_t)f.Num("session") == self) continue;
        for (auto& k : Keys(f.Str("holidays"))) keys.push_back(std::move(k));
      }
      if (Journal::PastUnreadable()) return WARN("Holidays: history incomplete: disabled this session");
      {
        std::lock_guard l(m);
        done.insert(done.end(), keys.begin(), keys.end());
        ready = true;
      }
    } catch (std::exception const& e) {
      WARN("Holidays: {}", PrivateLog::Scrub(e.what()));
    }
  });
}

bool Ready() { return ready; }

std::optional<Holiday> Due() {
  std::lock_guard l(m);
  if (!ready) return std::nullopt;
  auto h = Today(LocalNow(), Who());
  if (!h || Done(h->key)) return std::nullopt;
  return h;
}

void Tick(float dt) {
  if ((tickTimer -= dt) > 0) return;
  tickTimer = 1;
  auto h = Due();
  if (!h || h->kind != Kind::Countdown || h->key == wokeFor) return;
  wokeFor = h->key;
  if (auto c = Companion::Instance()) c->WakeBrain();
}

void Said(Holiday const& h) {
  std::string note;
  {
    std::lock_guard l(m);
    done.push_back(h.key), doneNow.push_back(h.key);
    for (auto const& k : doneNow) note += (note.empty() ? "" : ",") + k;
  }
  Journal::Note("holidays", note);
  Journal::Event("holiday", {Journal::F("key", h.key)});
  Journal::Flush();
}

}
