#pragma once
#include <functional>
#include <string>

#include "Updates/Pane.hpp"

namespace PalSaber::Updates {
void AtSetup();
bool StandsDown();
void Starting();
void Started();
void Tick(float dt);
void Paused(bool paused);

void AskReleases(std::function<void(Answer const&)> answer);
bool CanInstall();
Begin BeginInstall(Version const& version);
Progress GetProgress();
bool HadTrouble(Version const& version);

}
