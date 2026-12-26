#pragma once
#include <string>

namespace modloader {
struct ModInfo;
}

#define PALSABER_SETTINGS(X) \
  X(Enabled, bool, "Enabled", true) \
  X(InSong, bool, "Show while playing", true) \
  X(Character, std::string, "Character", "mikudotv3") \
  X(DisableSubmissionOnInterference, bool, "Disable score submission when it interferes", true) \
  X(TakesPhotos, bool, "Takes photos", true) \
  X(VoiceSounds, bool, "Voice sounds", true) \
  X(FestiveOutfits, bool, "Festive outfits", true) \
  X(TreeLights, int, "Christmas tree lights", 0) \
  X(VoiceVolume, float, "Voice volume", 0.5f) \
  X(ShowTips, bool, "Show tips", true) \
  X(AutoUpdate, bool, "Update automatically", true) \

namespace PalSaber::ConfigDetail {
template <class T>
struct Setting {
  T (*get)();
  void (*set)(T const&);
  T GetValue() const { return get(); }
  void SetValue(T const& value) const { set(value); }
};
}

struct PluginConfig_t {
#define PALSABER_SETTING_VIEW(name, type, key, def) ::PalSaber::ConfigDetail::Setting<type> name;
  PALSABER_SETTINGS(PALSABER_SETTING_VIEW)
#undef PALSABER_SETTING_VIEW
  void Init(modloader::ModInfo const& info) const;
};
PluginConfig_t& getPluginConfig();

namespace PalSaber {
inline constexpr float kChaos = 0.35f;
}
