#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace PalSaber::Rhythm {
constexpr int kMinDays = 5;
constexpr int kDays = 30;
constexpr double kDayStart = 5.0;

struct Session {
  int day = 0;
  double startH = 0, endH = 0;
};
inline Session FromLocal(double localStart, double localEnd) {
  Session s;
  double d = std::floor((localStart - kDayStart * 3600) / 86400);
  s.day = (int)d;
  double base = d * 86400;
  s.startH = (localStart - base) / 3600, s.endH = std::max(s.startH, (localEnd - base) / 3600);
  return s;
}

struct Habits {
  int days = 0;
  double bedtime = -1;
  double firstStart = -1;
};
inline double Median(std::vector<double> v) {
  if (v.empty()) return -1;
  std::sort(v.begin(), v.end());
  size_t n = v.size();
  return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}
inline Habits Learn(std::vector<Session> const& sessions, int today) {
  struct Day {
    double first = 1e9, last = -1e9;
  };
  std::vector<std::pair<int, Day>> days;
  for (auto const& s : sessions) {
    if (s.day > today || s.day <= today - kDays || s.endH - s.startH > 20) continue;
    auto it = std::find_if(days.begin(), days.end(), [&](auto const& d) { return d.first == s.day; });
    if (it == days.end()) days.push_back({s.day, Day{}}), it = days.end() - 1;
    it->second.first = std::min(it->second.first, s.startH), it->second.last = std::max(it->second.last, s.endH);
  }
  Habits h;
  h.days = (int)days.size();
  if (h.days < kMinDays) return h;
  std::vector<double> ends, firsts;
  for (auto const& [d, v] : days)
    if (d != today) ends.push_back(v.last), firsts.push_back(v.first);
  if ((int)ends.size() < kMinDays - 1) return h;
  h.bedtime = Median(ends), h.firstStart = Median(firsts);
  return h;
}

inline double NightClock(double hour) { return hour < 12 ? hour + 24 : hour; }
inline float Night(double hour, double bedtime) {
  double e = NightClock(hour);
  double start = 24;
  if (bedtime > 0) start = std::clamp(bedtime - 0.75, 23.0, 27.5);
  double full = start + 0.5;
  if (e >= 30 || e < start) return 0;
  if (e > 29.5) return (float)((30 - e) / 0.5);
  if (e < full) return (float)((e - start) / (full - start));
  return 1;
}
inline float Evening(double hour, double bedtime) {
  double b = bedtime > 0 ? bedtime : 24.5;
  double e = NightClock(hour), from = std::max(17.0, b - 3.5), to = b - 1.0;
  if (e <= from || e >= to) return 0;
  double k = std::min({1.0, (e - from) / 0.75, (to - e) / 0.75});
  return (float)std::max(0.0, k);
}
inline bool GoodMorning(bool firstToday, double hour, double firstStart) {
  if (!firstToday || hour < kDayStart) return false;
  if (hour < 12) return true;
  return firstStart > 0 && firstStart < 15 && hour >= firstStart - 0.5 && hour < firstStart + 3;
}

inline bool ParseIndexLine(std::string const& line, double& start, double& last, double& id) {
  auto num = [&](char const* key, double& out) {
    size_t at = line.find(key);
    if (at == std::string::npos) return false;
    char const* p = line.c_str() + at + std::char_traits<char>::length(key);
    char* stop = nullptr;
    out = std::strtod(p, &stop);
    return stop != p && std::isfinite(out);
  };
  return num("\"session\":", id) && num("\"start\":", start) && num("\"last\":", last) && start > 1e9 && last >= start;
}

void Install();
float NightNow(float hour);
float EveningNow(float hour);
bool MorningNow();
void Tick(float dt);
bool Ready();
bool TakeEvening(float& amount);
}
