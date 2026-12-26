#pragma once
#include "Utils/Math.hpp"

namespace PalSaber::SoftSounds {
void Preload();
void RecordStart(M::V3 at);
void RecordStop(M::V3 at);
void Chime(M::V3 at);
void Jingle(M::V3 at, float strength, float pitch);
void Tick(M::V3 at);
}
