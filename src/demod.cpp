#include "adsb/demod.hpp"

#include <array>
#include <cmath>
#include <utility>

namespace adsb {
namespace {

constexpr std::size_t kPreambleSamples = 16;

constexpr std::size_t windowSamples(std::size_t frameBytes) {
    return kPreambleSamples + frameBytes * 16;
}

bool isSupported(unsigned format) {
    return format == kDfExtendedSquitter || format == kDfExtendedSquitterNt ||
           format == kDfAllCallReply || format == kDfAltitudeReply || format == kDfIdentityReply;
}

bool isExtendedSquitter(unsigned format) {
    return format == kDfExtendedSquitter || format == kDfExtendedSquitterNt;
}

std::array<float, 256> makeSquares() {
    std::array<float, 256> t{};
    for (std::size_t v = 0; v < t.size(); ++v) {
        const float d = static_cast<float>(v) - 127.5f;
        t[v] = d * d;
    }
    return t;
}

const std::array<float, 256> kSquares = makeSquares();

bool hasPreamble(const float* m) {
    const bool firstPair = (m[0] > m[1]) && (m[1] < m[2]) && (m[2] > m[3]) && (m[3] < m[0]);
    const bool quiet = (m[4] < m[0]) && (m[5] < m[0]) && (m[6] < m[0]);
    const bool secondPair = (m[7] > m[8]) && (m[8] < m[9]) && (m[9] > m[6]);
    const bool pulses = firstPair && quiet && secondPair;
    if (!pulses) {
        return false;
    }
    const float high = (m[0] + m[2] + m[7] + m[9]) / 6.0f;
    return m[4] < high && m[5] < high && m[11] < high && m[12] < high && m[13] < high &&
           m[14] < high;
}

FrameBytes sliceBits(const float* m, std::size_t frameBytes) {
    FrameBytes frame{};
    const float* data = m + kPreambleSamples;
    for (std::size_t bit = 0; bit < frameBytes * 8; ++bit) {
        if (data[2 * bit] > data[2 * bit + 1]) {
            frame[bit / 8] = static_cast<std::uint8_t>(frame[bit / 8] | (0x80u >> (bit % 8)));
        }
    }
    return frame;
}

}  // namespace

Demodulator::Demodulator(bool correctErrors, FrameHandler handler)
    : validator_(correctErrors), handler_(std::move(handler)) {}

double Demodulator::streamTime() const noexcept {
    return static_cast<double>(stats_.samples) / kSampleRateHz;
}

void Demodulator::appendSample(std::uint8_t i, std::uint8_t q) {
    magnitude_.push_back(std::sqrt(kSquares[i] + kSquares[q]));
    ++stats_.samples;
}

void Demodulator::feed(const std::uint8_t* data, std::size_t length) {
    std::size_t i = 0;
    if (hasPending_ && length > 0) {
        appendSample(pendingByte_, data[0]);
        hasPending_ = false;
        i = 1;
    }
    for (; i + 1 < length; i += 2) {
        appendSample(data[i], data[i + 1]);
    }
    if (i < length) {
        pendingByte_ = data[i];
        hasPending_ = true;
    }
    scan();
}

void Demodulator::scan() {
    std::size_t pos = 0;
    while (pos + windowSamples(kShortFrameBytes) <= magnitude_.size()) {
        const float* m = magnitude_.data() + pos;
        if (!hasPreamble(m)) {
            ++pos;
            continue;
        }
        FrameBytes frame = sliceBits(m, kShortFrameBytes);
        const unsigned format = downlinkFormat(frame);
        const std::size_t length = frameLength(frame);
        if (length == kLongFrameBytes) {
            if (pos + windowSamples(length) > magnitude_.size()) {
                break;  // wait for the rest of the frame
            }
            frame = sliceBits(m, length);
        }
        ++stats_.preambles;
        if (!isSupported(format)) {
            ++pos;
            continue;
        }
        const double time = static_cast<double>(base_ + pos) / kSampleRateHz;
        const Integrity integrity = validator_.check(frame, time);
        if (integrity == Integrity::Invalid || downlinkFormat(frame) != format) {
            stats_.rejected += isExtendedSquitter(format) ? 1u : 0u;
            ++pos;
            continue;
        }
        const bool corrected = integrity == Integrity::Corrected;
        ++(corrected ? stats_.corrected : stats_.valid);
        handler_(RawFrame{frame, time, corrected});
        pos += windowSamples(length);
    }
    magnitude_.erase(magnitude_.begin(), magnitude_.begin() + static_cast<std::ptrdiff_t>(pos));
    base_ += pos;
}

}  // namespace adsb
