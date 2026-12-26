#include "Core/Paths.hpp"

#include "logging.hpp"

namespace PalSaber::Paths {
void Choose(std::string const& realSettings, std::string const& freshSettings) {
  auto& s = detail::Get();
  if (s.chosen) return;
  s.chosen = true;
}
}
