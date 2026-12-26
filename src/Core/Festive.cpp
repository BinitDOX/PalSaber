#include "Core/Festive.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>

#include "Config.hpp"

namespace PalSaber::Festive {
namespace {
std::vector<Festival> const& Table() {
  static std::vector<Festival> const table = {
      {"christmas", {1, 12}, {31, 12}, {{"santahat", "WearHead"}, {"scarf", "WearNeck"}}, {"tree"}},
  };
  return table;
}

std::string forced = "auto";

Festival const* Find(std::string const& id) {
  for (auto& f : Table())
    if (id == f.id) return &f;
  return nullptr;
}

bool Allowed(bool setting) { return setting || forced != "auto"; }
}

Festival const* Theme() {
  if (forced != "auto") return Find(forced);
  static Festival const* on = nullptr;
  static std::chrono::steady_clock::time_point looked{};
  auto tick = std::chrono::steady_clock::now();
  if (looked.time_since_epoch().count() != 0 && tick - looked < std::chrono::seconds(1)) return on;
  looked = tick, on = nullptr;
  std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  for (auto& f : Table())
    if (!on && Within({local.tm_mday, local.tm_mon + 1}, f.from, f.to)) on = &f;
  return on;
}

bool Within(Day d, Day from, Day to) {
  auto n = [](Day x) { return x.month * 100 + x.day; };
  return n(from) <= n(to) ? n(d) >= n(from) && n(d) <= n(to) : n(d) >= n(from) || n(d) <= n(to);
}

Festival const* Current() { return Allowed(getPluginConfig().FestiveOutfits.GetValue()) ? Theme() : nullptr; }

bool Decorated(char const* decoration, bool setting) {
  auto f = Allowed(setting) ? Theme() : nullptr;
  return f && std::find(f->decorations.begin(), f->decorations.end(), decoration) != f->decorations.end();
}

}
