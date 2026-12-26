#pragma once
#include <string>

namespace PalSaber::Paths {
namespace detail {
inline constexpr char const* kGame = "/sdcard/ModData/com.beatgames.beatsaber/";
struct State {
  std::string data = std::string(kGame) + "Mods/PalSaber/";
  bool chosen = false, early = false;
};
inline State& Get() {
  static State s;
  return s;
}
}

inline std::string const& Data() {
  auto& s = detail::Get();
  if (!s.chosen) s.early = true;
  return s.data;
}
inline std::string const& Assets() {
  static std::string const s = std::string(detail::kGame) + "Mods/PalSaber/";
  return s;
}
inline std::string LoaderMods() { return std::string(detail::kGame) + "Modloader/mods/"; }
inline std::string OtherConfig(std::string const& mod) { return std::string(detail::kGame) + "Configs/" + mod + ".json"; }

}
