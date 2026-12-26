#pragma once

namespace PalSaber::HandHaptics {
constexpr float kGrabRange = 0.25f;

void Update(float const nearDist[2], float const nearHead[2], int holding, float tug, bool pat = false, float level = 0);
void Accent(int controller);
void Release(int controller, bool yanked);
void Clap(int controller, float strength);
void Tap(int controller, bool firm);
void Squeeze(int controller, float strength);
void StopAll();
}
