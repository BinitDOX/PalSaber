#pragma once
#include <string>
#include <string_view>

#include "Updates/Fetch.hpp"

namespace PalSaber::Updates {
bool HttpsRequest(std::string const& url, Sink const& sink, Reply& reply, std::string& why);
bool SignedBy(std::string_view key, std::string const& text, std::string const& signature);
}
