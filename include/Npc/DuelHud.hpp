#pragma once
#include <string>

#include "Utils/Math.hpp"

namespace PalSaber::DuelHud {
void Update();
void Hide();

constexpr float kResultFor = 14;
void ShowResult(float you, bool youFailed, float her, std::string const& verdict);
void HerRanOut(float at, bool failed);
void YouFailedAt(float soFar, float at);
void TickResult();
bool ResultShowing(M::V3* where = nullptr);
void HideResult();

std::string HerName();
}
