#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <istream>
#include <optional>

#include "adsb/crc.hpp"
#include "adsb/demod.hpp"

namespace adsb {

struct BeastMessage {
    FrameBytes bytes{};
    std::size_t length = 0;           // frame bytes announced by the message type (7 or 14)
    std::optional<double> timestamp;  // seconds, from the 12 MHz counter
};

/// Incremental parser for the Mode S Beast binary format:
/// 0x1A, type, 6-byte timestamp, signal level, frame; 0x1A inside a message is sent twice.
///
/// A single 0x1A always starts a message, so the parser regains sync after lost or damaged bytes.
class BeastParser {
public:
    /// Returns a message when `byte` completes a Mode S frame.
    [[nodiscard]] std::optional<BeastMessage> push(std::uint8_t byte);

    /// Call at the end of the stream; counts a message that was cut off.
    void finish();

    /// Well-formed messages of other types: Mode A/C, status and position.
    [[nodiscard]] std::uint64_t skipped() const noexcept { return skipped_; }
    /// Truncated messages and unknown types.
    [[nodiscard]] std::uint64_t malformed() const noexcept { return malformed_; }

private:
    static constexpr std::size_t kTimestampBytes = 6;
    static constexpr std::size_t kHeaderBytes = kTimestampBytes + 1;  // plus signal level

    void start(std::uint8_t type);
    [[nodiscard]] BeastMessage message() const;

    std::array<std::uint8_t, kHeaderBytes + kLongFrameBytes> buffer_{};
    std::size_t size_ = 0;
    std::size_t expected_ = 0;  // 0 while no Mode S message is being collected
    bool escape_ = false;       // the previous byte was an unpaired 0x1A
    std::uint64_t skipped_ = 0;
    std::uint64_t malformed_ = 0;
};

struct BeastStats {
    std::uint64_t messages = 0;  // complete Mode S messages
    std::uint64_t valid = 0;
    std::uint64_t corrected = 0;
    std::uint64_t rejected = 0;
    std::uint64_t skipped = 0;
    std::uint64_t malformed = 0;
};

/// Reads a Beast stream byte by byte, so frames from a slow pipe are delivered at once.
/// A frame without a usable timestamp takes the time of the frame before it, or `clock()` as long
/// as the stream has not carried any timestamp.
BeastStats readBeast(std::istream& in, bool correctErrors, const std::function<double()>& clock,
                     const FrameHandler& handler);

}  // namespace adsb
