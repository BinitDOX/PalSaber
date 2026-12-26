#include "Config.hpp"

#include "beatsaber-hook/shared/config/config-utils.hpp"

#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"
#include "Core/SettingsFile.hpp"
#include "logging.hpp"

namespace {
PalSaber::SettingsFile::Store& Store() {
  static auto* s = new PalSaber::SettingsFile::Store;
  return *s;
}
}

void PluginConfig_t::Init(modloader::ModInfo const& info) const {
  std::string path = Configuration::getConfigFilePath(info);
  auto& s = Store();
  [[maybe_unused]] auto found = s.Load(path);
#define PALSABER_SETTING_WANT(name, type, key, def) s.Want<type>(key, type(def));
  PALSABER_SETTINGS(PALSABER_SETTING_WANT)
#undef PALSABER_SETTING_WANT
  s.Settle();
  found = s.WhatLoadFound();
}

PluginConfig_t& getPluginConfig() {
  static PluginConfig_t view{
#define PALSABER_SETTING_LINK(name, type, key, def) \
  {[]() -> type { return Store().Get<type>(key, type(def)); }, [](type const& v) { Store().Set<type>(key, v); }},
      PALSABER_SETTINGS(PALSABER_SETTING_LINK)
#undef PALSABER_SETTING_LINK
  };
  return view;
}
