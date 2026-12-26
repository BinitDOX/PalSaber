#pragma once
#include "Utils/Math.hpp"

namespace PalSaber::MusicNotes {
void Preload();
void Colour(float const (&rgb)[3]);
void Emit(bool small);
void Clear();
void LateUpdate(M::V3 head, M::V3 player, bool inMap, float dt);
}
