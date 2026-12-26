#pragma once
#include <string>
#include <string_view>

#include "Updates/Fetch.hpp"
#include "logging.hpp"

namespace PalSaber::Updates::Where {
inline constexpr std::string_view kRepo = "https://github.com/BinitDOX/PalSaber";
inline constexpr std::string_view kPublicKey = "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEMXyGVUHaks7rIHsXqsp5TlKtktHPoo4N5pfzD9SP0ZHUc1JHlbLCbYY2YwjYWZ+glwoVdCuNFHDBvuX/057QRw==";
inline constexpr bool kAsks = true;
inline constexpr std::string_view kPlainHttp = "";
inline bool PlainRequest(std::string const&, Sink const&, Reply&, std::string& why) { return why = "not https", false; }
inline void Tell(std::string const& s) { }
}
