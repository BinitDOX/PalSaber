#pragma once
#include "Npc/SaberPlay.hpp"
#include "Npc/SaberTricks.hpp"

namespace PalSaber {
SaberTricks::Env TrickEnv(SaberPlayer const& player, int color, float t, PlayerSpace lane = {}, bool onlyHers = false);
bool TrickRoom(int color, float t, float within);
}
