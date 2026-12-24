#pragma once

#include <cstdint>
#include <unordered_map>

#include "adsb/crc.hpp"

namespace adsb {

/// Decides whether a received frame can be trusted.
///
/// DF17 and DF11 squitters carry plain parity and prove themselves; their addresses are
/// remembered. DF4/DF5 parity is XORed with the aircraft address and DF11 replies with the
/// interrogator code, so those are accepted only for an address confirmed within the last
/// `kConfirmationSeconds`. Frames accepted that way, and repaired ones, never confirm an address.
class FrameValidator {
public:
    static constexpr double kConfirmationSeconds = 60.0;

    /// `correctErrors` enables single-bit repair of 112-bit frames. Short frames are never
    /// repaired: an overlay cannot be told apart from a bit error.
    explicit FrameValidator(bool correctErrors) : correctErrors_(correctErrors) {}

    [[nodiscard]] Integrity check(FrameBytes& frame, double time);

private:
    [[nodiscard]] Integrity checkLong(FrameBytes& frame, double time);
    [[nodiscard]] Integrity checkShort(const FrameBytes& frame, double time);
    void confirm(std::uint32_t icao, double time);
    [[nodiscard]] bool isConfirmed(std::uint32_t icao, double time) const;

    bool correctErrors_;
    std::unordered_map<std::uint32_t, double> confirmed_;  // address -> last proof
    double lastSweep_ = 0.0;
};

}  // namespace adsb
