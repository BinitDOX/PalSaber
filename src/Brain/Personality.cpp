#include "Brain/Personality.hpp"

#include <algorithm>
#include <cmath>

#include "Config.hpp"
#include "Core/Characters.hpp"

namespace PalSaber {
namespace {
std::vector<PersonalityPreset> const kPresets = {
    {
        .id = "easygoing",
        .displayName = "Easygoing",
        .description = "Balanced: friendly, curious, occasionally playful",
        .mood = Personality{0.6f, 0.45f, 0.7f, 0.35f, 0.6f, 1.0f},
        .weights = {},
    },
    {
        .id = "shy",
        .displayName = "Shy",
        .description = "Shy: stays seated, uses the phone, blushes when patted, rarely plays pranks",
        .mood = Personality{0.55f, 0.35f, 0.65f, 0.15f, 0.35f, 1.2f, 0.5f, {{Feel::Offended, 1.5f}, {Feel::StaredAt, 0.6f}}},
        .weights = {{"dance", 0.3f}, {"lively", 0.8f}, {"celebrate", 0.7f}, {"console", 0.8f},
                    {"wander", 0.8f}, {"move-chair", 0.5f}, {"sit-idle", 1.3f}, {"phone", 1.4f},
                    {"read-screens", 1.3f}, {"annoy", 0.3f}, {"walk-past", 0.4f}, {"steal-saber", 0.3f},
                    {"pick-song", 0.5f}, {"stare-shy", 1.8f}, {"come-here", 0.8f}, {"stare-what", 0.5f}, {"stare-playful", 0.4f},
                    {"explore-menu", 0.7f}, {"pom-poms", 0.6f}, {"play-catch", 0.6f}, {"ask-saber", 0.9f}},
        .waveBack = 0.6f,
        .patJoy = 1.2f,
        .shyness = 0.8f,
        .reactToPlay = 0.7f,
        .wantsToPlay = 0.8f,
        .pranks = 0.4f,
    },
    {
        .id = "cheerful",
        .displayName = "Cheerful",
        .description = "Energetic: dances, cheers, always waves back",
        .mood = Personality{0.75f, 0.7f, 0.85f, 0.35f, 0.85f, 1.1f, 0.5f, {{Feel::SongEffort, 0.8f}, {Feel::HighFive, 1.3f}}},
        .weights = {{"dance", 1.8f}, {"lively", 1.25f}, {"celebrate", 1.8f}, {"console", 1.3f}, {"watch", 1.2f},
                    {"yawn", 0.4f}, {"nap", 0.5f}, {"sit-idle", 0.7f}, {"phone", 0.6f}, {"stare-playful", 1.5f}, {"come-here", 1.3f}, {"stare-shy", 0.7f},
                    {"explore-menu", 1.3f}, {"pom-poms", 1.5f}, {"play-catch", 1.4f}, {"ask-saber", 1.4f}},
        .waveBack = 1.3f,
        .patJoy = 1.2f,
        .shyness = 0.1f,
        .reactToPlay = 1.5f,
        .wantsToPlay = 1.2f,
        .pranks = 1.0f,
    },
    {
        .id = "gremlin",
        .displayName = "Gremlin",
        .description = "Mischievous: moves furniture, takes sabers, picks songs",
        .mood = Personality{0.6f, 0.6f, 0.8f, 0.8f, 0.6f, 1.0f, 0.5f, {{Feel::PulledFree, 0.5f}, {Feel::SongPickFight, 0.5f}}},
        .weights = {{"nap", 0.7f}, {"move-chair", 2.0f}, {"annoy", 2.0f}, {"walk-past", 2.0f}, {"steal-saber", 2.0f},
                    {"pick-song", 1.6f}, {"wander", 1.3f}, {"console", 0.5f}, {"celebrate", 0.8f},
                    {"read-screens", 0.7f}, {"stare-playful", 2.0f}, {"come-here", 0.7f}, {"stare-what", 1.5f}, {"stare-shy", 0.5f},
                    {"explore-menu", 1.2f}, {"play-catch", 1.3f}, {"ask-saber", 0.4f}},
        .waveBack = 0.8f,
        .patJoy = 0.9f,
        .shyness = 0.0f,
        .reactToPlay = 1.1f,
        .wantsToPlay = 1.3f,
        .pranks = 2.0f,
    },
    {
        .id = "sleepy",
        .displayName = "Sleepy",
        .description = "Calm and sleepy: yawns, lounges, cheers softly",
        .mood = Personality{0.6f, 0.25f, 0.4f, 0.2f, 0.5f, 0.7f, 0.5f, {{Feel::SongEffort, 1.3f}}},
        .weights = {{"yawn", 2.0f}, {"nap", 2.5f}, {"sit-idle", 1.6f}, {"phone", 1.3f}, {"dance", 0.3f}, {"lively", 0.7f},
                    {"wander", 0.6f}, {"move-chair", 0.6f}, {"celebrate", 0.7f}, {"reposition", 0.7f},
                    {"explore-menu", 0.5f}, {"play-catch", 0.5f},
                    {"stare-tilt", 1.4f}, {"pom-poms", 0.6f}, {"come-here", 0.7f}, {"stare-playful", 0.6f}, {"ask-saber", 0.7f}},
        .waveBack = 0.8f,
        .patJoy = 1.0f,
        .shyness = 0.2f,
        .reactToPlay = 0.6f,
        .wantsToPlay = 0.6f,
        .pranks = 0.5f,
    },
};
}

float PersonalityPreset::Weight(std::string_view intentionId) const {
  for (auto& [id, w] : weights)
    if (id == intentionId) return w;
  return 1.0f;
}

std::vector<PersonalityPreset> const& PersonalityPresets() { return kPresets; }

PersonalityPreset const& PersonalityById(std::string const& id) {
  for (auto& p : kPresets)
    if (id == p.id) return p;
  return kPresets.front();
}

PersonalityPreset const& PersonalityByDisplayName(std::string const& name) {
  for (auto& p : kPresets)
    if (name == p.displayName) return p;
  return kPresets.front();
}

PersonalityPreset const& CurrentPersonality() { return PersonalityById(Characters::For(getPluginConfig().Character.GetValue()).personality); }

float SettledAffection(int sessions) {
  float s = static_cast<float>(std::max(sessions, 1) - 1);
  return 0.42f + 0.28f * (1.0f - std::exp(-s / 15.0f));
}
}
