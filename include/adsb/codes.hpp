#pragma once

#include <optional>
#include <string>

namespace adsb {

/// Altitude in feet from a 13-bit AC field (C1 A1 C2 A2 C4 A4 M B1 Q B2 D2 B4 D4).
/// Q = 1 selects 25 ft steps, Q = 0 the 100 ft Gillham (Gray) code. Returns nullopt for
/// "not available", unassigned Gillham patterns and the metric (M = 1) form.
[[nodiscard]] std::optional<int> decodeAltitude13(unsigned code);

/// Altitude in feet from the 12-bit field of an airborne position (the AC field without M).
[[nodiscard]] std::optional<int> decodeAltitude12(unsigned code);

/// Four-digit octal squawk from a 13-bit ID field (C1 A1 C2 A2 C4 A4 X B1 D1 B2 D2 B4 D4).
[[nodiscard]] std::string decodeSquawk(unsigned code);

}  // namespace adsb
