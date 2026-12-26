#pragma once
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "Brain/Mood.hpp"
#include "Core/JournalSession.hpp"

namespace PalSaber::Journal {
void Install();
void Event(std::string_view kind, std::initializer_list<F> fields = {});
void OnFeel(int index, char const* name, float scale, float const moved[6], Mood const& after);
void MoodNow(std::string_view why, Mood const& m);
void Note(std::string const& key, std::string const& value);
void Flush();
std::vector<std::string> PastSessions();
bool PastUnreadable();
std::string Unseal(std::string_view line);
bool PastReady();
bool WaitPast(int ms);
bool NewDiaryNews();
void NewDiaryTold();
int64_t SessionId();
}
