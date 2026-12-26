#include "Core/Context.hpp"

#include <deque>

#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "Core/LevelPicker.hpp"
#include "UnityEngine/SceneManagement/Scene.hpp"
#include "UnityEngine/SceneManagement/SceneManager.hpp"
#include "Utils/Guard.hpp"
#include "logging.hpp"
#include "main.hpp"

namespace PalSaber {
namespace {
GameContext current = GameContext::Unknown;
std::string lastScene;
float pollTimer = 0;
std::deque<Context::Listener>& Listeners() {
  static std::deque<Context::Listener> l;
  return l;
}
}

const char* ToString(GameContext c) {
  switch (c) {
    case GameContext::Menu: return "Menu";
    case GameContext::Song: return "Song";
    case GameContext::Multiplayer: return "Multiplayer";
    default: return "Unknown";
  }
}

GameContext Context::Current() { return current; }

void Context::Subscribe(Listener listener) { Listeners().push_back(std::move(listener)); }

void Context::Set(GameContext c, bool notifyEvenIfSame) {
  if (c == current && !notifyEvenIfSame) return;
  auto prev = current;
  current = c;
  if (prev != c) ((void)0);
  auto& ls = Listeners();
  size_t n = ls.size();
  for (size_t i = 0; i < n; i++) Guard("Context listener", [&] { ls[i](prev, c); });
}

void Context::OnSceneChanged(std::string const& name) {
  if (name == "MainMenu") Set(GameContext::Menu);
  else if (name == "GameCore") Set(GameContext::Song);
  else Set(GameContext::Unknown);
}

void Context::Poll(float dt) {
  pollTimer -= dt;
  if (pollTimer > 0) return;
  pollTimer = 0.25f;
  auto scene = UnityEngine::SceneManagement::SceneManager::GetActiveScene();
  if (!scene.IsValid()) return;
  std::string name = scene.get_name();
  if (name == lastScene) return;
  lastScene = name;
  OnSceneChanged(name);
}
}

namespace {
bool wasMainMenu = false;
void WatchMainMenu() {
  PalSaber::Guard("Context main menu watch", [] {
    auto scene = UnityEngine::SceneManagement::SceneManager::GetActiveScene();
    bool now = scene.IsValid() && scene.get_name() == "MainMenu" && PalSaber::LevelPicker::InMainMenu();
    if (now && !wasMainMenu) PalSaber::Context::Set(PalSaber::GameContext::Menu, true);
    wasMainMenu = now;
  });
  BSML::MainThreadScheduler::ScheduleAfterTime(0.25f, WatchMainMenu);
}
}

void PalSaber::Context::InstallHooks() { BSML::MainThreadScheduler::ScheduleAfterTime(0.5f, WatchMainMenu); }
