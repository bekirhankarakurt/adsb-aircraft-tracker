#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace adsb {

inline constexpr std::size_t kLongFrameBytes = 14;
inline constexpr std::size_t kShortFrameBytes = 7;
inline constexpr unsigned kDfAltitudeReply = 4;
inline constexpr unsigned kDfIdentityReply = 5;
inline constexpr unsigned kDfAllCallReply = 11;
inline constexpr unsigned kDfExtendedSquitter = 17;
inline constexpr unsigned kDfExtendedSquitterNt = 18;

/// Holds a frame of either length; a 56-bit frame uses the first 7 bytes and leaves the rest zero.
using FrameBytes = std::array<std::uint8_t, kLongFrameBytes>;

enum class Integrity : std::uint8_t { Valid, Corrected, Invalid };

[[nodiscard]] constexpr unsigned downlinkFormat(const FrameBytes& frame) noexcept {
    return static_cast<unsigned>(frame[0]) >> 3;
}

/// Bytes on air for the frame's downlink format: formats below 16 are 56 bits, the rest 112.
[[nodiscard]] constexpr std::size_t frameLength(const FrameBytes& frame) noexcept {
    return downlinkFormat(frame) < 16 ? kShortFrameBytes : kLongFrameBytes;
}

/// Address sent in clear in bytes 1-3 (DF11 and DF17).
[[nodiscard]] constexpr std::uint32_t announcedAddress(const FrameBytes& frame) noexcept {
    return (static_cast<std::uint32_t>(frame[1]) << 16) |
           (static_cast<std::uint32_t>(frame[2]) << 8) | frame[3];
}

/// CRC-24 (generator 0xFFF409) over `length` bytes, MSB first, zero initial value.
[[nodiscard]] std::uint32_t crc24(const std::uint8_t* data, std::size_t length) noexcept;

/// Remainder over the whole 112-bit frame; zero for an intact frame.
[[nodiscard]] std::uint32_t crcRemainder(const FrameBytes& frame) noexcept;

/// Received parity XOR computed parity over the frame's own length. Zero for plain parity,
/// otherwise the value the transponder overlaid (aircraft address or interrogator code).
[[nodiscard]] std::uint32_t parityOverlay(const FrameBytes& frame) noexcept;

/// Overwrites the 24 parity bits, XORed with `overlay`; without one the frame has a zero remainder.
void sealParity(FrameBytes& frame, std::uint32_t overlay = 0) noexcept;

/// Checks the CRC and, when `allowCorrection` is set, repairs a single flipped bit in place.
[[nodiscard]] Integrity verifyAndCorrect(FrameBytes& frame, bool allowCorrection);

}  // namespace adsb
