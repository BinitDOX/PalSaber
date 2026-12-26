#pragma once
#include <string>

namespace PalSaber::Spectator {
bool Cheer(float strength, bool huge);
bool Trick(bool big);
bool Tense();
bool CloseCall();
bool Warning();
bool Update(float dt, bool dancingElsewhere = false);
}
