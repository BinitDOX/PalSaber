#pragma once
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Image.hpp"

namespace PalSaber::UI::SoftPanel {
struct Style {
  UnityEngine::Color fill{0.12f, 0.12f, 0.17f, 1}, edge{0.50f, 0.52f, 0.62f, 1};
  float radius = 1.9f, edgeW = 0.35f;
};
UnityEngine::UI::Image* Panel(UnityEngine::Transform* parent, Style const& s, char const* name = "SoftPanel");
void Fit(UnityEngine::UI::Image* panel, Style const& s);
UnityEngine::UI::Image* Tail(UnityEngine::Transform* parent, Style const& s, float w, float h, char const* name = "SoftTail");
UnityEngine::UI::Image* Flat(UnityEngine::Transform* parent, UnityEngine::Color c, char const* name = "SoftFlat");
void SetFlat(UnityEngine::UI::Image* flat, UnityEngine::Color c);
}
