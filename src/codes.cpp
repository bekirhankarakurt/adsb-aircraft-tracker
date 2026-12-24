#include "adsb/codes.hpp"

#include <array>
#include <cstddef>

namespace adsb {
namespace {

// Pulse positions shared by the 13-bit altitude and identity fields.
constexpr unsigned kC1 = 0x1000;
constexpr unsigned kA1 = 0x0800;
constexpr unsigned kC2 = 0x0400;
constexpr unsigned kA2 = 0x0200;
constexpr unsigned kC4 = 0x0100;
constexpr unsigned kA4 = 0x0080;
constexpr unsigned kMetric = 0x0040;
constexpr unsigned kB1 = 0x0020;
constexpr unsigned kD1 = 0x0010;  // Q bit in an altitude field
constexpr unsigned kB2 = 0x0008;
constexpr unsigned kD2 = 0x0004;
constexpr unsigned kB4 = 0x0002;
constexpr unsigned kD4 = 0x0001;

/// Collects the masked bits of `code`, first mask as the most significant bit.
template <std::size_t N>
unsigned gather(unsigned code, const std::array<unsigned, N>& masks) {
    unsigned value = 0;
    for (const unsigned mask : masks) {
        value = (value << 1) | ((code & mask) != 0 ? 1u : 0u);
    }
    return value;
}

unsigned grayToBinary(unsigned gray) {
    unsigned binary = gray;
    for (unsigned shifted = gray >> 1; shifted != 0; shifted >>= 1) {
        binary ^= shifted;
    }
    return binary;
}

std::optional<int> decodeGillham(unsigned code) {
    constexpr std::array<unsigned, 8> kFiveHundreds{kD2, kD4, kA1, kA2, kA4, kB1, kB2, kB4};
    constexpr std::array<unsigned, 3> kHundreds{kC1, kC2, kC4};

    const auto fiveHundreds = static_cast<int>(grayToBinary(gather(code, kFiveHundreds)));
    auto hundreds = static_cast<int>(grayToBinary(gather(code, kHundreds)));
    if (hundreds == 0 || hundreds == 5 || hundreds == 6) {
        return std::nullopt;
    }
    if (hundreds == 7) {
        hundreds = 5;
    }
    if (fiveHundreds % 2 != 0) {  // the 100 ft cycle is reflected in every other 500 ft band
        hundreds = 6 - hundreds;
    }
    return fiveHundreds * 500 + hundreds * 100 - 1300;
}

}  // namespace

std::optional<int> decodeAltitude13(unsigned code) {
    if ((code & kMetric) != 0) {
        return std::nullopt;
    }
    if ((code & kD1) == 0) {
        return decodeGillham(code);
    }
    const unsigned n = ((code & 0x1F80u) >> 2) | ((code & 0x20u) >> 1) | (code & 0xFu);
    return static_cast<int>(n) * 25 - 1000;
}

std::optional<int> decodeAltitude12(unsigned code) {
    return decodeAltitude13(((code & 0xFC0u) << 1) | (code & 0x3Fu));
}

std::string decodeSquawk(unsigned code) {
    constexpr std::array<std::array<unsigned, 3>, 4> kDigits{
        {{kA4, kA2, kA1}, {kB4, kB2, kB1}, {kC4, kC2, kC1}, {kD4, kD2, kD1}}};
    std::string squawk;
    for (const auto& masks : kDigits) {
        squawk.push_back(static_cast<char>('0' + gather(code, masks)));
    }
    return squawk;
}

}  // namespace adsb
