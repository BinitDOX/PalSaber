#pragma once
#include <functional>
#include <string>
#include <vector>

namespace PalSaber {
enum class GameContext { Unknown, Menu, Song, Multiplayer };

const char* ToString(GameContext c);

class Context {
 public:
  using Listener = std::function<void(GameContext previous, GameContext current)>;

  static GameContext Current();
  static void Subscribe(Listener listener);
  static void InstallHooks();
  static void Poll(float dt);
  static void Set(GameContext c, bool notifyEvenIfSame = false);

 private:
  static void OnSceneChanged(std::string const& sceneName);
};
}
