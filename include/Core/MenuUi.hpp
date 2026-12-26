#pragma once
#include <string>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::MenuUi {
enum class Screen { Left, Main, Right, Top, Bottom, Count };
char const* Name(Screen s);

struct ScreenView {
  Screen screen = Screen::Main;
  std::string what;
  M::V3 center{0, 1.4f, 3};
  float yawMin = 0, yawMax = 0, distance = 3;
};

struct Target {
  Screen screen = Screen::Main;
  std::string what;
  M::V3 center{0, 1.4f, 3};
  std::vector<M::V3> glances;
  bool list = false;
  bool fresh = false;
  bool firstTime = false;
  ScreenView view;
};

void InstallHooks();

int NewViewCount();
float SinceNewView();
bool NewViewFirstTime();

bool PlayerView(M::V3& head, M::V3& forward);

std::vector<ScreenView> Screens(M::V3 head);
bool ScreenInUse(std::vector<ScreenView> const& screens, M::V3 head, M::V3 forward, ScreenView& out);

bool PickTarget(std::string const& want, M::V3 head, Target& out);
bool StillShown(Target const& t);
bool RefreshGlances(Target& t);

bool StandSpot(Target const& t, M::V3 head, M::V3 forward, M::V3 from, M::V3& pos, float& yawDeg);
bool RestSpot(M::V3 from, M::V3 head, M::V3 forward, Target const* t, M::V3& pos, float& yawDeg);
bool Blocking(M::V3 pos, M::V3 head, M::V3 forward);
bool Covering(M::V3 pos, M::V3 head);

}
