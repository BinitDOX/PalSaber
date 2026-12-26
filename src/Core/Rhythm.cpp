#include "Core/PrivateLog.hpp"
#include "Core/Rhythm.hpp"

#include <atomic>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <thread>

#include "Core/Context.hpp"
#include "Core/Journal.hpp"
#include "Utils/Thread.hpp"
#include "logging.hpp"

namespace PalSaber::Rhythm {
namespace {
std::atomic<bool> ready{false};
std::atomic<double> bedtime{-1}, firstStart{-1};
std::atomic<int> days{0};
std::atomic<bool> firstToday{false};
bool told = false;
float eveningClock = 0;
float eveningDue = 0;

double LocalOffset(double epoch) {
  std::time_t t = (std::time_t)epoch;
  std::tm local{};
  localtime_r(&t, &local);
  return (double)local.tm_gmtoff;
}
}

void Install() {
  int64_t current = Journal::SessionId();
  Detached("Rhythm: reading the sessions", [current] {
    if (!Journal::WaitPast(15000)) return;
    std::vector<Session> sessions;
    std::vector<double> seen;
    for (auto const& line : Journal::PastSessions()) {
      double start, last, id;
      if (!ParseIndexLine(line, start, last, id) || (int64_t)id == current) continue;
      if (std::find(seen.begin(), seen.end(), id) != seen.end()) continue;
      seen.push_back(id);
      double off = LocalOffset(start);
      sessions.push_back(FromLocal(start + off, last + off));
    }
    if (Journal::PastUnreadable()) return;
    double now = (double)std::time(nullptr), off = LocalOffset(now);
    int today = FromLocal(now + off, now + off).day;
    Habits h = Learn(sessions, today);
    bool first = std::none_of(sessions.begin(), sessions.end(), [&](Session const& s) { return s.day == today; });
    bedtime = h.bedtime, firstStart = h.firstStart, days = h.days, firstToday = first;
    ready = true;
  });
}

bool Ready() { return ready; }
float NightNow(float hour) { return Night(hour, ready ? bedtime.load() : -1); }
float EveningNow(float hour) { return Evening(hour, ready ? bedtime.load() : -1); }

bool MorningNow() {
  if (!ready) return false;
  std::time_t t = std::time(nullptr);
  std::tm local{};
  localtime_r(&t, &local);
  return GoodMorning(firstToday, local.tm_hour + local.tm_min / 60.0, firstStart);
}

bool TakeEvening(float& amount) {
  if (eveningDue <= 0) return false;
  amount = eveningDue, eveningDue = 0;
  return true;
}

void Tick(float dt) {
  if (ready && !told) {
    told = true;
    Journal::Event("rhythm", {Journal::F("days", days.load()), Journal::F("bedtime_h", bedtime.load()), Journal::F("first_h", firstStart.load()),
                              Journal::F("first_today", firstToday.load())});
  }
  if ((eveningClock += dt) < 600) return;
  eveningClock = 0;
  if (Context::Current() != GameContext::Menu) return;
  std::time_t t = std::time(nullptr);
  std::tm local{};
  localtime_r(&t, &local);
  float e = EveningNow(local.tm_hour + local.tm_min / 60.0f);
  if (e > 0.05f) eveningDue = e;
}

}
