#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "Core/JournalFile.hpp"
#include "Core/SealedStore.hpp"

namespace PalSaber::Seal {
enum class Mode { Ready, Locked, Plain };

void Start(std::string const& dir, std::string const& keyName = "palsaber_dk_");
Mode Wait(int ms = 8000);
bool Peek(Mode& m);

Loaded Load(std::string const& path);
bool Save(std::string const& path, std::string const& text, std::string* why = nullptr);
using Merge = std::function<std::string(std::string const& stored)>;
bool Update(std::string const& path, Merge merge);
constexpr size_t kHeld = 1u << 20;
bool Hold(std::string const& line);
std::vector<std::string> TakeHeld();
void WhenOpen(std::function<void()> f);
bool SetAside(std::string const& path, std::string* bad = nullptr);

JournalFile::Cipher LineCipher(std::string const& kind);
Got OpenLine(std::string const& kind, std::string_view stored, std::string& plain);
Store::Move MoveLines(std::string const& path, std::string const& kind);
bool Proven();
bool NewDiary();
bool NewDiaryDone();
bool OfferNewDiary();
void StartNewDiary();

void WithJava(std::function<void(Backend*)> const& body);
}
