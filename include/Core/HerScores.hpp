#pragma once
#include "Core/HerScoresBook.hpp"

namespace PalSaber::HerScores {
void Init();
void Update(float dt);
void Record(Run const& run);
bool ForThisSong(Entry& out);
char const* Remark();
}
