#pragma once
namespace PalSaber::ScoreGuard {
void InstallHooks();

void Interfere();
bool RunInterfered();
void HerRun(bool hers = true);
bool IsHerRun();

void SetCompanionPlaying(int color, bool playing);
bool CompanionPlaying(int color);
void SetSettling(int color, bool settling);
bool Settling(int color, float noteTime);
}
