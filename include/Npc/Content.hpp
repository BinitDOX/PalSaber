#pragma once
#include <functional>
#include <string>
#include <vector>

#include "UnityEngine/GameObject.hpp"

namespace PalSaber::Content {
std::vector<std::string> Characters();
UnityEngine::GameObject* Character(std::string const& name);
UnityEngine::GameObject* Prop(std::string const& name);
std::string DisplayName(std::string const& name);
std::string NameForDisplay(std::string const& display);

void Preload();
bool Ready();
void WhenReady(std::function<void()> then);
}
