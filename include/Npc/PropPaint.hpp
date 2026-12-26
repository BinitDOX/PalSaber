#pragma once
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Material.hpp"

namespace PalSaber::PropPaint {
UnityEngine::Material* Make(UnityEngine::Color c, float glow = 0);
}
