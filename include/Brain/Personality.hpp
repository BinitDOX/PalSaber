#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Brain/Mood.hpp"

namespace PalSaber {
struct PersonalityPreset {
  char const* id;
  char const* displayName;
  char const* description;
  Personality mood;
  std::vector<std::pair<std::string, float>> weights;
  float waveBack = 1;
  float patJoy = 1;
  float shyness = 0;
  float reactToPlay = 1;
  float wantsToPlay = 1;
  float pranks = 1;

  float Weight(std::string_view intentionId) const;
};

std::vector<PersonalityPreset> const& PersonalityPresets();
PersonalityPreset const& PersonalityById(std::string const& id);
PersonalityPreset const& PersonalityByDisplayName(std::string const& name);
PersonalityPreset const& CurrentPersonality();

float SettledAffection(int sessions);
}
