#include "adsb/beast.hpp"

#include "adsb/validator.hpp"

namespace adsb {
namespace {

constexpr std::uint8_t kEscape = 0x1A;
constexpr double kClockHz = 12.0e6;
// "\xFF\0MLAT": marks positions computed by a multilateration server, not a reception time.
constexpr std::uint64_t kMlatMarker = 0xFF004D4C4154;

}  // namespace

std::optional<BeastMessage> BeastParser::push(std::uint8_t byte) {
    if (!escape_ && byte == kEscape) {
        escape_ = true;
        return std::nullopt;
    }
    if (escape_) {
        escape_ = false;
        if (byte != kEscape) {
            start(byte);
            return std::nullopt;
        }
    }
    if (expected_ == 0) {
        return std::nullopt;
    }
    buffer_[size_++] = byte;
    if (size_ < expected_) {
        return std::nullopt;
    }
    const BeastMessage done = message();
    expected_ = 0;
    return done;
}

void BeastParser::finish() {
    if (expected_ != 0 || escape_) {
        ++malformed_;
    }
    expected_ = 0;
    escape_ = false;
}

void BeastParser::start(std::uint8_t type) {
    if (expected_ != 0) {
        ++malformed_;
    }
    size_ = 0;
    expected_ = 0;
    switch (type) {
        case '2':
            expected_ = kHeaderBytes + kShortFrameBytes;
            break;
        case '3':
            expected_ = kHeaderBytes + kLongFrameBytes;
            break;
        case '1':
        case '4':
        case '5':
            ++skipped_;
            break;
        default:
            ++malformed_;
            break;
    }
}

BeastMessage BeastParser::message() const {
    BeastMessage out;
    out.length = expected_ - kHeaderBytes;
    for (std::size_t i = 0; i < out.length; ++i) {
        out.bytes[i] = buffer_[kHeaderBytes + i];
    }
    std::uint64_t ticks = 0;
    for (std::size_t i = 0; i < kTimestampBytes; ++i) {
        ticks = (ticks << 8) | buffer_[i];
    }
    if (ticks != 0 && ticks != kMlatMarker) {
        out.timestamp = static_cast<double>(ticks) / kClockHz;
    }
    return out;
}

BeastStats readBeast(std::istream& in, bool correctErrors, const std::function<double()>& clock,
                     const FrameHandler& handler) {
    BeastStats stats;
    BeastParser parser;
    FrameValidator validator(correctErrors);
    std::optional<double> lastTimestamp;
    char c = 0;
    while (in.get(c)) {
        auto message = parser.push(static_cast<std::uint8_t>(c));
        if (!message) {
            continue;
        }
        ++stats.messages;
        if (frameLength(message->bytes) != message->length) {
            ++stats.rejected;
            continue;
        }
        const std::optional<double> stamp = message->timestamp ? message->timestamp : lastTimestamp;
        const double time = stamp ? *stamp : clock();
        const Integrity integrity = validator.check(message->bytes, time);
        if (integrity == Integrity::Invalid) {
            ++stats.rejected;
            continue;
        }
        lastTimestamp = stamp;
        const bool corrected = integrity == Integrity::Corrected;
        ++(corrected ? stats.corrected : stats.valid);
        handler(RawFrame{message->bytes, time, corrected});
    }
    parser.finish();
    stats.skipped = parser.skipped();
    stats.malformed = parser.malformed();
    return stats;
}

}  // namespace adsb
