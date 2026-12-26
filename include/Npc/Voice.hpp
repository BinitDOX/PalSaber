#pragma once
#include <string>

#include "Npc/VoiceLines.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Voice {
void SetCharacter(std::string const& model);
bool Play(Sound s);
bool Has(Sound s);
bool Busy();
float Into(Sound s);
int Words(Sound s, float* starts, int most);
void Cut(Sound s);
enum class Moment { None, Some, Milestone, Huge };
void Cheer(Moment m);
void FromLine(std::string const& line);
void OnWords(void (*fn)(char const* words));
bool PlayForLine(Sound s);
enum class Place { Menu, Map };
void Tick(UnityEngine::Transform* owner, M::V3 mouth, Place place);
void Stop();
}
