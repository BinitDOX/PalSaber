#pragma once
#include "Npc/Body.hpp"

namespace PalSaber::FullBow {
enum class Style { Bow, Deep, Curtsy };
void Start(float degrees, float hold, Style style = Style::Bow);
void StartFinish(float bowDegrees, float curtsyDegrees, float hold, float curtsyChance);
bool LastWasCurtsy();
void Stop();
void Release();
bool Active();
void LateUpdate(Body& body, bool handsBusy, float dt);
}
