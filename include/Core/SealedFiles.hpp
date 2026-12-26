#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Core/SealedStore.hpp"

namespace PalSaber::SealedFiles {

void Start(std::string const& dir, std::string const& keyName, bool testFolder);
bool Plain();
bool SealedFolder();
void WhenOpen(std::function<void()> f);
void Preload(std::string const& path, std::function<void()> retake = {});
void RunPending();
bool Take(std::string const& path, Seal::Loaded& out, int* gen = nullptr);
void Write(std::string const& path, std::string text);
bool Update(std::string const& path, std::function<std::string(std::string const&)> merge);
void SetAside(std::string const& path);
int Generation(std::string const& path);
std::vector<std::string> Wanted();
bool Started();
bool Flush(int ms);
}
