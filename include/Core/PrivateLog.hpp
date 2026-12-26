#pragma once
#include <string>
#include <string_view>

namespace PalSaber::PrivateLog {
bool Full();
std::string Song(std::string_view titleOrId);
std::string Num(float v);
std::string Secs(double s);
std::string Count(long long n);
std::string Scrub(std::string text);
std::string Tag(std::string_view text, unsigned long long salt);
std::string ScrubAlways(std::string text);
}
